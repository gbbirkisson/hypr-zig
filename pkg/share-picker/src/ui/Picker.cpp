// Ported from xdg-desktop-portal-hyprland hyprland-share-picker, BSD-3-Clause, see LICENSE.xdph.
#include "Picker.hpp"
#include "RegionPicker.hpp"

#include <hyprtoolkit/core/Backend.hpp>
#include <hyprtoolkit/core/Input.hpp>
#include <hyprtoolkit/core/Output.hpp>
#include <hyprtoolkit/element/Button.hpp>
#include <hyprtoolkit/element/Checkbox.hpp>
#include <hyprtoolkit/element/ColumnLayout.hpp>
#include <hyprtoolkit/element/Null.hpp>
#include <hyprtoolkit/element/Rectangle.hpp>
#include <hyprtoolkit/element/RowLayout.hpp>
#include <hyprtoolkit/element/ScrollArea.hpp>
#include <hyprtoolkit/element/Text.hpp>
#include <hyprtoolkit/palette/Palette.hpp>
#include <hyprtoolkit/window/Window.hpp>

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <array>
#include <format>
#include <iostream>

using namespace Hyprtoolkit;
using namespace Hyprutils::Memory;

static constexpr float  SOURCE_BUTTON_HEIGHT = 42.F;
static constexpr size_t GRID_COLUMNS         = 3;
static constexpr float  TILE_HEIGHT          = 200.F;
static constexpr float  PREVIEW_HEIGHT       = 140.F;

static CDynamicSize fullSize() {
    return {CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_PERCENT, {1.F, 1.F}};
}

static CSharedPointer<CTextElement> makeText(const CSharedPointer<IBackend>& backend, std::string text, CFontSize fontSize = {CFontSize::HT_FONT_TEXT}) {
    return CTextBuilder::begin()->text(std::move(text))->fontSize(std::move(fontSize))->color([backend] { return backend->getPalette()->m_colors.text; })->commence();
}

static std::string outputLabel(const SOutputEntry& output) {
    if (output.description.empty() || output.description == output.name)
        return output.name;
    return output.name + ": " + output.description;
}

static std::string windowLabel(const SWindowEntry& window) {
    std::string label = window.title.empty() ? window.windowClass : window.title;
    if (!window.windowClass.empty() && window.windowClass != label)
        label += ": " + window.windowClass;
    return label;
}

CPicker::CPicker(const CSharedPointer<IBackend>& backend, std::vector<SOutputEntry> outputs, std::vector<SWindowEntry> windows, std::vector<SWorkspaceEntry> workspaces,
                 bool allowTokenByDefault) :
    m_backend(backend), m_outputs(std::move(outputs)), m_windows(std::move(windows)), m_workspaces(std::move(workspaces)), m_allowTokenByDefault(allowTokenByDefault) {
    for (const auto& toolkitOutput : m_backend->getOutputs()) {
        const auto MATCH = std::ranges::find_if(m_outputs, [&toolkitOutput](const auto& output) { return output.name == toolkitOutput->port(); });
        if (MATCH != m_outputs.end()) {
            MATCH->description = toolkitOutput->desc();
            continue;
        }

        m_outputs.emplace_back(SOutputEntry{
            .name        = toolkitOutput->port(),
            .description = toolkitOutput->desc(),
        });
    }
}

CPicker::~CPicker() = default;

bool CPicker::initialize() {
    m_window = CWindowBuilder::begin()
                   ->type(HT_WINDOW_TOPLEVEL)
                   ->preferredSize({900, 600})
                   ->minSize({600, 400})
                   ->maxSize({1600, 1000})
                   ->resizable(true)
                   ->appTitle("Select what to share")
                   ->appClass("share-picker")
                   ->commence();
    if (!m_window)
        return false;

    m_previews = makeUnique<CPreviews>(m_backend);
    buildUI();
    requestPreviews();

    m_window->m_events.closeRequest.listenStatic([this] { cancel(); });
    m_keyListener = m_window->m_events.keyboardKey.listen([this](const Input::SKeyboardKeyEvent& event) {
        if (!event.down)
            return;
        if (event.xkbKeysym == XKB_KEY_Escape)
            cancel();
        else if ((event.xkbKeysym == XKB_KEY_Return || event.xkbKeysym == XKB_KEY_KP_Enter) && m_selection)
            submit();
    });
    return true;
}

