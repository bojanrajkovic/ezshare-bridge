// ez Share bridge: copies the CPAP's data from an ez Share Wi-Fi SD card to a microSD, and
// serves it over HTTP for a puller on the home network. See README.md.
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_system.h>
#include <time.h>

#include "config.h"
#include "coredump.h"
#include "ezshare.h"
#include "firmware.h"
#include "led.h"
#include "log.h"
#include "sd.h"
#include "settings.h"
#include "state.h"
#include "sync.h"
#include "web.h"

Metrics metrics;

namespace {

// 0 means no run yet. Set from millis() with the low bit forced on, so it's never 0.
uint32_t lastSyncAttemptMs = 0;
uint32_t lastShipMs = 0;
constexpr uint32_t kShipIntervalMs = 10000;

void startMdns() {
    MDNS.end();
    if (MDNS.begin(settings().hostname.c_str())) {
        MDNS.addService("http", "tcp", 80);
        MDNS.enableArduino(3232, true);
    }
}

String resetReason() {
    const esp_reset_reason_t reason = esp_reset_reason();
    switch (reason) {
        case ESP_RST_POWERON: return "power_on";
        case ESP_RST_EXT: return "external";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "interrupt_watchdog";
        case ESP_RST_TASK_WDT: return "task_watchdog";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_DEEPSLEEP: return "deep_sleep";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "sdio";
        case ESP_RST_USB: return "usb";
        case ESP_RST_JTAG: return "jtag";
        case ESP_RST_PWR_GLITCH: return "power_glitch";
        case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
        default: return String(static_cast<int>(reason));
    }
}

void useExternalAntenna() {
    pinMode(kRfSwitchPowerPin, OUTPUT);
    digitalWrite(kRfSwitchPowerPin, LOW);
    delay(100);  // Seeed's example waits this long for the switch to power up
    pinMode(kAntennaSelectPin, OUTPUT);
    digitalWrite(kAntennaSelectPin, HIGH);
}

bool timeIsSet() { return time(nullptr) > 1700000000; }

bool syncDue() {
    if (!timeIsSet() || !firmwareConfirmed()) return false;
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    if (!ezshare::inWindow(local.tm_hour, SYNC_WINDOW_START_HOUR, SYNC_WINDOW_END_HOUR)) return false;
    return lastSyncAttemptMs == 0 || millis() - lastSyncAttemptMs >= SYNC_INTERVAL_MINUTES * 60000UL;
}

}  // namespace

void setup() {
    Serial.begin(115200);
    Serial.printf("\nezshare-bridge %s\n", BRIDGE_VERSION);
    startFirmwareCheck();
    startLed();

    useExternalAntenna();
    metrics.sdOk = mountSd();
    if (!metrics.sdOk) Serial.println("microSD did not mount");
    if (!loadSettings()) {
        // The bridge can't join a network without its settings, so it waits here until `mise run
        // settings` writes them and resets the board. The failure pattern stops after 5 minutes,
        // so the loop sets it again every minute.
        for (;;) {
            setLed(LedPattern::Failed);
            Serial.println("no settings: run `mise run settings`");
            delay(60000);
        }
    }

    WiFi.persistent(false);  // the settings already store the credentials, so stop the Wi-Fi core from writing its own copy
    WiFi.setHostname(settings().hostname.c_str());  // the core sends it in DHCP requests once mode() starts the station
    WiFi.mode(WIFI_STA);
    // Modem sleep turns the radio off between beacons. On a weak link it drops and delays enough
    // packets to cut file downloads short, and the bridge runs on USB power anyway.
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    while (!connectWifi(settings().homeSsid.c_str(), settings().homePassword.c_str(), JOIN_TIMEOUT_SECONDS * 1000UL)) {
        Serial.println("home network: retrying");
    }
    configTzTime(TZ_STRING, NTP_SERVER);
    // Give NTP a moment so the boot line carries a real timestamp; "up" orders it regardless.
    for (int i = 0; i < 50 && time(nullptr) < 1700000000; ++i) delay(100);
    logEvent("info", "boot",
             {text("version", BRIDGE_VERSION), text("build_id", buildId()), text("reset_reason", resetReason()),
              text("ip", WiFi.localIP().toString()), num("sd_ok", metrics.sdOk ? 1 : 0),
              num("lookback_days", LOOKBACK_DAYS)});
    logRejectedImage();
    logCrash();

    ArduinoOTA.setHostname(settings().hostname.c_str());
    ArduinoOTA.setPassword(settings().otaPassword.c_str());
    ArduinoOTA.setMdnsEnabled(false);  // startMdns() announces the OTA service
    ArduinoOTA.begin();
    startMdns();
    startWeb();
}

void loop() {
    handleWeb();
    ArduinoOTA.handle();
    confirmFirmwareWhenSettled();

    if (millis() - lastShipMs >= kShipIntervalMs) {
        lastShipMs = millis();
        shipLogs();
    }

    if (!syncDue()) return;
    lastSyncAttemptMs = millis() | 1;
    setLed(LedPattern::Syncing);
    const SyncResult result = runSync();
    // A run that ran out of time isn't a failure; the next one carries on.
    setLed(result == SyncResult::Ok || result == SyncResult::TimeBudget ? LedPattern::Off : LedPattern::Failed);
    startMdns();  // the responder doesn't survive leaving the home network
    shipLogs();   // send what the run logged while it was on the card's network
    lastShipMs = millis();
}
