#include "thermostat.h"
#include "buttons.h"
#include "storage.h"
#include "esp_rom_uart.h"

bool last_command = false;
float ext_temp = NAN;
local* local::instance = nullptr;
static Controller ui;
static Buttons buttons;
static local radio;
static uint32_t last_light_ms = 0;

static uint32_t time_ms() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

//  LCD BACKLIGHT BRIGHTNESS THRESHOLDS  (12-bit ADC values)
enum brightness_control : uint16_t {

    LOW_BC     = 1200,
    LOW_H_BC   = 1800,
    MEDIUM_BC  = 2400,
    INTER_NC   = 2900,
    HIGH_BC    = 3400,
    ULTRA_BC   = 3800,
    ULTRA_H_BC = 4000

};

// Set the internal RTC from explicit hour/minute/weekday values.
// Uses a fixed dummy date (Mon 1 Jan 2024) shifted by weekday offset.
static void set_time(int h, int m, int weekday, int seconds = 0) {

    struct tm t = {};

    t.tm_year  = 2024 - 1900;
    t.tm_mon   = 0;
    t.tm_mday  = 1 + (weekday - 1); // align calendar weekday
    t.tm_hour  = h;
    t.tm_min   = m;
    t.tm_sec   = seconds;
    t.tm_isdst = -1;

    time_t epoch = mktime(&t);

    struct timeval tv;
    tv.tv_sec  = epoch;
    tv.tv_usec = 0;

    settimeofday(&tv, nullptr);

}
 
// Read current time back from the internal RTC.
static void read_time(int &h, int &m, int &weekday) {

    time_t now = time(nullptr);
    struct tm ti;
    localtime_r(&now, &ti);

    h       = ti.tm_hour;
    m       = ti.tm_min;
    weekday = (ti.tm_wday == 0) ? 7 : ti.tm_wday; // Sun = 0 -> 7

}

static void update_lcd_brightness(uint32_t now) {

    if ((uint32_t)(now - last_light_ms) < 1000) {
        return;
    }

    last_light_ms = now;
    sensor.readPhotoresistorValue();

    const int raw = sensor.getLight();
    uint32_t duty = 50;

    if      (raw >= ULTRA_H_BC)  duty = 255;
    else if (raw >= ULTRA_BC  )  duty = 230;
    else if (raw >= HIGH_BC   )  duty = 205;
    else if (raw >= INTER_NC  )  duty = 175;
    else if (raw >= MEDIUM_BC )  duty = 145;
    else if (raw >= LOW_H_BC  )  duty = 115;
    else if (raw >= LOW_BC    )  duty = 85;

    static uint32_t previous = 0;
    if (previous != duty) {
        sensor.setBrightness(duty);
        ESP_LOGI(TAG_TH, "GPIO34=%d backlight=%u", raw, unsigned(duty));
        previous = duty;
    }

}

static uint8_t read_keys() {
    return (!gpio_get_level(BUTTON_UP_PIN)) |
           (!gpio_get_level(BUTTON_DOWN_PIN) << 1) |
           (!gpio_get_level(BUTTON_MENU_PIN) << 2) |
           (!gpio_get_level(BUTTON_SAVE_PIN) << 3);
}

static Status status() {
    return {sensor.isValid(), radio.externalAvailable(), radio.connected(),
            radio.actualRelayOn(), radio.remoteManualOn(), last_command,
            sensor.getTemperature(), sensor.getHumidity(), ext_temp};
}

// Write changed rows only. Glyph 0 is the V1 arrow, never part of a C string.
static void paint(const Display& d) {
    static uint8_t previous[2][16];
    bool changed = false;
    for (int row = 0; row < 2; ++row) {
        const char* text = row ? d.bottom : d.top;
        uint8_t cells[16];
        memset(cells, ' ', sizeof cells);
        memcpy(cells, text, strnlen(text, sizeof cells));
        if (row && d.arrow >= 0 && d.arrow < 16) cells[d.arrow] = 0;
        if (memcmp(cells, previous[row], sizeof cells) == 0) continue;
        lcd.setCursor(0, row);
        for (auto c : cells) lcd.write(c);
        memcpy(previous[row], cells, sizeof cells);
        changed = true;
    }
    if (changed) ESP_LOGI(TAG_TH, "LCD |%-16.16s| |%-16.16s| arrow=%d", d.top, d.bottom, d.arrow);
}

static const char* alert = nullptr;
static uint32_t alert_start = 0;
static void notify(const char* message, uint32_t now) {
    alert = message;
    alert_start = now;
}

static void render(uint32_t now, const Status& m) {
    const uint64_t uptime_ms = esp_timer_get_time() / 1000ULL;
    static uint64_t home_since = uptime_ms;
    if (ui.screen != Screen::Home || ui.page != 0) home_since = uptime_ms;
    Display display = ui.draw(m, uptime_ms - home_since);
    if (alert && now - alert_start < 1500) {
        snprintf(display.top, sizeof display.top, "%s", alert);
        display.bottom[0] = 0;
        display.arrow = -1;
    } else {
        alert = nullptr;
    }
    paint(display);
}

