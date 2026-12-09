#include "settings.h"

#include <Preferences.h>

#include "log.h"

namespace {

Settings current;

}  // namespace

bool loadSettings() {
    Preferences prefs;
    const bool opened = prefs.begin("settings", true);
    String missing;
    // Checking isKey() first keeps the core from logging an error for each absent optional key.
    auto read = [&](const char* key, String& out, const char* fallback) {
        if (opened && prefs.isKey(key)) {
            out = prefs.getString(key);
        } else if (fallback) {
            out = fallback;
        } else {
            missing += missing.isEmpty() ? key : String(",") + key;
        }
    };
    read("home_ssid", current.homeSsid, nullptr);
    read("home_pass", current.homePassword, nullptr);
    read("ez_ssid", current.ezshareSsid, nullptr);
    read("ez_pass", current.ezsharePassword, nullptr);
    read("ota_pass", current.otaPassword, nullptr);
    read("hostname", current.hostname, "ezshare-bridge");
    read("syslog_host", current.syslogHost, "");
    prefs.end();

    if (missing.isEmpty()) return true;
    logEvent("error", "settings_missing", {text("keys", missing)});
    return false;
}

const Settings& settings() { return current; }
