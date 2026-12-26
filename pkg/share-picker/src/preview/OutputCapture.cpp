#include "OutputCapture.hpp"

#include <hyprtoolkit/core/Backend.hpp>
#include <hyprtoolkit/core/Output.hpp>
#include <hyprtoolkit/core/Screencopy.hpp>

#include <algorithm>

using namespace Hyprtoolkit;
using namespace Hyprutils::Memory;

COutputCapture::COutputCapture(const CSharedPointer<IBackend>& backend) : m_backend(backend) {}

void COutputCapture::capture(const std::string& port, FrameCallback&& callback) {
    const auto OUTPUTS = m_backend->getOutputs();
    const auto OUTPUT  = std::ranges::find_if(OUTPUTS, [&port](const auto& o) { return o->port() == port; });
    if (OUTPUT == OUTPUTS.end()) {
        m_backend->addIdle([callback = std::move(callback)] { callback(nullptr); });
        return;
    }

    auto session = m_backend->createScreencopySession(*OUTPUT);
    if (!session) {
        m_backend->addIdle([callback = std::move(callback)] { callback(nullptr); });
        return;
    }

    auto       pending = makeShared<SPending>();
    const auto RAW     = pending.get();
    pending->session   = *session;

    const auto SHARED = makeShared<FrameCallback>(std::move(callback));
    const auto DONE   = [this, RAW, SHARED](CSharedPointer<IScreencopyFrame> frame) {
        if (!*SHARED)
            return;
        const auto CALLBACK = std::move(*SHARED);
        *SHARED             = nullptr;
        CALLBACK(frame);
        m_backend->addIdle([this, RAW] { std::erase_if(m_pending, [RAW](const auto& p) { return p.get() == RAW; }); });
    };
    pending->frame   = pending->session->m_events.frame.listen([DONE](const CSharedPointer<IScreencopyFrame>& frame) { DONE(frame); });
    pending->failed  = pending->session->m_events.failed.listen([DONE](eScreencopyError) { DONE(nullptr); });
    pending->stopped = pending->session->m_events.stopped.listen([DONE] { DONE(nullptr); });
    m_pending.emplace_back(pending);
    if (!pending->session->capture())
        m_backend->addIdle([DONE] { DONE(nullptr); });
}
