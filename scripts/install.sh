#!/usr/bin/env bash
# Builds the firmware, publishes its ELF (see publish-elf.sh), and installs it:
#   scripts/install.sh c6               over USB
#   scripts/install.sh c6-ota <host>    over Wi-Fi
# If the tree changed after the first build, PlatformIO's upload step rebuilds the firmware.
# The script then publishes the new ELF too, so the store has an ELF for every installed build.
set -euo pipefail

env="${1:?usage: install.sh <c6 or c6-ota> [host]}"
elf=".pio/build/${env}/firmware.elf"
pio() { uvx --from platformio==6.2.0 pio "$@"; }

pio run -e "$env"
scripts/publish-elf.sh "$env"
published="$(sha256sum "$elf")"
if [[ "$env" == c6-ota ]]; then
  EZB_OTA_PASSWORD="$(cat .ota-password)" pio run -e "$env" -t upload --upload-port "${2:?usage: install.sh c6-ota <host>}"
else
  pio run -e "$env" -t upload
fi
if [[ "$(sha256sum "$elf")" != "$published" ]]; then
  scripts/publish-elf.sh "$env"
fi
