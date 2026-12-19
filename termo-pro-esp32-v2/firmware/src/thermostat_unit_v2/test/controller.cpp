#include "../src/buttons.h"
#include <assert.h>
#include <string.h>

static void check_lcd() {
    Controller c;
    Status m{true, true, true, true, false, false, 50, 100, -12.3f};
    c.clock = {23,59,7,true};
    assert(!strcmp(c.draw(m).top, "T:50.0CH:100% PB"));
    assert(c.draw(m, 29999).top[0] == 'T');
    assert(!strcmp(c.draw(m, 30000).top, "E:-12.3CH100% PB"));
    assert(c.draw(m, 59999).top[0] == 'E');
    assert(c.draw(m, 60000).top[0] == 'T');
    assert(!strcmp(c.draw(m, 30000).bottom, c.draw(m).bottom));
    m.link = false;
    assert(c.draw(m, 30000).top[0] == 'T');
    m.link = true;
    m.ext_ok = false;
    assert(c.draw(m, 30000).top[0] == 'T');
    m.ext_ok = true;
    m.humidity = 45;
    m.outside = 12.3f;
    assert(!strcmp(c.draw(m, 90000).top, "E:12.3C H:45% PB"));
    m.outside = -12.3f;
    assert(!strcmp(c.draw(m, 90000).top, "E:-12.3CH:45% PB"));
    for (int id = 0; id <= 5; ++id) {
        c.settings.active = id;
        for (int day = 1; day <= 7; ++day) {
            for (int hour = 0; hour < 24; ++hour) {
                c.clock = {hour, 59, day, true};
                for (int humidity = 0; humidity <= 100; ++humidity) {
                    m.humidity = humidity;
                    Display d = c.draw(m);
                    assert(strlen(d.top) == 16 && d.top[15] == labels[id]);
                    auto ext = c.draw(m, 30000);
                    assert(strlen(ext.top) == 16 && ext.top[15] == labels[id]);
                    assert(strlen(d.bottom) == 16 && d.bottom[15] == 'O');
                }
            }
        }
    }
    for (int page = 1; page <= 2; ++page) {
        c.page = page;
        for (int tenths = -500; tenths <= 500; ++tenths) {
            m.outside = tenths / 10.0f;
            Display d = c.draw(m);
            assert(strlen(d.top) <= 16 && strlen(d.bottom) <= 16);
        }
    }
    puts("PASS: 101808 home combinations and 2002 secondary page readings fit 16x2");
}