void CPicker::run() {
    m_window->open();
    m_backend->enterLoop();
}

void CPicker::buildUI() {
    const auto BACKGROUND = CRectangleBuilder::begin()->color([this] { return m_backend->getPalette()->m_colors.background; })->size(fullSize())->commence();
    m_window->m_rootElement->addChild(BACKGROUND);

    m_mainLayout = CColumnLayoutBuilder::begin()->size(fullSize())->gap(10)->commence();
    m_mainLayout->setMargin(14);
    BACKGROUND->addChild(m_mainLayout);

    m_mainLayout->addChild(makeText(m_backend, "Select what to share", {CFontSize::HT_FONT_H2}));

    buildTabs();

    m_contentHost = CNullBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_ABSOLUTE, {1.F, 10.F}})->commence();
    m_contentHost->setGrow(true);
    m_mainLayout->addChild(m_contentHost);

    const auto TOKEN_ROW = CRowLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})->gap(8)->commence();
    m_allowToken         = CCheckboxBuilder::begin()->toggled(m_allowTokenByDefault)->commence();
    TOKEN_ROW->addChild(m_allowToken);
    TOKEN_ROW->addChild(makeText(m_backend, "Remember this choice for future requests"));
    m_mainLayout->addChild(TOKEN_ROW);

    const auto ACTION_ROW = CRowLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})->gap(8)->commence();
    const auto SPACER     = CNullBuilder::begin()->commence();
    SPACER->setGrow(true);
    ACTION_ROW->addChild(SPACER);
    ACTION_ROW->addChild(CButtonBuilder::begin()->label("Cancel")->onMainClick([this](CSharedPointer<CButtonElement>) { cancel(); })->commence());
    m_shareButton = CButtonBuilder::begin()->label("Share")->accent(true)->enabled(false)->onMainClick([this](CSharedPointer<CButtonElement>) { submit(); })->commence();
    ACTION_ROW->addChild(m_shareButton);
    m_mainLayout->addChild(ACTION_ROW);

    rebuildContent();
}

void CPicker::buildTabs() {
    const auto TAB_ROW = CRowLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_ABSOLUTE, {1.F, 36.F}})->commence();

    static constexpr std::array<const char*, 4> LABELS = {"Monitors", "Windows", "Workspaces", "Region"};
    for (size_t i = 0; i < LABELS.size(); ++i) {
        auto button = CButtonBuilder::begin()
                          ->label(LABELS[i])
                          ->accent(i == m_activeTab)
                          ->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_PERCENT, {1.F / LABELS.size(), 1.F}})
                          ->onMainClick([this, i](CSharedPointer<CButtonElement>) { switchTab(static_cast<ePickerTab>(i)); })
                          ->commence();
        m_tabButtons.emplace_back(button);
        TAB_ROW->addChild(button);
    }

    m_mainLayout->addChild(TAB_ROW);
}

void CPicker::rebuildContent() {
    // Detach the cached images before the next grid adopts them.
    for (const auto& host : m_previewHosts)
        host->clearChildren();
    m_contentHost->clearChildren();
    m_sourceButtons.clear();
    m_tiles.clear();
    m_previewHosts.clear();

    switch (m_activeTab) {
        case PICKER_TAB_OUTPUTS: {
            if (m_outputs.empty())
                return showEmpty("No monitors are available.");
            std::vector<std::string> labels;
            for (const auto& o : m_outputs)
                labels.emplace_back(outputLabel(o));
            buildGrid(labels, m_outputImages);
            break;
        }
        case PICKER_TAB_WINDOWS: {
            if (m_windows.empty())
                return showEmpty("No shareable windows are available.");
            std::vector<std::string> labels;
            for (const auto& w : m_windows)
                labels.emplace_back(windowLabel(w));
            buildGrid(labels, m_windowImages);
            break;
        }
        case PICKER_TAB_WORKSPACE: buildWorkspaceContent(); break;
        case PICKER_TAB_REGION: buildRegionContent(); break;
    }
}

void CPicker::showEmpty(std::string text) {
    const auto TEXT = makeText(m_backend, std::move(text));
    TEXT->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
    TEXT->setPositionFlag(IElement::HT_POSITION_FLAG_CENTER, true);
    m_contentHost->addChild(TEXT);
}

