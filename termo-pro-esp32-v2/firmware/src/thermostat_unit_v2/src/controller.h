#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>

// The IDs are also the original V2 NVS indices. B and A occupy the last
// two positions in the V1 menu, but are stored as 0 and 5 respectively.
constexpr int order[] = {1, 2, 3, 4, 0, 5};
constexpr char labels[] = "B1234A";
constexpr uint32_t all_hours = 0x00ffffff;
constexpr bool scheduled(int id) { return id >= 1 && id <= 4; }

struct Program {
    float start = 20, stop = 23;
    uint32_t hours = all_hours;
};

struct Clock {
    int hour = 0, minute = 0, day = 1;
    bool valid = false;
};

struct Settings {
    Program programs[6];
    int active = 0, day_start = 5, night_start = 21;
    int cooling[2] = {};

    bool daytime(int h) const {
        return day_start < night_start ? h >= day_start && h < night_start
                                       : h >= day_start || h < night_start;
    }

    bool allowed(const Clock& clock) const {
        if (!scheduled(active)) return true;
        return clock.valid && clock.hour >= 0 && clock.hour < 24 &&
               (programs[active].hours & (1UL << clock.hour));
    }
};

struct Status {
    bool room_ok = false, ext_ok = false, link = false;
    bool relay = false, override_on = false, requested = false;
    float room = 0, humidity = 0, outside = 0;
};

// Learn only uninterrupted cooling cycles from the upper to the lower
// threshold. Keep day and night separate, including across midnight.
struct Comfort {
    int period = -1;
    uint32_t since = 0;
    int first[2] = {};

    float threshold(const Settings& s, const Clock& clock) const {
        const Program& p = s.programs[5];
        if (!clock.valid) return p.start;
        const int minutes = s.cooling[s.daytime(clock.hour) ? 0 : 1];
        if (!minutes) return p.start;
        const float factor = fminf(1, fmaxf(0, (480 - minutes) / 360.0f));
        return fminf(p.stop - 0.5f, p.start + factor * 0.5f);
    }

    bool observe(Settings& s, const Clock& clock, const Status& m, uint32_t now) {
        const int current = s.daytime(clock.hour) ? 0 : 1;
        if (period != current) period = -1;
        if (!clock.valid || !m.room_ok || !m.link || m.override_on) {
            period = -1;
            return false;
        }
        if (m.requested && m.relay && m.room >= s.programs[5].stop) {
            period = current;
            since = now;
        } else if (period >= 0 && !m.requested && !m.relay && m.room <= threshold(s, clock)) {
            period = -1;
            const int minutes = (now - since) / 60000;
            if (minutes < 1 || minutes > 1440) return false;
            if (!first[current]) {
                first[current] = minutes;
            } else {
                s.cooling[current] = (first[current] + minutes) / 2;
                first[current] = 0;
                return true;
            }
        }
        return false;
    }
};

enum class Screen { Home, Menu, Select, Pick, Temp, Hours, Time, DayNight };
enum class Key { Up, Down, Menu, Save, Cancel, Classic, ManualOff, ManualOn, Auto };
enum class Action { None, Save, SetTime };

inline int wrap(int value, int count) { return (value + count) % count; }

struct Display {
    char top[32] = {}, bottom[32] = {};
    int arrow = -1;
};

struct Controller {
    Settings settings;
    Clock clock;
    Comfort comfort;
    Screen screen = Screen::Home;
    bool manual = false, heat = false, classic = false;
    int page = 0, menu = 0, slot = 0, field = 0, hour = 0;
    Program draft;
    Clock draft_time;
    int day = 5, night = 21;
    const char* notice = nullptr;
    uint32_t last_input = 0;
    bool edited = false;

    bool demand(const Status& m) const {
        if (screen != Screen::Home || !m.link) return false;
        if (manual) return heat;
        if (!m.room_ok || !settings.allowed(clock)) return false;
        const Program& p = settings.programs[settings.active];
        const float start = settings.active == 5 ? comfort.threshold(settings, clock) : p.start;
        return m.room < p.stop && (m.requested || m.room <= start);
    }

    void home() {
        screen = Screen::Home;
        page = 0;
        classic = false;
    }

    Action commit() {
        Action action = Action::Save;
        switch (screen) {
            case Screen::Select:
                settings.active = order[slot];
                notice = "PROGRAM SELECTED";
                break;
            case Screen::Temp:
            case Screen::Hours:
                settings.active = order[slot];
                if (settings.active == 5) {
                    settings.cooling[0] = settings.cooling[1] = 0;
                    comfort = {};
                }
                settings.programs[settings.active] = draft;
                notice = "PROGRAM SAVED";
                break;
            case Screen::Time:
                clock = draft_time;
                clock.valid = true;
                action = Action::SetTime;
                notice = "TIME SAVED";
                break;
            case Screen::DayNight:
                if (day == night) {
                    edited = false;
                    notice = "DAY = NIGHT!";
                    return Action::None;
                }
                settings.day_start = day;
                settings.night_start = night;
                notice = "DAY/NIGHT SAVED";
                break;
            default: return Action::None;
        }
        screen = Screen::Menu;
        return action;
    }

