#include "coredump.h"

#include <esp_core_dump.h>
#include <esp_flash.h>
#include <esp_system.h>

#include "log.h"

namespace {

String hex(uint32_t value) {
    char buf[11];
    snprintf(buf, sizeof(buf), "0x%08lx", static_cast<unsigned long>(value));
    return String(buf);
}

// Returns true for resets that go through the panic handler, which writes the dump. Other
// watchdog resets (ESP_RST_WDT) bypass the panic handler, so any dump in flash comes from an
// earlier crash.
bool crashReset() {
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT: return true;
        default: return false;
    }
}

}  // namespace

bool coredumpPresent() { return esp_core_dump_image_check() == ESP_OK; }

void logCrash() {
    if (!crashReset() || !coredumpPresent()) return;
    // The summary is too big for the main task's stack.
    auto summary = std::make_unique<esp_core_dump_summary_t>();
    if (const esp_err_t err = esp_core_dump_get_summary(summary.get()); err != ESP_OK) {
        logEvent("error", "crashed", {text("error", esp_err_to_name(err))});
        return;
    }
    const String id(reinterpret_cast<const char*>(summary->app_elf_sha256),
                     strnlen(reinterpret_cast<const char*>(summary->app_elf_sha256), APP_ELF_SHA256_SZ));
    logEvent("error", "crashed",
             {text("task", String(summary->exc_task)), text("pc", hex(summary->exc_pc)),
              text("ra", hex(summary->ex_info.ra)), text("mcause", hex(summary->ex_info.mcause)),
              text("mtval", hex(summary->ex_info.mtval)), text("build_id", id.substring(0, 9))});
}

bool sendCoredump(const std::function<void(size_t)>& onSize, Print& out) {
    size_t addr = 0;
    size_t size = 0;
    if (esp_core_dump_image_get(&addr, &size) != ESP_OK) return false;
    onSize(size);
    uint8_t buf[1024];
    for (size_t off = 0; off < size;) {
        const size_t n = std::min(sizeof(buf), size - off);
        if (esp_flash_read(nullptr, buf, addr + off, n) != ESP_OK) return false;
        if (out.write(buf, n) != n) return false;
        off += n;
    }
    return true;
}

bool eraseCoredump() { return esp_core_dump_image_erase() == ESP_OK; }
