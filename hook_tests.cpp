// Linux harness: exercise the actual plugin callback against controlled engine
// data. Counters witness the boundary; this does not simulate the game engine.
#include <cassert>
#include <cstdio>
#include <vector>
#include "plugin.cpp"

extern "C" void* GetModuleHandleW(const wchar_t*) { return nullptr; }
extern "C" int VirtualProtect(void*, __SIZE_TYPE__, U32, U32*) { return 0; }
extern "C" U64 GetTickCount64() { return 1000; }
extern "C" void OutputDebugStringA(const char*) {}

int main() {
    std::vector<Ptr> image((playerGlobal + sizeof(Ptr)) / sizeof(Ptr));
    base = reinterpret_cast<Ptr>(image.data());
    alignas(8) Byte bindings[0x70]{}, ui[0x168]{}, actor[0x100]{}, process[0x100]{}, weapon[0x1a8]{};
    *reinterpret_cast<void**>(base + uiGlobal) = ui;
    *reinterpret_cast<void**>(base + playerGlobal) = actor;
    *reinterpret_cast<void**>(base + actionContextGlobal) = image.data();
    *reinterpret_cast<U32*>(actor + 0xc8) = 10u << 28;
    *reinterpret_cast<U32*>(actor + 0xcc) = 0x60;
    *reinterpret_cast<void**>(actor + 0xf8) = process;
    *reinterpret_cast<void**>(process + 0xf8) = weapon;
    weapon[0x1a] = 0x29;
    weapon[0x19d] = 7;
    *reinterpret_cast<void**>(base + userEventsGlobal) = bindings;
    constexpr char force[] = "ForceRelease";
    constexpr char attack[] = "Right Attack/Block";
    *reinterpret_cast<const char**>(bindings + 0x48) = attack;
    *reinterpret_cast<const char**>(bindings + 0x58) = force;
    Button event{base + buttonVtable, 7, 0, nullptr, force, ~0u, 0, 0, 0};
    alignas(8) Byte handler[0xc0]{}, controls[0x200]{};
    *reinterpret_cast<void**>(controls + 0x1b8) = &handler;
    static unsigned forwarded = 0, resetCount = 0, cancelled = 0;
    static unsigned downs = 0, ups = 0, repeats = 0;
    static Button* pulseRelease = nullptr;
    vanillaAttack = [](void*, Button* button, void*) {
        ++forwarded;
        if (button->device > 2) return;
        if (button->value == 0) ++ups;
        else if (button->seconds == 0) ++downs;
        else ++repeats;
    };
    vanillaReset = [](void*, bool active) { assert(!active); ++resetCount; };
    vanillaReady = [](void*, Button*, void*) {};
    vanillaCancel = [](void*, U32 action, U32 slot) { assert(action == 0x34 && slot == 2); ++cancelled; };
    vanillaPulse = [](void* controls, void*, void*) -> U32 {
        if (pulseRelease) onAttack(read<void*>(controls, 0x1b8), pulseRelease, nullptr);
        return 0;
    };

    onAttack(&handler, &event, nullptr);
    assert(forwarded == 1); // Pass through force releases outside our draw.
    owner = &handler;
    heldWeapon = weapon;
    toggle.latched = true;
    onAttack(&handler, &event, nullptr);
    assert(forwarded == 1 && "a native ForceRelease must not reach vanilla Attack during a mod-owned draw");
    assert(!toggle.latched && resetCount == 1 && cancelled == 1);
    onAttack(&handler, &event, nullptr);
    assert(forwarded == 1 && cancelled == 1); // Engine still in bow animation.
    *reinterpret_cast<U32*>(actor + 0xc8) = 0;
    onAttack(&handler, &event, nullptr);
    assert(forwarded == 2 && !cancellingBow);

    *reinterpret_cast<U32*>(actor + 0xc8) = 10u << 28;
    *reinterpret_cast<U32*>(ui + 0x160) = 1;
    owner = &handler;
    heldWeapon = weapon;
    toggle.latched = true;
    onAttack(&handler, &event, nullptr);
    assert(toggle.latched && sawPause && cancelled == 1 && forwarded == 2);
    *reinterpret_cast<U32*>(ui + 0x160) = 0;
    pulseRelease = &event;
    onPulse(controls, nullptr, nullptr);
    pulseRelease = nullptr;
    assert(!toggle.latched && resetCount == 2 && cancelled == 2 && forwarded == 2);
    std::puts("PASS: forced release cancels owned draw, defers through pause and preserves ordinary release");

    // Complete a controller tap while the old draw is still lowering.
    Button press{base + buttonVtable, 2, 0, nullptr, attack, 0x1234, 0, 0.6f, 0};
    Button repeat = press, up = press;
    repeat.seconds = up.seconds = 0.1f;
    up.value = 0;
    onAttack(&handler, &press, nullptr);
    onAttack(&handler, &repeat, nullptr);
    onAttack(&handler, &up, nullptr);
    onPulse(controls, nullptr, nullptr);
    assert(forwarded == 2 && cancelled == 2 && !toggle.latched);
    *reinterpret_cast<U32*>(actor + 0xc8) = 0;
    pulseRelease = &event; // Old duplicate on the boundary where cancellation settles.
    onPulse(controls, nullptr, nullptr);
    pulseRelease = nullptr;
    onPulse(controls, nullptr, nullptr);
    assert(downs == 1 && ups == 0 && repeats == 0 && toggle.latched &&
           "the finished cancel should replay the completed tap exactly once as a draw");
    assert(forwarded == 3 && cancelled == 2); // Old duplicate did not escape or cancel the new draw.
    *reinterpret_cast<U32*>(actor + 0xc8) = 10u << 28;
    Button next = press;
    next.device = 1; // The buffered controller tap ended; a different mapped Attack can now fire.
    onAttack(&handler, &next, nullptr);
    assert(forwarded == 4 && downs == 1 && ups == 1 && !toggle.latched);
    std::puts("PASS: a tap during cancellation starts one new draw, and only the next tap fires");

    const auto setBowAim = [&](bool aiming) { *reinterpret_cast<U32*>(actor + 0xc8) = aiming ? 10u << 28 : 0; };
    const auto bufferPress = [&] {
        setBowAim(true);
        owner = &handler;
        heldWeapon = weapon;
        toggle = {};
        toggle.latched = true;
        onAttack(&handler, &event, nullptr);
        onAttack(&handler, &press, nullptr);
    };
    bufferPress();
    setBowAim(false);
    onPulse(controls, nullptr, nullptr);
    setBowAim(true);
    onAttack(&handler, &repeat, nullptr);
    onAttack(&handler, &up, nullptr);
    assert(toggle.latched && downs == 2 && ups == 1 && repeats == 0);

    const auto verifyNoReplay = [&] {
        setBowAim(false);
        onPulse(controls, nullptr, nullptr);
        assert(!toggle.latched && downs == 2 && ups == 1 && repeats == 0);
    };
    bufferPress();
    *reinterpret_cast<U32*>(ui + 0x160) = 1;
    onPulse(controls, nullptr, nullptr);
    *reinterpret_cast<U32*>(ui + 0x160) = 0;
    verifyNoReplay();
    bufferPress();
    onReady(&handler, &press, nullptr);
    verifyNoReplay();
    bufferPress();
    *reinterpret_cast<void**>(process + 0xf8) = nullptr;
    verifyNoReplay();
    *reinterpret_cast<void**>(process + 0xf8) = weapon;
    bufferPress();
    Message preLoad{nullptr, 2, 0, nullptr};
    message(&preLoad);
    verifyNoReplay();
    bufferPress();
    *reinterpret_cast<void**>(controls + 0x1b8) = nullptr;
    verifyNoReplay();
    std::puts("PASS: held-input release is suppressed; stale buffered taps are discarded");
}
