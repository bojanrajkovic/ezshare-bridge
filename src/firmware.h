// Rolls back a bad OTA update. A new image from an OTA update must confirm itself within five
// minutes. If the bridge restarts before then, for any reason, the bootloader boots the previous
// image.
#pragma once

#include <Arduino.h>

// When the running image is new and unconfirmed, starts a five-minute timer that restarts the
// bridge. Call it first in setup().
void startFirmwareCheck();

// Logs image_rejected if the bootloader rejected a new image and booted this one instead. Call it
// once logging works.
void logRejectedImage();

// Confirms the image once loop() has run for a minute, so the bootloader keeps it. Call it from
// loop().
void confirmFirmwareWhenSettled();

// Returns the running image's build ID, the first 9 hex digits of the SHA-256 of its
// firmware.elf. scripts/publish-elf.sh stores the ELF under this ID in the package store. Core
// dumps include the ID too.
String buildId();

// Returns true once the running image is confirmed. Syncs wait for confirmation, so the
// five-minute timer can't restart the bridge during a long sync.
bool firmwareConfirmed();
