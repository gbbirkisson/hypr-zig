// Ported from xdg-desktop-portal-hyprland hyprland-share-picker, BSD-3-Clause, see LICENSE.xdph.
#pragma once

#include "PickerData.hpp"
#include "preview/Previews.hpp"

#include <hyprutils/memory/SharedPtr.hpp>
#include <hyprutils/memory/UniquePtr.hpp>
#include <hyprutils/signal/Signal.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Hyprtoolkit {
    class IBackend;
    class IWindow;
    class CButtonElement;
    class CCheckboxElement;
    class CImageElement;
    class CColumnLayoutElement;
    class CNullElement;
    class CRectangleElement;
}

class CPicker {
  public:
    CPicker(const Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>& backend, std::vector<SOutputEntry> outputs, std::vector<SWindowEntry> windows,
            std::vector<SWorkspaceEntry> workspaces, bool allowTokenByDefault);
    ~CPicker();

    bool initialize();
    void run();

  private:
    enum ePickerTab : uint8_t {
        PICKER_TAB_OUTPUTS = 0,
        PICKER_TAB_WINDOWS,
        PICKER_TAB_WORKSPACE,
        PICKER_TAB_REGION,
    };

    void                                                                           buildUI();
    void                                                                           buildTabs();
    void                                                                           rebuildContent();
    void                                                                           buildGrid(const std::vector<std::string>& labels, const std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CImageElement>>& images);
    void                                                                           buildWorkspaceContent();
    void                                                                           buildRegionContent();
    void                                                                           showEmpty(std::string text);
    void                                                                           requestPreviews();
    void                                                                           showPreview(ePickerTab tab, size_t index);
    void                                                                           updateSelection();
    void                                                                           switchTab(ePickerTab tab);
    void                                                                           select(size_t index);
    void                                                                           beginRegionSelection();
    void                                                                           submit();
    void                                                                           cancel();

    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>                       m_backend;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IWindow>                        m_window;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CColumnLayoutElement>           m_mainLayout;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CNullElement>                   m_contentHost;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CCheckboxElement>               m_allowToken;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CButtonElement>                 m_shareButton;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CButtonElement>>    m_tabButtons;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CButtonElement>>    m_sourceButtons;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CRectangleElement>> m_tiles;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CNullElement>>      m_previewHosts;
    Hyprutils::Signal::CHyprSignalListener                                         m_keyListener;

    Hyprutils::Memory::CUniquePointer<CPreviews>                                   m_previews;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CImageElement>>     m_outputImages;
    std::vector<Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CImageElement>>     m_windowImages;

    std::vector<SOutputEntry>                                                      m_outputs;
    std::vector<SWindowEntry>                                                      m_windows;
    std::vector<SWorkspaceEntry>                                                   m_workspaces;
    std::optional<SSelection>                                                      m_selection;
    std::optional<size_t>                                                          m_selectedSource;
    ePickerTab                                                                     m_activeTab           = PICKER_TAB_OUTPUTS;
    bool                                                                           m_regionSelecting     = false;
    bool                                                                           m_allowTokenByDefault = false;
};
