// ESP-IDF saves an ELF core dump to the `coredump` flash partition when the bridge panics or a task
// or interrupt watchdog resets it. This module logs a summary of the dump, serves it over HTTP,
// and erases it.
#pragma once

#include <Arduino.h>

#include <functional>

// Returns true if the `coredump` partition contains a valid core dump.
bool coredumpPresent();

// Logs a `crashed` event with the dump's summary when this boot follows a panic or a watchdog
// reset.
// Call it after logging starts.
void logCrash();

// Calls `onSize` with the dump's length, then writes the dump to `out`. Returns false when there's
// no dump or flash can't be read.
bool sendCoredump(const std::function<void(size_t)>& onSize, Print& out);

// Erases the dump. Returns false if the erase fails.
bool eraseCoredump();