int main() {
    check_lcd();
    using enum Key;
    Controller c;
    Status m{true, true, true, false, false, false, 22.5f, 50, -12.3f};
    uint32_t now = 0;
    auto press = [&](Key k) {
        auto result = c.press(k, now += 100);
        auto d = c.draw(m);
        assert(strlen(d.top) <= 16 && strlen(d.bottom) <= 16 && d.arrow < 16);
        return result;
    };
    assert(!strcmp(c.draw(m).top, "T:22.5C H:50% PB"));
    assert(!strcmp(c.draw(m).bottom, "--:-- DAY[-] ? F"));
    c.clock = {23,59,7,true};
    assert(!strcmp(c.draw(m).bottom, "23:59 DAY[7] N F"));
    m.humidity = 100;
    press(Up);
    assert(!strcmp(c.draw(m).top,"EXT:-12.3C SU:OK"));
    press(Down);
    press(Classic);
    assert(!strcmp(c.draw(m).top, "SPG EPG ETM EXIT") && c.draw(m).arrow == 1);
    press(Up);
    assert(!strcmp(c.draw(m).top,"1  2  3  4  B  A"));
    for (int i=0; i<6; i++) {
        assert(c.draw(m).arrow == 3*i);
        press(Down);
    }
    assert(press(Up) == Action::Save && c.settings.active == 1);
    press(Down); press(Up); press(Up);
    assert(!strcmp(c.draw(m).top, "EDITING P[1] HRS"));
    assert(!strcmp(c.draw(m).bottom, "S:20.0 *E:23.0  "));
    press(Up); press(Down); press(Up);
    assert(c.draw(m).bottom[15] == '*');
    press(Down);
    for (int i=0; i<24; i++) {
        assert(c.hour == i);
        press(Up); press(Down);
    }
    assert(c.draft.hours == 0);
    press(Up);
    assert(c.idle(now + 9999) == Action::None);
    assert(c.idle(now += 10000) == Action::Save);
    auto& p = c.settings.programs[1];
    assert(p.hours == 1 && p.start == 20.5f && p.stop == 23.5f);
    press(Down); press(Up);
    assert(!strcmp(c.draw(m).top,"H:23 M:59 D:[7]"));
    for (int i=0; i<3; ++i) {
        assert(c.draw(m).arrow == i*5);
        press(Up); press(Down);
    }
    assert(press(Save) == Action::SetTime);
    assert(c.clock.day == 1 && c.clock.hour == 0 && c.clock.minute == 0);
    m.room = 20;
    assert(!c.demand(m));
    press(Save);
    assert(c.demand(m));
    m.room = 22;
    assert(!c.demand(m));
    m.requested = true;
    assert(c.demand(m));
    m.room = 23.5f;
    assert(!c.demand(m));
    m.room = 16;
    c.clock.valid = false;
    assert(!c.demand(m));
    c.clock.valid = true;
    for (int h = 0; h < 24; h++) {
        c.clock.hour = h;
        assert(c.demand(m) == (h == 0));
    }
    c.clock.hour = 0;
    m.room_ok = false;
    assert(!c.demand(m));
    press(Menu); press(Up); press(Menu); press(Menu);
    for (int i=0; i<80; ++i) press(Up);
    assert(c.draft.start == 34.5f && c.draft.stop == 35);
    press(Cancel);
    assert(p.start == 20.5f && c.screen == Screen::Home);
    press(Menu);
    for (int i=0; i<4; ++i) press(Up);
    press(Menu);
    for (int i=0; i<16; ++i) press(Up);
    assert(press(Save) == Action::None && c.screen == Screen::DayNight);
    press(Up); press(Save);
    assert(c.settings.daytime(23) && c.settings.daytime(0) && !c.settings.daytime(21));
    press(Up); press(Menu);
    assert(c.manual && !c.heat);
    press(Up); press(Menu);
    assert(c.demand(m));
    press(ManualOff);
    assert(!c.demand(m));
    press(Auto);
    assert(!c.manual);
    c.settings.active = 5;
    c.settings.cooling[0] = 120;
    assert(c.comfort.threshold(c.settings,c.clock) == 20.5f);
    c.clock.hour = 21;
    assert(c.comfort.threshold(c.settings,c.clock) == 20.0f);
    m.room_ok = true;
    for (int i=1; i<=2; i++) {
        m.room = 24;
        m.requested = m.relay = true;
        assert(!c.comfort.observe(c.settings,c.clock,m,now));
        m.room = 19;
        m.requested = m.relay = false;
        assert(c.comfort.observe(c.settings,c.clock,m,now += 60000 * 150 * i) == (i == 2));
    }
    assert(c.settings.cooling[1] == 225);
    Buttons b;
    Key key;
    now = UINT32_MAX - 1100;
    auto input = [&](int mask, int dt) { return b.poll(mask, now += dt, c, key); };
    assert(!input(0,0));
    assert(!input(1,1) && !input(0,15) && !input(0,50));
    assert(!input(1,1) && !input(1,40));
    assert(input(1,2000) && key == Classic);
    assert(!input(0,1) && !input(0,40));
    assert(!input(2,1) && !input(2,40));
    assert(input(2,5000) && key == ManualOff);
    assert(input(2,5000) && key == Auto);
    assert(!input(0,1) && !input(0,40));
    assert(!input(3,1) && !input(3,40) && !input(3,10000));
    assert(!input(0,1) && input(0,40) && key == ManualOn);
    assert(!input(3,1) && !input(3,40) && !input(3,8000));
    assert(!input(2,1) && !input(2,40) && !input(2,3000));
    assert(!input(0,1) && !input(0,40));
    assert(!input(3,1) && !input(3,40) && !input(3,15000) && b.restart(now));
    // Check bounds, LCD width and control invariants over mixed navigation.
    uint32_t random = 527;
    for (int i = 0; i < 50000; ++i) {
        random = random * 1664525u + 1013904223u;
        m.link = random & 1;
        m.room_ok = random & 2;
        m.humidity = random % 101;
        m.room = (random % 501) / 10.0f;
        m.outside = (int(random % 1001) - 500) / 10.0f;
        if ((random >> 24) < 20) c.idle(now += 10000);
        else press(static_cast<Key>((random >> 12) % (c.screen == Screen::Home ? 9 : 5)));
        if (!m.link || c.screen != Screen::Home || (!m.room_ok && !c.manual)) assert(!c.demand(m));
        assert(c.settings.active >= 0 && c.settings.active <= 5 && c.hour >= 0 && c.hour < 24);
        for (auto program : c.settings.programs) {
            assert(program.start >= 5 && program.stop <= 35 && program.start + .5f <= program.stop);
        }
    }
    puts("PASS: V1 screens, V2 features, 24 hours, hysteresis, Comfort, buttons, rollover");
}
