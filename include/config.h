// Build-time settings. Credentials come from secrets.h; everything else has a default that
// secrets.h (or -D build flags) can override.
#pragma once

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "include/secrets.h is missing: copy include/secrets.h.example or run `mise run secrets`"
#endif

#ifndef BRIDGE_HOSTNAME
#define BRIDGE_HOSTNAME "ezshare-bridge"
#endif

#ifndef BRIDGE_VERSION
#define BRIDGE_VERSION "dev"
#endif

// The card always serves on this address on its own network.
#ifndef EZSHARE_HOST
#define EZSHARE_HOST "192.168.4.1"
#endif

// POSIX TZ string for the CPAP's clock. DATALOG folder names and the card's timestamps
// are in this zone.
#ifndef TZ_STRING
#define TZ_STRING "EST5EDT,M3.2.0,M11.1.0"
#endif

#ifndef NTP_SERVER
#define NTP_SERVER "pool.ntp.org"
#endif

// Sync runs every SYNC_INTERVAL_MINUTES, only between these local hours, so the bridge
// stays off the card while the CPAP is recording at night.
#ifndef SYNC_INTERVAL_MINUTES
#define SYNC_INTERVAL_MINUTES 60
#endif
#ifndef SYNC_WINDOW_START_HOUR
#define SYNC_WINDOW_START_HOUR 9
#endif
#ifndef SYNC_WINDOW_END_HOUR
#define SYNC_WINDOW_END_HOUR 18
#endif

// DATALOG folders this many days old or newer are checked every run. A night the bridge has
// whole costs a few dozen probes: only its newest session and its EVE and CSL are re-checked,
// and only names after its newest file are searched for.
#ifndef LOOKBACK_DAYS
#define LOOKBACK_DAYS 7
#endif

// After this long on the card's network, the bridge goes home even with work left. It's long
// enough for a night's copy (10-20 MB at about 5 KB/s); it exists so a hung run can't keep the
// bridge off the home network, where nothing can reach it.
#ifndef SYNC_TIME_BUDGET_SECONDS
#define SYNC_TIME_BUDGET_SECONDS 5400
#endif

#ifndef JOIN_TIMEOUT_SECONDS
#define JOIN_TIMEOUT_SECONDS 30
#endif

// Syslog receiver for log lines (RFC 5424 over UDP). Empty turns shipping off.
#ifndef SYSLOG_HOST
#define SYSLOG_HOST ""
#endif
#ifndef SYSLOG_PORT
#define SYSLOG_PORT 514
#endif

// The Silocity Labs ESP32 MiniSD connects its microSD slot to the XIAO ESP32-C6 over SPI. The
// firmware ignores the slot's card-detect switch (GPIO16), because mounting an empty slot fails.
constexpr int kSdCsPin = 2;
constexpr int kSdMosiPin = 21;
constexpr int kSdSckPin = 22;
constexpr int kSdMisoPin = 23;

// The XIAO's user LED, lit when the pin is LOW.
constexpr int kLedPin = 15;

// The XIAO ESP32-C6 picks its antenna with an RF switch: GPIO3 LOW powers the switch, and
// GPIO14 HIGH selects the U.FL connector instead of the onboard ceramic antenna.
constexpr int kRfSwitchPowerPin = 3;
constexpr int kAntennaSelectPin = 14;
