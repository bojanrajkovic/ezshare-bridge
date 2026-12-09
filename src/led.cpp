#include "led.h"

#include <Arduino.h>
#include <Ticker.h>

#include <atomic>

#include "config.h"

namespace {

constexpr uint32_t kTickMs = 100;
constexpr uint8_t kTicksPerCycle = 20;

// step() runs in the timer task, so the variables it shares with setLed() are atomic.
Ticker ticker;
std::atomic<uint32_t> litTicks{0};  // bit n set: lit during tick n of each 2-second cycle
uint8_t tick = 0;
constexpr uint32_t kFailedTicks = 5 * 60 * 1000 / kTickMs;  // the failure pattern shows for 5 minutes
std::atomic<uint32_t> ticksLeft{0};                         // 0: the pattern doesn't expire

void step() {
    if (ticksLeft != 0 && --ticksLeft == 0) litTicks = 0;
    digitalWrite(kLedPin, (litTicks >> tick) & 1 ? LOW : HIGH);
    tick = (tick + 1) % kTicksPerCycle;
}

}  // namespace

void startLed() {
    pinMode(kLedPin, OUTPUT);
    digitalWrite(kLedPin, HIGH);
    ticker.attach_ms(kTickMs, step);
}

void setLed(LedPattern pattern) {
    ticksLeft = pattern == LedPattern::Failed ? kFailedTicks : 0;
    switch (pattern) {
        case LedPattern::Off: litTicks = 0; break;
        case LedPattern::Syncing: litTicks = (1u << 0) | (1u << 10); break;
        case LedPattern::Failed: litTicks = (1u << 0) | (1u << 2); break;
    }
}
