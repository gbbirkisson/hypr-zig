#pragma once

#include <hyprutils/memory/SharedPtr.hpp>
#include <hyprutils/signal/Signal.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Hyprtoolkit {
    class IBackend;
    class IScreencopyFrame;
    class IScreencopySession;
}

using FrameCallback = std::function<void(Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IScreencopyFrame>)>;

// Still frames of outputs through hyprtoolkit.
class COutputCapture {
  public:
    explicit COutputCapture(const Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>& backend);

    // port as in IOutput::port(). The callback runs once, on the backend loop, with nullptr on failure.
    void capture(const std::string& port, FrameCallback&& callback);

  private:
    struct SPending {
        Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IScreencopySession> session;
        Hyprutils::Signal::CHyprSignalListener                             frame, failed, stopped;
    };

    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>     m_backend;
    std::vector<Hyprutils::Memory::CSharedPointer<SPending>>     m_pending;
};
