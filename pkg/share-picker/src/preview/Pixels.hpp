#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// A CPU frame as wl_shm delivers it.
struct SFrame {
    uint32_t                 shmFormat = 0; // wl_shm.format
    uint32_t                 width     = 0;
    uint32_t                 height    = 0;
    uint32_t                 stride    = 0;
    bool                     yInvert   = false;
    std::span<const uint8_t> data;
};

bool isSupportedFormat(uint32_t shmFormat);

// Upright, at most maxWidth wide, PNG encoded. nullopt for unsupported formats and bad frames.
std::optional<std::vector<uint8_t>> encodePreview(const SFrame& frame, uint32_t maxWidth);
