#pragma once
#include "../../protocol.h"

class Relay {
    bool have_command = false;
    bool pressed = false, raw = false, armed = false;
    uint32_t changed, last_command = 0;
public:
    bool manual = false, demand = false;
    explicit Relay(uint32_t now) : changed(now) {}

    bool output() const { return manual || demand; }

    void request(bool on, uint32_t now) {
        demand = on;
        have_command = true;
        last_command = now;
    }

    bool expire(uint32_t now) {
        if (!have_command || now - last_command < LINK_TIMEOUT_MS) return false;
        have_command = false;
        demand = false;
        return true;
    }

    // A held switch at boot or a bouncing contact must not latch manual ON.
    bool button(bool down, uint32_t now) {
        if (down != raw) {
            changed = now;
            raw = down;
        }
        if (now - changed < 40) return false;
        if (!raw) armed = true;
        const bool toggle = armed && raw && !pressed;
        if (toggle) manual = !manual;
        pressed = raw;
        return toggle;
    }
};
