#include "Previews.hpp"
#include "OutputCapture.hpp"
#include "WindowCapture.hpp"

#include <hyprtoolkit/core/Screencopy.hpp>

using namespace Hyprtoolkit;
using namespace Hyprutils::Memory;

CSharedPointer<CImageElement> CPreview::makeImage(CDynamicSize&& size) const {
    const auto BUILDER = CImageBuilder::begin()->fitMode(IMAGE_FIT_MODE_CONTAIN)->size(std::move(size));
    if (m_frame)
        BUILDER->screencopy(m_frame);
    else
        BUILDER->data(std::vector<uint8_t>{m_png});
    return BUILDER->commence();
}

CPreviews::CPreviews(const CSharedPointer<IBackend>& backend) :
    m_windows(makeUnique<CWindowCapture>(backend)), m_outputs(makeUnique<COutputCapture>(backend)) {}

CPreviews::~CPreviews() = default;

void CPreviews::request(const SOutputEntry& output, PreviewCallback&& callback) {
    m_outputs->capture(output.name, [callback = std::move(callback)](CSharedPointer<IScreencopyFrame> frame) {
        if (!frame) {
            callback(std::nullopt);
            return;
        }
        CPreview preview;
        preview.m_frame = frame;
        callback(std::move(preview));
    });
}

void CPreviews::request(const SWindowEntry& window, PreviewCallback&& callback) {
    m_windows->capture(window.address, [callback = std::move(callback)](std::optional<std::vector<uint8_t>> png) {
        if (!png) {
            callback(std::nullopt);
            return;
        }
        CPreview preview;
        preview.m_png = std::move(*png);
        callback(std::move(preview));
    });
}
