#include "Pixels.hpp"

#include <hyprgraphics/image/Image.hpp>

#include <algorithm>
#include <array>
#include <cstring>

using namespace Hyprgraphics;

enum eLayout : uint8_t {
    LAYOUT_BGRA8,
    LAYOUT_RGBA8,
    LAYOUT_RGB10, // little-endian word, A:2 R:10 G:10 B:10
    LAYOUT_BGR10, // little-endian word, A:2 B:10 G:10 R:10
};

struct SSource {
    eLayout layout;
    bool    alpha;
};

static std::optional<SSource> sourceOf(uint32_t shmFormat) {
    switch (shmFormat) {
        case 0: return SSource{LAYOUT_BGRA8, true};
        case 1: return SSource{LAYOUT_BGRA8, false};
        case 0x34324241: return SSource{LAYOUT_RGBA8, true};
        case 0x34324258: return SSource{LAYOUT_RGBA8, false};
        case 0x30335241: return SSource{LAYOUT_RGB10, true};
        case 0x30335258: return SSource{LAYOUT_RGB10, false};
        case 0x30334241: return SSource{LAYOUT_BGR10, true};
        case 0x30334258: return SSource{LAYOUT_BGR10, false};
        default: return std::nullopt;
    }
}

// B, G, R, A at 8 bits.
static std::array<uint32_t, 4> decode(const uint8_t* p, eLayout layout) {
    switch (layout) {
        case LAYOUT_BGRA8: return {p[0], p[1], p[2], p[3]};
        case LAYOUT_RGBA8: return {p[2], p[1], p[0], p[3]};
        default: {
            uint32_t word = 0;
            std::memcpy(&word, p, 4);
            const uint32_t HI = ((word >> 20) & 0x3FF) >> 2, MID = ((word >> 10) & 0x3FF) >> 2, LO = (word & 0x3FF) >> 2, A = (word >> 30) * 85;
            if (layout == LAYOUT_RGB10)
                return {LO, MID, HI, A};
            return {HI, MID, LO, A};
        }
    }
}

bool isSupportedFormat(uint32_t shmFormat) {
    return sourceOf(shmFormat).has_value();
}

std::optional<std::vector<uint8_t>> encodePreview(const SFrame& frame, uint32_t maxWidth) {
    const auto SOURCE = sourceOf(frame.shmFormat);
    if (!SOURCE || frame.width == 0 || frame.height == 0 || maxWidth == 0 || frame.stride < uint64_t{frame.width} * 4 ||
        frame.data.size() < uint64_t{frame.stride} * frame.height)
        return std::nullopt;

    const uint32_t       W = std::min(frame.width, maxWidth);
    const uint32_t       H = std::max<uint32_t>(1, uint64_t{frame.height} * W / frame.width);
    std::vector<uint8_t> out(size_t{W} * H * 4);

    // Box filter: every output pixel averages the source pixels it covers.
    for (uint32_t y = 0; y < H; ++y) {
        const uint32_t Y0 = uint64_t{y} * frame.height / H;
        const uint32_t Y1 = std::max<uint32_t>(Y0 + 1, uint64_t{y + 1} * frame.height / H);
        for (uint32_t x = 0; x < W; ++x) {
            const uint32_t X0     = uint64_t{x} * frame.width / W;
            const uint32_t X1     = std::max<uint32_t>(X0 + 1, uint64_t{x + 1} * frame.width / W);
            uint32_t       sum[4] = {};
            for (uint32_t sy = Y0; sy < Y1; ++sy) {
                const uint32_t ROW = frame.yInvert ? frame.height - 1 - sy : sy;
                const uint8_t* src = frame.data.data() + size_t{ROW} * frame.stride + size_t{X0} * 4;
                for (uint32_t sx = X0; sx < X1; ++sx, src += 4) {
                    const auto PIXEL = decode(src, SOURCE->layout);
                    for (int c = 0; c < 4; ++c)
                        sum[c] += PIXEL[c];
                }
            }
            const uint32_t N   = (Y1 - Y0) * (X1 - X0);
            uint8_t*       dst = out.data() + (size_t{y} * W + x) * 4;
            for (int c = 0; c < 4; ++c)
                dst[c] = sum[c] / N;
        }
    }

    CImage image(std::move(out), {double(W), double(H)}, SOURCE->alpha ? PIXEL_FORMAT_ARGB8888 : PIXEL_FORMAT_XRGB8888);
    if (!image.success())
        return std::nullopt;

    auto png = image.encode(IMAGE_FORMAT_PNG);
    if (!png)
        return std::nullopt;

    return std::move(*png);
}