void CPicker::buildGrid(const std::vector<std::string>& labels, const std::vector<CSharedPointer<CImageElement>>& images) {
    const auto SCROLL = CScrollAreaBuilder::begin()->scrollY(true)->showScrollbar(true)->size(fullSize())->commence();
    const auto GRID   = CColumnLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})->commence();
    SCROLL->addChild(GRID);
    m_contentHost->addChild(SCROLL);

    CSharedPointer<CRowLayoutElement> row;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (i % GRID_COLUMNS == 0) {
            row = CRowLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_ABSOLUTE, {1.F, TILE_HEIGHT}})->commence();
            GRID->addChild(row);
        }

        // The cell's margin is the gap between tiles.
        const auto CELL = CNullBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_PERCENT, {1.F / GRID_COLUMNS, 1.F}})->commence();
        CELL->setMargin(4);
        row->addChild(CELL);

        const auto TILE = CRectangleBuilder::begin()
                              ->color([this] { return m_backend->getPalette()->m_colors.alternateBase; })
                              ->borderColor([] { return CHyprColor{0.F, 0.F, 0.F, 0.F}; })
                              ->borderThickness(2)
                              ->rounding(m_backend->getPalette()->m_vars.smallRounding)
                              ->size(fullSize())
                              ->commence();
        TILE->setReceivesMouse(true);
        TILE->setMouseButton2([this, i](const Input::SMouseButtonEvent& event) {
            if (event.button != Input::MOUSE_BUTTON_LEFT || !event.down)
                return;
            select(i);
            if (event.clickCount >= 2)
                submit();
        });
        CELL->addChild(TILE);

        const auto BODY = CColumnLayoutBuilder::begin()->size(fullSize())->gap(6)->commence();
        BODY->setMargin(8);
        TILE->addChild(BODY);

        const auto PREVIEW_HOST = CNullBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_ABSOLUTE, {1.F, PREVIEW_HEIGHT}})->commence();
        if (i < images.size() && images[i])
            PREVIEW_HOST->addChild(images[i]);
        BODY->addChild(PREVIEW_HOST);
        BODY->addChild(CTextBuilder::begin()
                           ->text(escapeMarkup(labels[i]))
                           ->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})
                           ->color([this] { return m_backend->getPalette()->m_colors.text; })
                           ->commence());

        m_tiles.emplace_back(TILE);
        m_previewHosts.emplace_back(PREVIEW_HOST);
    }

    updateSelection();
}

void CPicker::buildWorkspaceContent() {
    if (m_workspaces.empty())
        return showEmpty("No shareable workspaces are available.");

    const auto SCROLL = CScrollAreaBuilder::begin()->scrollY(true)->showScrollbar(true)->size(fullSize())->commence();
    const auto LIST   = CColumnLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})->gap(6)->commence();
    SCROLL->addChild(LIST);
    m_contentHost->addChild(SCROLL);

    for (size_t i = 0; i < m_workspaces.size(); ++i) {
        auto button = CButtonBuilder::begin()
                          ->label(escapeMarkup(workspaceLabel(m_workspaces[i])))
                          ->alignText(HT_FONT_ALIGN_LEFT)
                          ->ellipsize(true)
                          ->accent(m_selectedSource == i)
                          ->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_ABSOLUTE, {1.F, SOURCE_BUTTON_HEIGHT}})
                          ->onMainClick([this, i](CSharedPointer<CButtonElement>) { select(i); })
                          ->commence();
        m_sourceButtons.emplace_back(button);
        LIST->addChild(button);
    }
}

void CPicker::buildRegionContent() {
    const auto LAYOUT = CColumnLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {1.F, 1.F}})->gap(10)->commence();
    LAYOUT->setMargin(8);
    m_contentHost->addChild(LAYOUT);

    LAYOUT->addChild(makeText(m_backend, "Select an area of the screen. The picker will temporarily hide while you draw the region."));

    const bool HAS_OUTPUTS = !m_outputs.empty();
    if (!HAS_OUTPUTS)
        LAYOUT->addChild(makeText(m_backend, "Region selection is unavailable because no monitors were found."));

    if (m_selection && m_selection->type == SELECTION_REGION)
        LAYOUT->addChild(makeText(
            m_backend, std::format("Selected: {}, {}×{} at [{}, {}]", escapeMarkup(m_selection->output), m_selection->width, m_selection->height, m_selection->x, m_selection->y)));

    LAYOUT->addChild(CButtonBuilder::begin()
                         ->label(m_selection && m_selection->type == SELECTION_REGION ? "Choose another region…" : "Choose region…")
                         ->enabled(!m_regionSelecting && HAS_OUTPUTS)
                         ->onMainClick([this](CSharedPointer<CButtonElement>) { beginRegionSelection(); })
                         ->commence());
}

