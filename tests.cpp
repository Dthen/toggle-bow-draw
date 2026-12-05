#include <cassert>
#include <cstdio>
#include "toggle.h"

int main() {
    using enum Edge;
    using enum Output;
    Toggle bow;
    assert(bow.input(true, Down) == Begin);
    assert(bow.input(true, Repeat) == Suppress);
    assert(bow.input(true, Up) == Suppress);
    assert(bow.input(true, Down) == Fire);
    assert(bow.input(true, Repeat) == Suppress);
    assert(bow.input(true, Up) == Suppress);
    assert(bow.input(true, Down) == Begin);
    assert(bow.input(true, Up) == Suppress);
    bow.interrupt();
    assert(bow.input(true, Down) == Begin);
    bow.interrupt();
    assert(bow.input(true, Repeat) == Suppress);
    assert(bow.input(true, Up) == Suppress);
    assert(bow.input(false, Down) == Pass);
    assert(bow.input(true, Repeat) == Pass);
    assert(bow.input(true, Up) == Pass);
    assert(bow.input(false, Down) == Pass);
    assert(bow.input(false, Up) == Pass);
    assert(bow.input(true, Down) == Begin);
    assert(bow.input(false, Up) == Suppress);
    assert(bow.input(false, Down) == Pass);
    assert(bow.input(false, Up) == Pass);
    std::puts("PASS: toggle, input repeats, cancellation and unaffected attacks");

    // The controller reaches the same state machine through Skyrim's mapped
    // Attack action, with fractional trigger values and per-frame held events.
    BowInput pad;
    constexpr unsigned gamepad = 2, mouse = 1, trigger = 10, click = 0;
    assert(pad.input(gamepad, trigger, true, .22f, 0.f) == Begin);
    assert(pad.input(gamepad, trigger, true, .64f, .2f) == Suppress);
    assert(pad.input(mouse, click, true, 1.f, 0.f) == Suppress);
    assert(pad.input(mouse, click, true, 0.f, .04f) == Suppress);
    assert(pad.input(gamepad, trigger, true, 0.f, .4f) == Suppress);
    assert(pad.input(gamepad, trigger, true, .8f, 0.f) == Fire);
    assert(pad.input(gamepad, trigger, true, 0.f, .1f) == Suppress);

    // Other mapped controller buttons use the same route (not a hard-coded RT).
    constexpr unsigned remapped = 0x0200;
    assert(pad.input(gamepad, remapped, true, 1.f, 0.f) == Begin);
    pad.interrupt();
    assert(pad.input(gamepad, remapped, false, 0.f, .3f) == Suppress);
    assert(pad.input(gamepad, remapped, false, 1.f, 0.f) == Pass);
    assert(pad.input(gamepad, remapped, false, 0.f, .1f) == Pass);

    // Unknown devices never mutate the latch. Mouse can still finish a draw
    // once the trigger is up, but an unrelated button-up isn't an Attack-up.
    assert(pad.input(gamepad, trigger, true, 1.f, 0.f) == Begin);
    assert(pad.input(gamepad, trigger, true, 0.f, .3f) == Suppress);
    assert(pad.input(7, 0, true, 1.f, 0.f) == Pass);
    assert(pad.input(mouse, click, true, 0.f, .1f) == Suppress);
    assert(pad.input(mouse, click, true, 1.f, 0.f) == Fire);
    assert(pad.input(mouse, click, true, 0.f, .3f) == Suppress);
    std::puts("PASS: controller taps, analog repeats, remapped Attack and mixed inputs");
}
