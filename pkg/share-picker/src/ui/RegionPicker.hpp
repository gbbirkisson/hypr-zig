// Ported from xdg-desktop-portal-hyprland hyprland-share-picker, BSD-3-Clause, see LICENSE.xdph.
#pragma once

#include "PickerData.hpp"

#include <optional>
#include <vector>

std::optional<SSelection> selectRegion(const std::vector<SOutputEntry>& outputs);
