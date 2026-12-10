#include "firmware.h"

#include <Preferences.h>
#include <Ticker.h>
#include <esp_app_desc.h>
#include <esp_ota_ops.h>

#include <optional>

#include "config.h"
#include "log.h"

// The Arduino core marks a new image valid as soon as it boots unless this function returns true.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr float kConfirmDeadlineSeconds = 5 * 60;
constexpr uint32_t kSettleMs = 60 * 1000;

// A new image stores its version in NVS (the chip's key-value flash store) until it confirms
// itself. The bootloader records only that it rejected an image, so the previous image reads this
// version to log which one.
constexpr const char* kNamespace = "firmware";
constexpr const char* kTryingKey = "trying";

enum class ImageState { Confirmed, Pending, ConfirmFailed };

Ticker deadline;
ImageState state = ImageState::Confirmed;
std::optional<uint32_t> loopStartMs;  // set on the first loop() call

String loadTrying() {
    Preferences prefs;
    // `mise run settings` erases this namespace, and a read-only open of a missing namespace logs
    // an error on every boot. A read-write open creates the namespace instead. getString() logs an
    // error when the key is missing, so check isKey() first.
    if (!prefs.begin(kNamespace, false)) return "";
    const String version = prefs.isKey(kTryingKey) ? prefs.getString(kTryingKey) : String();
    prefs.end();
    return version;
}

void storeTrying(const char* version) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false)) return;
    if (version == nullptr) {
        prefs.remove(kTryingKey);
    } else {
        prefs.putString(kTryingKey, version);
    }
    prefs.end();
}

bool pendingVerify() {
    esp_ota_img_states_t ota;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &ota) == ESP_OK &&
           ota == ESP_OTA_IMG_PENDING_VERIFY;
}

}  // namespace

void startFirmwareCheck() {
    if (!pendingVerify()) return;
    state = ImageState::Pending;
    storeTrying(BRIDGE_VERSION);
    // The bootloader rejects an image that is still unconfirmed when the bridge restarts.
    deadline.once(kConfirmDeadlineSeconds, [] { esp_restart(); });
}

void logRejectedImage() {
    if (state != ImageState::Confirmed) return;
    const String trying = loadTrying();
    if (trying.isEmpty()) return;
    if (trying != BRIDGE_VERSION) logEvent("warn", "image_rejected", {text("version", trying)});
    storeTrying(nullptr);
}

void confirmFirmwareWhenSettled() {
    if (state != ImageState::Pending) return;
    if (!loopStartMs) loopStartMs = millis();
    if (millis() - *loopStartMs < kSettleMs) return;
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err != ESP_OK) {
        // The deadline stays set, so the bridge restarts into the previous image.
        logEvent("error", "confirm_failed", {text("error", esp_err_to_name(err))});
        state = ImageState::ConfirmFailed;
        return;
    }
    deadline.detach();
    storeTrying(nullptr);
    state = ImageState::Confirmed;
    logEvent("info", "image_confirmed", {text("version", BRIDGE_VERSION)});
}

bool firmwareConfirmed() { return state == ImageState::Confirmed; }

String buildId() {
    // 9 hex digits and a NUL. ESP-IDF's prebuilt libraries set CONFIG_APP_RETRIEVE_LEN_ELF_SHA
    // to 9.
    char id[10];
    esp_app_get_elf_sha256(id, sizeof(id));
    return String(id);
}
