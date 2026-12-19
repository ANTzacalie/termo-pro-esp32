#include "../src/relay.h"
#include <assert.h>
#include <stdio.h>

int main() {
    uint32_t t = UINT32_MAX - 10000;
    Relay r(t);
    assert(!r.output());
    assert(!r.button(true, t));
    assert(!r.button(true, t += 500));
    assert(!r.button(false, t += 10));
    assert(!r.button(false, t += 40));
    assert(!r.button(true, t += 10));
    assert(!r.button(false, t += 10));
    assert(!r.output());
    r.request(true, t);
    assert(r.output() && !r.expire(t + LINK_TIMEOUT_MS - 1));
    assert(r.expire(t += LINK_TIMEOUT_MS) && !r.output());
    assert(!r.expire(t));
    auto press = [&]() {
        assert(!r.button(true, t += 1));
        assert(r.button(true, t += 41));
        assert(!r.button(true, t += 1000));
        assert(!r.button(false, t += 1));
        assert(!r.button(false, t += 41));
    };
    press();
    r.request(false, t);
    assert(r.manual && r.output());
    r.request(true, t);
    assert(r.expire(t += LINK_TIMEOUT_MS) && r.output());
    press();
    assert(!r.manual && !r.output());
    r.request(true, t);
    press();
    press();
    assert(!r.manual && r.output());
    r.request(false, t);
    assert(!r.output());
    puts("PASS: relay priority, debounce, held switch, timeout and timer rollover");
}
