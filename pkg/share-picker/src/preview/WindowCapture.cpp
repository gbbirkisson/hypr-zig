#include "WindowCapture.hpp"
#include "Pixels.hpp"

#include <hyprtoolkit/core/Backend.hpp>

#include <hyprland-toplevel-export-v1.hpp>
#include <wayland.hpp>

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <string_view>
#include <utility>

using namespace Hyprutils::Memory;

static constexpr uint32_t PREVIEW_WIDTH = 400;
// Each capture holds a full-size buffer, and Hyprland renders it off-screen.
static constexpr size_t MAX_IN_FLIGHT = 4;

struct SWindowFrame {
    CSharedPointer<CCHyprlandToplevelExportFrameV1> frame;
    CSharedPointer<CCWlCallback>                    sync;
    CSharedPointer<CCWlBuffer>                      buffer;
    PngCallback                                     callback;
    SFrame                                          info;
    bool                                            hasShm    = false;
    bool                                            answered  = false;
    uint8_t*                                        map       = nullptr;
    size_t                                          size      = 0;

    ~SWindowFrame() {
        if (map)
            munmap(map, size);
    }
};

CWindowCapture::CWindowCapture(const CSharedPointer<Hyprtoolkit::IBackend>& backend) : m_backend(backend) {
    m_display = wl_display_connect(nullptr);
    if (!m_display)
        return;

    m_registry = makeShared<CCWlRegistry>((wl_proxy*)wl_display_get_registry(m_display));
    m_registry->setGlobal([this](CCWlRegistry* r, uint32_t name, const char* interface, uint32_t version) {
        const std::string_view IFACE{interface};
        if (IFACE == wl_shm_interface.name)
            m_shm = makeShared<CCWlShm>((wl_proxy*)wl_registry_bind((wl_registry*)r->resource(), name, &wl_shm_interface, std::min(version, 2U)));
        else if (IFACE == hyprland_toplevel_export_manager_v1_interface.name)
            m_manager = makeShared<CCHyprlandToplevelExportManagerV1>(
                (wl_proxy*)wl_registry_bind((wl_registry*)r->resource(), name, &hyprland_toplevel_export_manager_v1_interface, 1));
    });
    wl_display_roundtrip(m_display);

    m_backend->addFd(wl_display_get_fd(m_display), [this] {
        if (wl_display_dispatch(m_display) < 0)
            failAll();
    });
}

CWindowCapture::~CWindowCapture() {
    if (!m_display)
        return;

    m_backend->removeFd(wl_display_get_fd(m_display));
    // Hyprland never created these, so their destroy request would be a protocol error.
    for (const auto& f : m_frames)
        if (!f->answered)
            new CSharedPointer<CCHyprlandToplevelExportFrameV1>(std::move(f->frame));
    m_frames.clear();
    m_manager.reset();
    m_shm.reset();
    m_registry.reset();
    wl_display_flush(m_display);
    wl_display_disconnect(m_display);
}

void CWindowCapture::capture(uint64_t address, PngCallback&& callback) {
    if (!m_manager || !m_shm || address == 0) {
        m_backend->addIdle([callback = std::move(callback)] { callback(std::nullopt); });
        return;
    }

    if (m_inFlight >= MAX_IN_FLIGHT) {
        m_queue.emplace_back(address, std::move(callback));
        return;
    }

    start(address, std::move(callback));
}

