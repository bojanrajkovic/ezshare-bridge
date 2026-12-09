// Settings that differ between installs: network credentials, the OTA password, and names.
// They're stored in the NVS partition, which `mise run settings` writes over USB and OTA updates
// leave alone. Storing them there keeps secrets out of the firmware image.
#pragma once

#include <Arduino.h>

struct Settings {
    String homeSsid;
    String homePassword;
    String ezshareSsid;
    String ezsharePassword;
    String otaPassword;  // also the password for the web endpoints that need a login
    String hostname;     // sent with DHCP requests and announced over mDNS
    String syslogHost;   // empty turns log shipping off
};

// Reads the settings from NVS. If a required setting is missing, logs `settings_missing` with the
// missing keys and returns false.
bool loadSettings();

// Returns the settings that loadSettings() read.
const Settings& settings();
