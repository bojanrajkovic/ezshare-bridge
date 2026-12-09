#include "sd.h"

#include <SD.h>
#include <SPI.h>
#include <ff.h>

#include "config.h"
#include "ezshare.h"

namespace {

// FatFs identifies a volume by its drive number. The SD library assigns the first free number,
// and the microSD is the only FAT volume the firmware mounts, so it's always drive 0.
constexpr const char* kDrive = "0:";

// The board's traces are short, so the card runs well above the library's 4 MHz default.
constexpr uint32_t kSpiHz = 20000000;

}  // namespace

bool mountSd() {
    SPI.begin(kSdSckPin, kSdMisoPin, kSdMosiPin, kSdCsPin);
    return SD.begin(kSdCsPin, SPI, kSpiHz);
}

// Reads the folder through FatFs, whose directory read returns each entry's size and date.
// Calling SD.open() on every entry would search the folder once per entry, and DATALOG/ gains a
// folder every night.
bool forEachEntry(const String& path, const std::function<void(const SdEntry&)>& visit) {
    const String fatPath = String(kDrive) + path;
    FF_DIR dir;
    if (f_opendir(&dir, fatPath.c_str()) != FR_OK) return false;
    FILINFO info;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        std::tm t = ezshare::fatTime(info.fdate, info.ftime);
        visit({info.fname, (info.fattrib & AM_DIR) != 0, info.fsize, mktime(&t)});
    }
    f_closedir(&dir);
    return true;
}

std::optional<uint64_t> sdFreeBytes() {
    DWORD freeClusters = 0;
    FATFS* fs = nullptr;
    if (f_getfree(kDrive, &freeClusters, &fs) != FR_OK) return std::nullopt;
    return static_cast<uint64_t>(freeClusters) * fs->csize * fs->ssize;
}
