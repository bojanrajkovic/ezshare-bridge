// Mounts the bridge's microSD, lists its folders and measures its free space. Other code reads
// and writes files through the SD object as usual.
#pragma once

#include <Arduino.h>
#include <time.h>

#include <functional>
#include <optional>

bool mountSd();

struct SdEntry {
    String name;
    bool isDir;
    uint64_t size;
    time_t modified;
};

// Calls `visit` with each entry of the folder at `path` ("/" for the root). Returns false when the
// folder can't be opened.
bool forEachEntry(const String& path, const std::function<void(const SdEntry&)>& visit);

// Returns the card's free space in bytes, or nothing when the card can't report it. It scans the
// whole FAT, so it's slow.
std::optional<uint64_t> sdFreeBytes();
