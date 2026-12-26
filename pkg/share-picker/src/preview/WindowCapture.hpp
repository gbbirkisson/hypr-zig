#pragma once

#include <hyprutils/memory/SharedPtr.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <vector>

namespace Hyprtoolkit {
    class IBackend;
}
struct wl_display;
class CCWlRegistry;
class CCWlShm;
class CCHyprlandToplevelExportManagerV1;
struct SWindowFrame;

using PngCallback = std::function<void(std::optional<std::vector<uint8_t>>)>;

// Still frames of Hyprland windows, over a Wayland connection of its own.
class CWindowCapture {
  public:
    explicit CWindowCapture(const Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>& backend);
    ~CWindowCapture();

    // address as in hyprctl clients. The callback runs once, on the backend loop.
    void capture(uint64_t address, PngCallback&& callback);

  private:
    void                                                                 start(uint64_t address, PngCallback&& callback);
    void                                                                 startQueued();
    void                                                                 copy(SWindowFrame* frame);
    void                                                                 finish(SWindowFrame* frame, bool ready);
    void                                                                 failAll();
    void                                                                 flush();

    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>             m_backend;
    wl_display*                                                          m_display = nullptr;
    Hyprutils::Memory::CSharedPointer<CCWlRegistry>                      m_registry;
    Hyprutils::Memory::CSharedPointer<CCWlShm>                           m_shm;
    Hyprutils::Memory::CSharedPointer<CCHyprlandToplevelExportManagerV1> m_manager;
    std::vector<Hyprutils::Memory::CSharedPointer<SWindowFrame>>         m_frames;
    std::deque<std::pair<uint64_t, PngCallback>>                         m_queue;
    size_t                                                               m_inFlight = 0;
};