// Optional first clock setting from the USB serial console. Accept only a
// complete "ETM 6 21:35:10" line at Home, while the clock is still unset.
static void usb_clock(uint32_t now) {
    static char line[16];
    static size_t used = 0;
    uint8_t c;
    for (int i = 0; i < 32 && !esp_rom_output_rx_one_char(&c); ++i) {
        if (c != '\n') {
            if (used < sizeof line - 1) line[used++] = c;
            continue;
        }
        line[used] = 0;
        const bool full = used == 14;
        used = 0;
        if (!full || ui.screen != Screen::Home || memcmp(line, "ETM ", 4) ||
            line[5] != ' ' || line[8] != ':' || line[11] != ':') continue;
        auto pair = [](const char* digits) {
            if (digits[0] < '0' || digits[0] > '9' || digits[1] < '0' || digits[1] > '9') return -1;
            return 10 * (digits[0] - '0') + digits[1] - '0';
        };
        int d = line[4] - '0', h = pair(line + 6), m = pair(line + 9), s = pair(line + 12);
        if (d >= 1 && d <= 7 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) {
            set_time(h, m, d, s);
            ui.clock.valid = true;
            notify("TIME SET USB", now);
            return;
        }
    }
}

static void service(uint32_t now) {
    static uint32_t last_sensor = now - 2500, last_tx = now, last_error = 0;
    static bool dht_fault = false;
    radio.process();
    if (radio.errorTimeMs() != last_error) {
        last_error = radio.errorTimeMs();
        const char* errors[] = {"", "ESP-NOW SEND ERR", "ESP-NOW RX ERROR",
            "SU WDT RESET", "SU VOLTAGE DROP", "SU RESTARTED", "SU STATUS ERROR", "SU NTC ERROR"};
        if (ui.screen == Screen::Home) notify(errors[radio.errorCode()], now);
    }
    if (now - last_sensor >= 2500) {
        last_sensor = now;
        bool good = sensor.readTemperatureHumidity();
        if (!good && !dht_fault && ui.screen == Screen::Home) notify("DHT11 READ ERROR", now);
        dht_fault = !good;
    }
    update_lcd_brightness(now);
    if (!ui.clock.valid) usb_clock(now);
    if (ui.clock.valid) read_time(ui.clock.hour, ui.clock.minute, ui.clock.day);
    const Status m = status();
    Key key;
    Action action = Action::None;
    if (buttons.poll(read_keys(), now, ui, key)) {
        alert = nullptr;
        action = ui.press(key, now);
    } else if (buttons.restart(now)) {
        radio.send(false);
        radio.process();
        delay_s(100);
        esp_restart();
    } else if (!buttons.active()) {
        action = ui.idle(now);
    }
    if (ui.notice) {
        notify(ui.notice, now);
        ui.notice = nullptr;
    }
    if (action == Action::SetTime) set_time(ui.clock.hour, ui.clock.minute, ui.clock.day);

    if (ui.screen == Screen::Home && !ui.manual && ui.settings.active == 5) {
        if (ui.comfort.observe(ui.settings, ui.clock, m, now)) action = Action::Save;
    } else ui.comfort.period = -1;

    const bool demand = ui.demand(m);
    if (demand != last_command || now - last_tx >= HEARTBEAT_MS) {
        radio.send(demand);
        last_tx = now;
        ESP_LOGI(TAG_TH, "P%c request=%d DHT=%d T=%.1f RH=%.1f LDR=%d stack=%u",
                 labels[ui.settings.active], demand, sensor.isValid(), m.room,
                 m.humidity, sensor.getLight(), unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    }
    if (action != Action::None && !save_settings(ui)) notify("NVS SAVE ERROR", now);
    render(now, status());
}

extern "C" void app_main() {
    ESP_ERROR_CHECK(nvs_flash_init());
    initArduino();
    gpio_buttons_init();
    adc_ldr_init();
    ledc_backlight_init();
    bool loaded = load_settings(ui);
    local::instance = &radio;
    if (!radio.begin()) esp_restart();
    wifi_espnow_init();
    dht.begin();
    lcd.begin(16, 2);
    uint8_t arrow[8] = {4, 14, 31, 4, 4, 4, 4, 4};
    lcd.createChar(0, arrow);
    sensor.setBrightness(150);

    // V2 splash. Service the radio throughout startup with heating off.
    radio.send(false);
    const uint32_t boot = time_ms();
    for (;;) {
        radio.process();
        const uint32_t elapsed = time_ms() - boot;
        if (elapsed >= 9500) break;
        if (elapsed >= 5300) {
            // Light one cell every 200 ms, then hold the full row for 1 s.
            Display d{" TermoPro v2.0 ", ""};
            const uint32_t dots = 1 + (elapsed - 5300) / 200;
            memset(d.bottom, '.', dots < 16 ? dots : 16);
            paint(d);
        } else if (elapsed >= 3500) {
            paint(Display{"For bugs go to", "---- GitHub ----"});
        } else if (elapsed >= 500) {
            paint(Display{"TermoPro v2.0", "by ANTzacalie"});
        }
        delay_s(10);
    }
    if (!loaded) notify("NVS READ ERROR", time_ms());
    for (;;) {
        service(time_ms());
        delay_s(10);
    }
}
