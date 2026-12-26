#!/usr/bin/env bash
# Runs share-picker with share lists built from hyprctl, without xdph. Extra args go to the picker.
# Window handles are only known to xdph; the low 32 bits of the address stand in for them.
set -euo pipefail

# Newest of the package and root builds, unless SHARE_PICKER is set.
here=$(dirname "$0")
bin=${SHARE_PICKER:-$(ls -t "$here/zig-out/bin/share-picker" "$here/../../zig-out/bin/share-picker" 2>/dev/null | head -1 || true)}

XDPH_OUTPUT_SHARING_LIST=$(hyprctl -j monitors | jq -j '.[] | "\(.name | utf8bytelength):\(.name):\(.x):\(.y):\(.width):\(.height);"')
XDPH_WORKSPACE_SHARING_LIST_V3=$(hyprctl -j workspaces | jq -j '.[] | select(.id > 0) | "\(.id)[HN>]\(.name | utf8bytelength):\(.name)[HM>]1:\(.monitor | utf8bytelength):\(.monitor)[HE>]"')
XDPH_WINDOW_SHARING_LIST=""
while IFS=$'\t' read -r address class title; do
  a=$((address))
  XDPH_WINDOW_SHARING_LIST+="$((a & 0xFFFFFFFF))[HC>]$class[HT>]$title[HE>]$a[HA>]"
done < <(hyprctl -j clients | jq -r '.[] | select(.mapped) | [.address, .class, .title] | @tsv')
XDPH_WINDOW_SHARING_LIST+=${DEV_EXTRA_WINDOWS:-}
export XDPH_OUTPUT_SHARING_LIST XDPH_WINDOW_SHARING_LIST XDPH_WORKSPACE_SHARING_LIST_V3

"$bin" "$@"