void CPicker::requestPreviews() {
    m_outputImages.resize(m_outputs.size());
    m_windowImages.resize(m_windows.size());

    for (size_t i = 0; i < m_outputs.size(); ++i)
        m_previews->request(m_outputs[i], [this, i](std::optional<CPreview> preview) {
            if (preview)
                m_outputImages[i] = preview->makeImage(fullSize());
            showPreview(PICKER_TAB_OUTPUTS, i);
        });
    for (size_t i = 0; i < m_windows.size(); ++i)
        m_previews->request(m_windows[i], [this, i](std::optional<CPreview> preview) {
            if (preview)
                m_windowImages[i] = preview->makeImage(fullSize());
            showPreview(PICKER_TAB_WINDOWS, i);
        });
}

void CPicker::showPreview(ePickerTab tab, size_t index) {
    if (tab != m_activeTab || index >= m_previewHosts.size())
        return;

    const auto& IMAGES = tab == PICKER_TAB_OUTPUTS ? m_outputImages : m_windowImages;
    if (IMAGES[index])
        m_previewHosts[index]->addChild(IMAGES[index]);
}

void CPicker::updateSelection() {
    const auto ACCENT = m_backend->getPalette()->m_colors.accent;
    for (size_t i = 0; i < m_tiles.size(); ++i) {
        const auto COLOR = m_selectedSource == i ? ACCENT : CHyprColor{0.F, 0.F, 0.F, 0.F};
        m_tiles[i]->rebuild()->borderColor([COLOR] { return COLOR; })->commence();
    }
    for (size_t i = 0; i < m_sourceButtons.size(); ++i)
        m_sourceButtons[i]->rebuild()->accent(m_selectedSource == i)->commence();

    m_shareButton->setEnabled(m_selection.has_value());
}

void CPicker::switchTab(ePickerTab tab) {
    if (tab == m_activeTab)
        return;

    m_activeTab = tab;
    m_selection.reset();
    m_selectedSource.reset();
    m_shareButton->setEnabled(false);

    for (size_t i = 0; i < m_tabButtons.size(); ++i)
        m_tabButtons[i]->rebuild()->accent(i == m_activeTab)->commence();

    rebuildContent();
}

void CPicker::select(size_t index) {
    switch (m_activeTab) {
        case PICKER_TAB_OUTPUTS:
            if (index >= m_outputs.size())
                return;
            m_selection = SSelection{.type = SELECTION_OUTPUT, .output = m_outputs[index].name};
            break;
        case PICKER_TAB_WINDOWS:
            if (index >= m_windows.size())
                return;
            m_selection = SSelection{.type = SELECTION_WINDOW, .windowID = m_windows[index].id};
            break;
        case PICKER_TAB_WORKSPACE:
            if (index >= m_workspaces.size())
                return;
            m_selection = SSelection{.type = SELECTION_WORKSPACE, .workspaceID = m_workspaces[index].id};
            break;
        case PICKER_TAB_REGION: return;
    }

    m_selectedSource = index;
    updateSelection();
}

void CPicker::beginRegionSelection() {
    if (m_regionSelecting)
        return;

    m_regionSelecting = true;
    m_window->close();
    m_backend->addIdle([this] {
        const auto REGION = selectRegion(m_outputs);
        m_regionSelecting = false;
        if (REGION)
            m_selection = *REGION;

        rebuildContent();
        m_shareButton->setEnabled(m_selection.has_value());
        m_window->open();
    });
}

void CPicker::submit() {
    if (!m_selection)
        return;

    std::cout << formatSelection(*m_selection, m_allowToken->state()) << std::flush;
    m_window->close();
    m_backend->destroy();
}

void CPicker::cancel() {
    m_window->close();
    m_backend->destroy();
}
