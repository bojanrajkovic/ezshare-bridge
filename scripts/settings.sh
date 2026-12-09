#!/usr/bin/env bash
# Writes the bridge's settings from two 1Password items to its NVS partition over USB, and the
# OTA password to .ota-password (gitignored) for the ota, restart and coredump tasks. Values
# are never printed.
#
#   EZB_OP_VAULT       vault ID holding both items
#   EZB_WIFI_ITEM      item with fields labelled wifi_network and wifi_password (home network)
#   EZB_BRIDGE_ITEM    item with fields labelled ezshare_ssid, ezshare_password, ota_password,
#                      and optionally hostname and syslog_host
#   EZB_HOSTNAME       optional; overrides the item's hostname, for a second board
#   EZB_OP             optional; the 1Password command to run, such as op-gate; defaults to op
#
# Set them in mise.local.toml. With the real `op`, the script signs in first, so you type your
# password once per run. Writing the partition replaces everything in it. esptool then resets
# the board, which rolls back an OTA update that hasn't confirmed itself yet. The bridge doesn't
# log that rollback as image_rejected, because the rewrite erased the record it reads. Don't run
# this during an update.
set -euo pipefail

: "${EZB_OP_VAULT:?set EZB_OP_VAULT in mise.local.toml}"
: "${EZB_WIFI_ITEM:?set EZB_WIFI_ITEM in mise.local.toml}"
: "${EZB_BRIDGE_ITEM:?set EZB_BRIDGE_ITEM in mise.local.toml}"

op="${EZB_OP:-op}"
for tool in "$op" jq uvx; do
  command -v "$tool" >/dev/null || { echo "error: $tool not found" >&2; exit 1; }
done

if [[ "$op" == op ]] && ! op whoami >/dev/null 2>&1; then
  session="$(op signin)"
  eval "$session"
fi

wifi="$("$op" item get "$EZB_WIFI_ITEM" --vault "$EZB_OP_VAULT" --format json)"
bridge="$("$op" item get "$EZB_BRIDGE_ITEM" --vault "$EZB_OP_VAULT" --format json)"

# Prints the field's value. jq exits non-zero if the field is missing or empty.
field() {
  jq -er --arg l "$2" '[.fields[]? | select(.label == $l) | .value // empty] | first | select(. != null and . != "")' <<<"$1" \
    || { echo "error: 1Password item is missing field '$2'" >&2; exit 1; }
}

# Read each field into a variable first. set -e stops the script when an assignment's $(...)
# fails, but not when a $(...) inside another command's arguments fails.
home_ssid="$(field "$wifi" wifi_network)"
home_password="$(field "$wifi" wifi_password)"
ezshare_ssid="$(field "$bridge" ezshare_ssid)"
ezshare_password="$(field "$bridge" ezshare_password)"
ota_password="$(field "$bridge" ota_password)"
hostname="${EZB_HOSTNAME:-}"
[[ -n "$hostname" ]] || hostname="$(field "$bridge" hostname 2>/dev/null)" || hostname=""
syslog_host="$(field "$bridge" syslog_host 2>/dev/null)" || syslog_host=""

root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
chmod 700 "$work"

# Prints one CSV row for a key. jq quotes the value, so commas and quotes in a password stay intact.
row() { jq -nr --arg k "$1" --arg v "$2" '[$k, "data", "string", $v] | @csv'; }
{
  echo "key,type,encoding,value"
  echo "settings,namespace,,"
  row home_ssid "$home_ssid"
  row home_pass "$home_password"
  row ez_ssid "$ezshare_ssid"
  row ez_pass "$ezshare_password"
  row ota_pass "$ota_password"
  if [[ -n "$hostname" ]]; then row hostname "$hostname"; fi
  if [[ -n "$syslog_host" ]]; then row syslog_host "$syslog_host"; fi
} >"$work/settings.csv"

# min_spiffs.csv puts the nvs partition at 0x9000, with 20 KB (0x5000).
uvx --from esp-idf-nvs-partition-gen==0.4.0 python -m esp_idf_nvs_partition_gen \
  generate "$work/settings.csv" "$work/nvs.bin" 0x5000 >/dev/null
# esptool resets the board when it's done, and the bridge boots with the new settings.
uvx --from esptool==5.7.0 esptool --chip esp32c6 write-flash 0x9000 "$work/nvs.bin"

printf '%s' "$ota_password" >"$work/ota-password"
chmod 600 "$work/ota-password"
mv "$work/ota-password" "$root/.ota-password"
echo "wrote the settings and $root/.ota-password"
