#include "preview/Pixels.hpp"

#include <hyprgraphics/image/Image.hpp>

#include <array>
#include <iostream>

using namespace Hyprgraphics;

static constexpr uint32_t SHM_XRGB8888 = 1;

static bool expect(bool condition, const char* message) {
    if (!condition)
        std::cerr << message << '\n';
    return condition;
}

// XRGB8888 bytes are B G R X.
static std::vector<uint8_t> solid(uint32_t w, uint32_t h, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> data;
    for (uint32_t i = 0; i < w * h; ++i)
        data.insert(data.end(), {b, g, r, 0xFF});
    return data;
}

// Decoded PNGs are ARGB8888: B G R A.
static std::array<uint8_t, 4> pixel(CImage& image, uint32_t x, uint32_t y) {
    const auto BUF = image.buffer();
    const auto P   = BUF->data().data() + y * BUF->stride() + x * 4;
    return {P[0], P[1], P[2], P[3]};
}

int main() {
    bool success = true;

    success &= expect(isSupportedFormat(SHM_XRGB8888) && isSupportedFormat(0) && isSupportedFormat(0x34324241) && isSupportedFormat(0x34324258), "rejected an 8-bit format");
    success &= expect(isSupportedFormat(0x30335241) && isSupportedFormat(0x30335258) && isSupportedFormat(0x30334241) && isSupportedFormat(0x30334258), "rejected a 10-bit format");
    success &= expect(!isSupportedFormat(0x36314752), "accepted RGB565");

    auto data = solid(2, 2, 255, 0, 0);
    success &= expect(!encodePreview({.shmFormat = 0x36314752 /* RG16 */, .width = 2, .height = 2, .stride = 8, .data = data}, 400), "accepted an unsupported format");
    success &= expect(!encodePreview({.shmFormat = SHM_XRGB8888, .width = 2, .height = 3, .stride = 8, .data = data}, 400), "accepted a short buffer");
    success &= expect(!encodePreview({.shmFormat = SHM_XRGB8888, .width = 0, .height = 0, .stride = 0, .data = {}}, 400), "accepted an empty frame");

    const auto SMALL = encodePreview({.shmFormat = SHM_XRGB8888, .width = 2, .height = 2, .stride = 8, .data = data}, 400);
    success &= expect(SMALL.has_value(), "rejected a valid frame");
    if (SMALL) {
        CImage image(std::span<const uint8_t>{*SMALL}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && image.buffer()->size() == Hyprutils::Math::Vector2D{2, 2}, "upscaled or resized a small frame");
        success &= expect(image.success() && pixel(image, 1, 1) == std::array<uint8_t, 4>{0, 0, 255, 255}, "changed the colors");
    }

    auto       wide  = solid(800, 100, 0, 0, 255);
    const auto LARGE = encodePreview({.shmFormat = SHM_XRGB8888, .width = 800, .height = 100, .stride = 3200, .data = wide}, 400);
    success &= expect(LARGE.has_value(), "rejected a wide frame");
    if (LARGE) {
        CImage image(std::span<const uint8_t>{*LARGE}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && image.buffer()->size() == Hyprutils::Math::Vector2D{400, 50}, "did not downscale keeping the aspect ratio");
    }

    // Row 0 red, row 1 blue; y-inverted, so blue must end up on top.
    auto tall = solid(1, 1, 255, 0, 0);
    auto blue = solid(1, 1, 0, 0, 255);
    tall.insert(tall.end(), blue.begin(), blue.end());
    const auto FLIPPED = encodePreview({.shmFormat = SHM_XRGB8888, .width = 1, .height = 2, .stride = 4, .yInvert = true, .data = tall}, 400);
    success &= expect(FLIPPED.has_value(), "rejected a y-inverted frame");
    if (FLIPPED) {
        CImage image(std::span<const uint8_t>{*FLIPPED}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && pixel(image, 0, 0) == std::array<uint8_t, 4>{255, 0, 0, 255}, "did not flip a y-inverted frame");
    }

    // XB30 is a little-endian word: X:2 B:10 G:10 R:10. Pure red and pure blue.
    const uint32_t       RED10  = 0x3FF;
    const uint32_t       BLUE10 = 0x3FFu << 20;
    std::vector<uint8_t> tenBit;
    for (const auto PIXEL : {RED10, BLUE10})
        for (int i = 0; i < 4; ++i)
            tenBit.push_back((PIXEL >> (8 * i)) & 0xFF);
    const auto TEN = encodePreview({.shmFormat = 0x30334258, .width = 2, .height = 1, .stride = 8, .data = tenBit}, 400);
    success &= expect(TEN.has_value(), "rejected a 10-bit frame");
    if (TEN) {
        CImage image(std::span<const uint8_t>{*TEN}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && pixel(image, 0, 0) == std::array<uint8_t, 4>{0, 0, 255, 255}, "converted 10-bit red wrong");
        success &= expect(image.success() && pixel(image, 1, 0) == std::array<uint8_t, 4>{255, 0, 0, 255}, "converted 10-bit blue wrong");
    }

    // XR30 is X:2 R:10 G:10 B:10.
    std::vector<uint8_t> xr30;
    for (int i = 0; i < 4; ++i)
        xr30.push_back(((0x3FFu << 20) >> (8 * i)) & 0xFF);
    const auto RGB10 = encodePreview({.shmFormat = 0x30335258, .width = 1, .height = 1, .stride = 4, .data = xr30}, 400);
    success &= expect(RGB10.has_value(), "rejected an XR30 frame");
    if (RGB10) {
        CImage image(std::span<const uint8_t>{*RGB10}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && pixel(image, 0, 0) == std::array<uint8_t, 4>{0, 0, 255, 255}, "converted XR30 red wrong");
    }

    // Premultiplied half-transparent red in ARGB8888 (B G R A).
    const std::vector<uint8_t> HALF = {0, 0, 128, 128};
    const auto                 ALPHA = encodePreview({.shmFormat = 0, .width = 1, .height = 1, .stride = 4, .data = HALF}, 400);
    success &= expect(ALPHA.has_value(), "rejected an ARGB8888 frame");
    if (ALPHA) {
        CImage     image(std::span<const uint8_t>{*ALPHA}, IMAGE_FORMAT_PNG);
        const auto P = image.success() ? pixel(image, 0, 0) : std::array<uint8_t, 4>{};
        success &= expect(P[0] == 0 && P[1] == 0 && P[2] >= 126 && P[2] <= 130 && P[3] >= 126 && P[3] <= 130, "lost the alpha channel");
    }

    // Rows of 2 pixels padded to 12 bytes: red, blue, then blue, red.
    std::vector<uint8_t> padded = {0, 0, 255, 255, 255, 0, 0, 255, 9, 9, 9, 9, 255, 0, 0, 255, 0, 0, 255, 255, 9, 9, 9, 9};
    const auto           PADDED = encodePreview({.shmFormat = SHM_XRGB8888, .width = 2, .height = 2, .stride = 12, .data = padded}, 400);
    success &= expect(PADDED.has_value(), "rejected a padded stride");
    if (PADDED) {
        CImage image(std::span<const uint8_t>{*PADDED}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && image.buffer()->size() == Hyprutils::Math::Vector2D{2, 2} && pixel(image, 0, 1) == std::array<uint8_t, 4>{255, 0, 0, 255},
                          "read the stride padding as pixels");
    }

    // Red and blue averaged into one purple pixel.
    const auto AVERAGED = encodePreview({.shmFormat = SHM_XRGB8888, .width = 2, .height = 1, .stride = 12, .data = padded}, 1);
    success &= expect(AVERAGED.has_value(), "rejected a frame to average");
    if (AVERAGED) {
        CImage image(std::span<const uint8_t>{*AVERAGED}, IMAGE_FORMAT_PNG);
        success &= expect(image.success() && pixel(image, 0, 0) == std::array<uint8_t, 4>{127, 0, 127, 255}, "did not average the covered pixels");
    }

    return success ? 0 : 1;
}
