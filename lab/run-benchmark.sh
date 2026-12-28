#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
if pgrep -ix openrgb >/dev/null; then
    echo "Close OpenRGB completely (including any tray/server instance) and retry." >&2
    exit 1
fi
if [[ ! -x ./benchmark ]]; then
    echo "Compile first using make." >&2
    exit 1
fi
if (( EUID == 0 )); then
    echo "Run as your regular desktop user, not root." >&2
    exit 1
fi
exec ./benchmark "$@"
