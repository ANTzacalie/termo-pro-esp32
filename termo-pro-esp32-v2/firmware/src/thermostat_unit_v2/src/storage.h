#pragma once
#include "controller.h"
#include "nvs.h"

// Keep the V2 namespace and keys. Never restore a command, peer or a clock
// validity flag from flash. Saved time is only a starting point for ETM.
static bool load_settings(Controller& ui) {
    nvs_handle_t n;
    esp_err_t err = nvs_open("programs", NVS_READONLY, &n);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK) return false;
    auto read = [n](const char* key, int& value, int lo, int hi) {
        int32_t x;
        if (nvs_get_i32(n, key, &x) == ESP_OK && x >= lo && x <= hi) value = x;
    };
    Settings& s = ui.settings;
    read("day_s", s.day_start, 0, 23);
    read("night_s", s.night_start, 0, 23);
    if (s.day_start == s.night_start) {
        s.day_start = 5;
        s.night_start = 21;
    }
    read("hour", ui.clock.hour, 0, 23);
    read("minute", ui.clock.minute, 0, 59);
    read("day", ui.clock.day, 1, 7);
    read("prg_ch", s.active, 0, 5);
    read("ntc_r_d", s.cooling[0], 0, 1440);
    read("ntc_r_n", s.cooling[1], 0, 1440);
    for (int i = 1; i <= 5; ++i) {
        Program& p = s.programs[i];
        char key[12];
        auto temperature = [&](const char* format, float& value) {
            snprintf(key, sizeof key, format, i);
            float x;
            size_t len = sizeof x;
            if (nvs_get_blob(n, key, &x, &len) == ESP_OK && len == sizeof x &&
                isfinite(x) && x >= 5 && x <= 35) value = x;
        };
        temperature("s_p%d", p.start);
        temperature("p_p%d", p.stop);
        if (p.stop < p.start + 0.5f) p = Program{};
        if (scheduled(i)) {
            snprintf(key, sizeof key, "hours_p%d", i);
            uint32_t mask;
            if (nvs_get_u32(n, key, &mask) == ESP_OK) p.hours = mask & all_hours;
        }
    }
    nvs_close(n);
    return true;
}

static bool save_settings(const Controller& ui) {
    nvs_handle_t n;
    if (nvs_open("programs", NVS_READWRITE, &n) != ESP_OK) return false;
    const Settings& s = ui.settings;
    bool ok = true;
    auto put = [&](const char* key, int32_t value) {
        ok = ok && nvs_set_i32(n, key, value) == ESP_OK;
    };
    put("day_s", s.day_start);
    put("night_s", s.night_start);
    put("hour", ui.clock.hour);
    put("minute", ui.clock.minute);
    put("day", ui.clock.day);
    put("ntc_r_d", s.cooling[0]);
    put("ntc_r_n", s.cooling[1]);
    for (int i = 1; i <= 5 && ok; ++i) {
        const Program& p = s.programs[i];
        char key[12];
        snprintf(key, sizeof key, "s_p%d", i);
        ok = ok && nvs_set_blob(n, key, &p.start, sizeof p.start) == ESP_OK;
        snprintf(key, sizeof key, "p_p%d", i);
        ok = ok && nvs_set_blob(n, key, &p.stop, sizeof p.stop) == ESP_OK;
        if (scheduled(i)) {
            snprintf(key, sizeof key, "hours_p%d", i);
            ok = ok && nvs_set_u32(n, key, p.hours) == ESP_OK;
        }
    }
    put("prg_ch", s.active);
    ok = ok && nvs_commit(n) == ESP_OK;
    nvs_close(n);
    return ok;
}