    Action idle(uint32_t now) {
        if (screen == Screen::Home || now - last_input < 10000) return Action::None;
        last_input = now;
        if (screen == Screen::Menu) {
            // Return to control if the menu is left unattended.
            home();
        } else if (edited) {
            return commit();
        } else {
            // Browsing alone must not confirm an unset clock or change programs.
            screen = Screen::Menu;
        }
        return Action::None;
    }

    Action press(Key key, uint32_t now) {
        last_input = now;
        notice = nullptr;
        if (key == Key::Cancel) {
            home();
            return Action::None;
        }
        const bool move = key == Key::Up || key == Key::Down;
        const int delta = key == Key::Up ? 1 : -1;
        const bool select = key == Key::Menu || (classic && key == Key::Up);
        const bool next = key == Key::Menu || (classic && key == Key::Down);
        const int step = classic ? 1 : delta;
        switch (screen) {
            case Screen::Home:
                if (move) page = wrap(page + delta, 3);
                if (key == Key::Menu || key == Key::Classic) {
                    classic = key == Key::Classic;
                    menu = 0;
                    screen = Screen::Menu;
                }
                if (key == Key::ManualOff || key == Key::Auto || key == Key::ManualOn) {
                    if (key == Key::ManualOn && !manual) {
                        notice = "ENABLE MAN FIRST";
                        break;
                    }
                    manual = key != Key::Auto;
                    heat = key == Key::ManualOn;
                    notice = !manual ? "AUTO" : heat ? "MANUAL ON" : "MANUAL OFF";
                }
                break;

            case Screen::Menu:
                if (key == Key::Save) home();
                else if (select) {
                    field = 0;
                    edited = false;
                    switch (menu) {
                        case 0:
                        case 1:
                            slot = 0;
                            if (!classic && (menu == 0 || settings.active != 0)) {
                                while (order[slot] != settings.active) ++slot;
                            }
                            screen = menu == 0 ? Screen::Select : Screen::Pick;
                            break;
                        case 2:
                            draft_time = clock;
                            screen = Screen::Time;
                            break;
                        case 3: home(); break;
                        case 4:
                            day = settings.day_start;
                            night = settings.night_start;
                            screen = Screen::DayNight;
                            break;
                        case 5:
                            manual = !manual;
                            heat = false;
                            notice = manual ? "MANUAL MODE ON" : "MANUAL MODE OFF";
                            break;
                        case 6:
                            if (!manual) notice = "ENABLE MAN FIRST";
                            else {
                                heat = !heat;
                                notice = heat ? "MANUAL HEAT ON" : "MANUAL HEAT OFF";
                                home();
                            }
                            break;
                        case 7: menu = 0; break;
                    }
                } else if (move) menu = wrap(menu + step, 8);
                break;

            case Screen::Select:
            case Screen::Pick:
                if (key == Key::Save) screen = Screen::Menu;
                else if (select) {
                    if (screen == Screen::Select) return commit();
                    if (order[slot] == 0) {
                        notice = "B FIXED 20 / 23";
                        break;
                    }
                    draft = settings.programs[order[slot]];
                    hour = 0;
                    screen = Screen::Temp;
                } else if (move) slot = wrap(slot + step, 6);
                break;

            case Screen::Temp:
                if (key == Key::Save) return commit();
                if (next) {
                    if (field == 1 && scheduled(order[slot])) screen = Screen::Hours;
                    else field ^= 1;
                } else if (move) {
                    edited = true;
                    if (field == 0) draft.start = fminf(34.5f, fmaxf(5, draft.start + delta * 0.5f));
                    else draft.stop = fminf(35, draft.stop + delta * 0.5f);
                    draft.stop = fmaxf(draft.start + 0.5f, draft.stop);
                }
                break;

            case Screen::Hours:
                if (key == Key::Save) {
                    field = 0;
                    screen = Screen::Temp;
                } else if (select) {
                    draft.hours ^= 1UL << hour;
                    edited = true;
                } else if (move) hour = wrap(hour + step, 24);
                break;

            case Screen::Time:
                if (key == Key::Save) return commit();
                if (next) field = wrap(field + 1, 3);
                else if (move) {
                    edited = true;
                    if (field == 0) draft_time.hour = wrap(draft_time.hour + delta, 24);
                    if (field == 1) draft_time.minute = wrap(draft_time.minute + delta, 60);
                    if (field == 2) draft_time.day = 1 + wrap(draft_time.day - 1 + delta, 7);
                }
                break;

            case Screen::DayNight:
                if (key == Key::Save) return commit();
                if (next) field ^= 1;
                else if (move) {
                    edited = true;
                    int& value = field ? night : day;
                    value = wrap(value + delta, 24);
                }
                break;
        }
        return Action::None;
    }

