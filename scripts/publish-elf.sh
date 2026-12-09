#!/usr/bin/env bash
# Uploads a PlatformIO environment's firmware.elf to the package store under its build ID, so
# `mise run coredump` can decode a crash from any installed build. The build ID is the first 9
# hex digits of the ELF's SHA-256. scripts/install.sh runs `scripts/publish-elf.sh <c6 or
# c6-ota>` before it installs the firmware. The script takes the environment name because each
# environment builds its own ELF.
#
#   EZB_ELF_STORE        base URL for the ELFs, for example
#                        https://packages.example/raw/ezshare-bridge/elf.
#                        If it's unset, the script skips publishing.
#   EZB_STORE_USER       the store's upload user
#   EZB_STORE_PASSWORD   a 1Password reference (op://...) to that user's password
#   EZB_OP               the 1Password command to read it with; defaults to op
#
# Set them in mise.local.toml. The store must keep files immutable. Uploading the same bytes
# again succeeds, and uploading different bytes under the same ID fails. A failed upload stops
# the install.
set -euo pipefail

elf=".pio/build/${1:?usage: publish-elf.sh <environment>}/firmware.elf"
if [[ -z "${EZB_ELF_STORE:-}" ]]; then
  echo "EZB_ELF_STORE is unset: not publishing $elf" >&2
  exit 0
fi
: "${EZB_STORE_USER:?set EZB_STORE_USER in mise.local.toml}"
: "${EZB_STORE_PASSWORD:?set EZB_STORE_PASSWORD in mise.local.toml}"

id="$(sha256sum "$elf" | cut -c1-9)"
digest="$(openssl dgst -sha256 -binary "$elf" | base64)"
password="$("${EZB_OP:-op}" read "$EZB_STORE_PASSWORD")"
url="${EZB_ELF_STORE%/}/${id}/firmware.elf"
# NORA checks the body against Repr-Digest, so a corrupted upload fails.
curl -fsS -m 60 -u "${EZB_STORE_USER}:${password}" -H "Repr-Digest: sha-256=:${digest}:" \
  -T "$elf" "$url" >/dev/null
echo "published build ${id} to ${url}"
