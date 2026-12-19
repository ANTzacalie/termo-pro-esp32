#pragma once
#include "controller.h"

// One debounced mask prevents a two-button hold from leaking single presses.
class Buttons {
    uint8_t raw = 0, held = 0;
    uint32_t changed = 0, since = 0, repeat_at = 0;
    bool consumed = false, chord = false, armed = false;
public:
    bool poll(uint8_t mask, uint32_t now, const Controller& ui, Key& key) {
        if (mask != raw) {
            changed = now;
            raw = mask;
        }
        if (now - changed < 35) return false;
        if (!raw) armed = true;
        if (!armed) return false;
        if (held != raw) {
            const uint8_t previous = held;
            held = raw;
            if (chord) {
                // Use the time both switches were down, even for staggered releases.
                const bool on = !consumed && previous == 3 && held < 3 &&
                                now - since >= 10000 && now - since < 15000;
                consumed = true;
                chord = held != 0;
                if (on) key = Key::ManualOn;
                return on;
            }
            if (held) {
                since = repeat_at = now;
                consumed = auto_sent = false;
                chord = (held & (held - 1)) != 0;
                if (chord && (held != 3 || ui.screen != Screen::Home)) consumed = true;
                return false;
            }
            if (consumed) return false;
            if (previous == 1) key = Key::Up;
            else if (previous == 2) key = Key::Down;
            else if (previous == 4) key = Key::Menu;
            else if (previous == 8) key = Key::Save;
            else return false;
            return true;
        }
        if (!held || chord) return false;
        const uint32_t elapsed = now - since;
        if (held == 4 && !consumed && elapsed >= 1400) {
            key = ui.screen == Screen::Home ? Key::Menu : Key::Cancel;
        } else if (ui.screen == Screen::Home) {
            if (held == 1 && elapsed >= 2000 && !consumed) key = Key::Classic;
            else if (held == 2 && elapsed >= 10000 && !auto_sent) {
                key = Key::Auto;
                auto_sent = true;
            } else if (held == 2 && elapsed >= 5000 && !consumed) {
                key = Key::ManualOff;
                auto_sent = false;
            } else return false;
        } else {
            const bool value = ui.screen == Screen::Temp || ui.screen == Screen::Time ||
                               ui.screen == Screen::DayNight;
            if (held > 2 || elapsed < 600 || now - repeat_at < 150 ||
                (ui.classic && (!value || held == 2))) return false;
            key = held == 1 ? Key::Up : Key::Down;
            repeat_at = now;
        }
        consumed = true;
        return true;
    }

    bool active() const { return raw || held; }
    bool restart(uint32_t now) const { return chord && !consumed && held == 3 && raw == 3 && now - since >= 15000; }
private:
    bool auto_sent = false;
};
