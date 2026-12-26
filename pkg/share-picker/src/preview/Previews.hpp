#pragma once

#include "../PickerData.hpp"

#include <hyprtoolkit/element/Image.hpp>
#include <hyprutils/memory/UniquePtr.hpp>

#include <functional>
#include <optional>
#include <vector>

namespace Hyprtoolkit {
    class IBackend;
    class IScreencopyFrame;
}
class CWindowCapture;
class COutputCapture;

// A still image of a share source.
class CPreview {
  public:
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::CImageElement> makeImage(Hyprtoolkit::CDynamicSize&& size) const;

  private:
    std::vector<uint8_t>                                              m_png;
    Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IScreencopyFrame> m_frame;

    friend class CPreviews;
};

using PreviewCallback = std::function<void(std::optional<CPreview>)>;

class CPreviews {
  public:
    explicit CPreviews(const Hyprutils::Memory::CSharedPointer<Hyprtoolkit::IBackend>& backend);
    ~CPreviews();

    // The callback runs once, on the backend loop. nullopt means no preview.
    void request(const SOutputEntry& output, PreviewCallback&& callback);
    void request(const SWindowEntry& window, PreviewCallback&& callback);

  private:
    Hyprutils::Memory::CUniquePointer<CWindowCapture> m_windows;
    Hyprutils::Memory::CUniquePointer<COutputCapture> m_outputs;
};