    Display draw(const Status& m, uint64_t elapsed_ms = 0) const;
};

inline Display Controller::draw(const Status& m, uint64_t elapsed_ms) const {
    Display d;
    const char program = labels[settings.active];
    const char state = !m.link ? '?' : m.relay ? 'O' : 'F';
    switch (screen) {
        case Screen::Home:
            if (page == 0) {
                // Only rotate the displayed temperature. Humidity stays indoors.
                const bool outside = m.link && m.ext_ok && (elapsed_ms / 30000) % 2;
                char temp[12] = "--.-", hum[12] = "--";
                if (outside || m.room_ok)
                    snprintf(temp, sizeof temp, "%04.1f", outside ? m.outside : m.room);
                if (m.room_ok)
                    snprintf(hum, sizeof hum, "%02d", static_cast<int>(m.humidity));
                const char mode = m.link && m.override_on ? 'L' : manual ? 'M' : 'P';
                // A minus sign and 100% humidity can each need one extra cell.
                const bool wide = temp[4] != 0, full = hum[2] != 0;
                const char* separator = wide && full ? "H" : wide || full ? "H:" : " H:";
                snprintf(d.top, sizeof d.top, "%c:%.5sC%s%.3s%% %c%c",
                         outside ? 'E' : 'T', temp, separator, hum, mode, program);
                if (clock.valid)
                    snprintf(d.bottom, sizeof d.bottom, "%02d:%02d DAY[%d] %c %c",
                             clock.hour, clock.minute, clock.day,
                             settings.daytime(clock.hour) ? 'D' : 'N', state);
                else
                    snprintf(d.bottom, sizeof d.bottom, "--:-- DAY[-] ? %c", state);
            } else if (page == 1) {
                char ext[12] = "--.-";
                if (m.ext_ok) snprintf(ext, sizeof ext, "%4.1f", m.outside);
                snprintf(d.top, sizeof d.top, "EXT:%5.5sC SU:%s", ext, m.link ? "OK" : "--");
                snprintf(d.bottom, sizeof d.bottom, "RELAY:%s LOC:%c",
                         !m.link ? "---" : m.relay ? "ON " : "OFF",
                         !m.link ? '?' : m.override_on ? '1' : '0');
            } else {
                snprintf(d.top, sizeof d.top, "P%c H:%s MAN:%d", program,
                         settings.allowed(clock) ? "ON " : "OFF", manual);
                snprintf(d.bottom, sizeof d.bottom, "CMD:%s LINK:%s",
                         m.requested ? "ON " : "OFF", m.link ? "OK" : "--");
            }
            break;
        case Screen::Menu:
            snprintf(d.top, sizeof d.top, "%s", menu < 4 ? "SPG EPG ETM EXIT" : "D/N MAN HEAT RET");
            d.arrow = menu % 4 * 4 + 1;
            break;
        case Screen::Select:
        case Screen::Pick:
            snprintf(d.top, sizeof d.top, "1  2  3  4  B  A");
            d.arrow = slot * 3;
            break;
        case Screen::Temp:
            snprintf(d.top, sizeof d.top, "EDITING P[%c]%s", labels[order[slot]],
                     scheduled(order[slot]) ? " HRS" : "");
            snprintf(d.bottom, sizeof d.bottom, "S:%04.1f %cE:%04.1f %c",
                     draft.start, field == 0 ? '*' : ' ', draft.stop, field == 1 ? '*' : ' ');
            break;
        case Screen::Hours:
            snprintf(d.top, sizeof d.top, "P%c %02d:00 %s", labels[order[slot]], hour,
                     draft.hours & (1UL << hour) ? "ON" : "OFF");
            snprintf(d.bottom, sizeof d.bottom, "MENU=FLIP S=BACK");
            break;
        case Screen::Time:
            snprintf(d.top, sizeof d.top, "H:%02d M:%02d D:[%d]",
                     draft_time.hour, draft_time.minute, draft_time.day);
            d.arrow = field * 5;
            break;
        case Screen::DayNight:
            snprintf(d.top, sizeof d.top, "DAY:%02d NIGHT:%02d", day, night);
            d.arrow = field ? 7 : 0;
            break;
    }
    return d;
}