void CWindowCapture::start(uint64_t address, PngCallback&& callback) {
    ++m_inFlight;
    auto       frame = makeShared<SWindowFrame>();
    const auto RAW   = frame.get();
    frame->callback  = std::move(callback);
    // The protocol's handle is the low 32 bits of the window address.
    frame->frame = makeShared<CCHyprlandToplevelExportFrameV1>(m_manager->sendCaptureToplevel(0, uint32_t(address & 0xFFFFFFFF)));
    frame->frame->setBuffer([RAW](CCHyprlandToplevelExportFrameV1*, uint32_t format, uint32_t width, uint32_t height, uint32_t stride) {
        RAW->info.shmFormat = format;
        RAW->info.width     = width;
        RAW->info.height    = height;
        RAW->info.stride    = stride;
        RAW->hasShm         = true;
        RAW->answered       = true;
    });
    frame->frame->setFlags([RAW](CCHyprlandToplevelExportFrameV1*, hyprlandToplevelExportFrameV1Flags flags) {
        RAW->info.yInvert = flags & HYPRLAND_TOPLEVEL_EXPORT_FRAME_V1_FLAGS_Y_INVERT;
    });
    frame->frame->setBufferDone([this, RAW](CCHyprlandToplevelExportFrameV1*) { copy(RAW); });
    frame->frame->setReady([this, RAW](CCHyprlandToplevelExportFrameV1*, uint32_t, uint32_t, uint32_t) { finish(RAW, true); });
    frame->frame->setFailed([this, RAW](CCHyprlandToplevelExportFrameV1*) {
        RAW->answered = true;
        finish(RAW, false);
    });
    // Hyprland answers a capture before this sync is done, unless the window is gone.
    frame->sync = makeShared<CCWlCallback>((wl_proxy*)wl_display_sync(m_display));
    frame->sync->setDone([this, RAW](CCWlCallback*, uint32_t) {
        if (!RAW->answered)
            finish(RAW, false);
    });
    m_frames.emplace_back(frame);
    flush();
}

void CWindowCapture::copy(SWindowFrame* frame) {
    if (!frame->callback)
        return;

    if (!frame->hasShm || frame->info.width == 0 || frame->info.height == 0 || !isSupportedFormat(frame->info.shmFormat)) {
        finish(frame, false);
        return;
    }

    frame->size  = size_t{frame->info.stride} * frame->info.height;
    const int FD = memfd_create("share-picker", MFD_CLOEXEC);
    if (FD < 0 || ftruncate(FD, frame->size) < 0) {
        if (FD >= 0)
            close(FD);
        finish(frame, false);
        return;
    }

    const auto MAP = mmap(nullptr, frame->size, PROT_READ | PROT_WRITE, MAP_SHARED, FD, 0);
    if (MAP == MAP_FAILED) {
        close(FD);
        finish(frame, false);
        return;
    }
    frame->map = (uint8_t*)MAP;

    const auto POOL = makeShared<CCWlShmPool>(m_shm->sendCreatePool(FD, frame->size));
    close(FD);
    frame->buffer = makeShared<CCWlBuffer>(POOL->sendCreateBuffer(0, frame->info.width, frame->info.height, frame->info.stride, frame->info.shmFormat));
    frame->frame->sendCopy(frame->buffer->resource(), 1);
    flush();
}

void CWindowCapture::finish(SWindowFrame* frame, bool ready) {
    if (!frame->callback)
        return;

    std::optional<std::vector<uint8_t>> png;
    if (ready && frame->map) {
        frame->info.data = {frame->map, frame->size};
        png              = encodePreview(frame->info, PREVIEW_WIDTH);
    }

    const auto CALLBACK = std::move(frame->callback);
    frame->callback     = nullptr;
    --m_inFlight;
    CALLBACK(std::move(png));

    if (frame->map) {
        munmap(frame->map, frame->size);
        frame->map       = nullptr;
        frame->info.data = {};
    }

    // Not now: this runs inside the frame's own event handler.
    m_backend->addIdle([this, frame] {
        std::erase_if(m_frames, [frame](const auto& f) { return f.get() == frame && f->answered; });
        startQueued();
        flush();
    });
}

void CWindowCapture::startQueued() {
    while (m_inFlight < MAX_IN_FLIGHT && !m_queue.empty()) {
        auto [address, callback] = std::move(m_queue.front());
        m_queue.pop_front();
        start(address, std::move(callback));
    }
}

void CWindowCapture::flush() {
    if (wl_display_flush(m_display) >= 0)
        return;

    if (errno == EAGAIN)
        m_backend->addTimer(std::chrono::milliseconds(10), [this] { flush(); });
    else
        m_backend->addIdle([this] { failAll(); });
}

void CWindowCapture::failAll() {
    for (const auto& f : m_frames)
        finish(f.get(), false);

    for (auto& [address, callback] : std::exchange(m_queue, {}))
        callback(std::nullopt);
}
