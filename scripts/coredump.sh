#!/usr/bin/env bash
# Downloads the bridge's core dump, decodes it, and erases it: scripts/coredump.sh <host>.
#
# Decoding needs the firmware.elf of the build that crashed. The dump records that build's ID.
# The script looks for a local build with that ID first, then in the store at EZB_ELF_STORE (see
# publish-elf.sh). esp-coredump rejects an ELF from another build. If any step fails, the script
# exits and leaves the dump on the bridge.
set -euo pipefail

host="${1:?usage: coredump.sh <host>}"
password="$(cat .ota-password)"
mkdir -p .pio/coredumps
stamp="$(date +%Y%m%dT%H%M%S)"
dump=".pio/coredumps/${host}-${stamp}.bin"
curl -fsS -m 30 --digest -u "bridge:${password}" -o "$dump" "http://${host}/coredump"
echo "saved $dump"

# The ID is in the dump's ESP_CORE_DUMP_INFO note. The note contains its name padded to 20 bytes,
# a 4-byte version, and then the ID's hex digits padded with NULs.
id="$(python3 -I -c '
import re, sys
data = open(sys.argv[1], "rb").read()
i = data.find(b"ESP_CORE_DUMP_INFO\0")
m = re.fullmatch(rb"[0-9a-f]{9,64}", data[i + 24:i + 88].split(b"\0")[0]) if i >= 0 else None
if not m:
    sys.exit("no build ID in the dump")
print(m.group()[:9].decode())
' "$dump")"
echo "the crashed build is ${id}"

elf=""
for candidate in .pio/build/*/firmware.elf; do
  if [[ -f "$candidate" && "$(sha256sum "$candidate" | cut -c1-9)" == "$id" ]]; then
    elf="$candidate"
    break
  fi
done
if [[ -z "$elf" && -n "${EZB_ELF_STORE:-}" ]]; then
  elf=".pio/coredumps/${id}.elf"
  if ! curl -fsS -m 60 -o "$elf" "${EZB_ELF_STORE%/}/${id}/firmware.elf"; then
    echo "build ${id} isn't in the store" >&2
    exit 1
  fi
fi
if [[ -z "$elf" ]]; then
  echo "no local build has ID ${id}, and EZB_ELF_STORE is unset" >&2
  exit 1
fi
uvx --from esp-coredump==1.18.1 esp-coredump info_corefile -t raw -c "$dump" \
  -g "${HOME}/.platformio/packages/tool-riscv32-esp-elf-gdb/bin/riscv32-esp-elf-gdb" "$elf"

curl -fsS -m 10 --digest -X DELETE -u "bridge:${password}" "http://${host}/coredump"
echo "erased the dump on ${host}"
