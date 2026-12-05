#include "toggle.h"

// Deliberately small standalone probe. ABI and RVAs are pinned to the inspected
// Steam 1.7.104.0 executable; no game headers or third-party mod code is embedded.
using U32 = unsigned int;
using U64 = unsigned long long;
using Ptr = __UINTPTR_TYPE__;
using Byte = unsigned char;

extern "C" {
// MSVC ABI marker emitted by clang for float operations; no CRT startup needed.
int _fltused = 0;
__declspec(dllimport) void* GetModuleHandleW(const wchar_t*);
__declspec(dllimport) int VirtualProtect(void*, __SIZE_TYPE__, U32, U32*);
__declspec(dllimport) U64 GetTickCount64();
__declspec(dllimport) void OutputDebugStringA(const char*);
}

namespace {
constexpr U32 runtime = 0x01070680;
constexpr U32 skse231 = (2u << 24) | (3u << 16) | (1u << 4);
struct Version { U32 abi, version; char name[256], author[256], email[252]; U32 flagsEx, flags, builds[16], minSKSE; };
struct SKSE { U32 version, build, editor, isEditor; void* (*query)(U32); U32 (*handle)(); };
struct Message { const char* sender; U32 type, size; void* data; };
struct Messaging { U32 version; bool (*listen)(U32, const char*, void (*)(Message*)); };
static_assert(sizeof(Version) == 848);

struct Button {
    Ptr vtable;
    U32 device, type;
    void* next;
    const char* event;
    U32 key, reserved;
    float value, seconds;
};
static_assert(sizeof(Button) == 0x30 && __builtin_offsetof(Button, value) == 0x28);
using Process = void (*)(void*, Button*, void*);
using Reset = void (*)(void*, bool);
using Pulse = U32 (*)(void*, void*, void*);
using Cancel = void (*)(void*, U32, U32);

// Source: local Address Library 13 and matching EXE vtables/disassembly.
constexpr Ptr attackSlot = 0x1935258 + 6 * sizeof(Ptr);
constexpr Ptr readySlot = 0x1935348 + 6 * sizeof(Ptr);
constexpr Ptr pulseSlot = 0x1935070 + sizeof(Ptr);
constexpr Ptr resetSlot = 0x1935258 + 8 * sizeof(Ptr);
constexpr Ptr attackRVA = 0x7b28d0, readyRVA = 0x7b38d0, pulseRVA = 0x7ad900;
constexpr Ptr resetRVA = 0x7b4e20, cancelRVA = 0x7ae440;
constexpr Ptr playerGlobal = 0x3230778, uiGlobal = 0x219e5c0;
constexpr Ptr userEventsGlobal = 0x32048d0, actionContextGlobal = 0x31a5698;
constexpr Ptr buttonVtable = 0x1935110;
Ptr base;
Process vanillaAttack, vanillaReady;
Pulse vanillaPulse;
Reset vanillaReset;
Cancel vanillaCancel;
BowInput toggle;
Button held;
void* owner;
void* heldWeapon;
void* cancellingBow;
struct Redraw { Button press; void* handler; void* actor; void* weapon; bool released; } redraw;
U64 started;
bool sawDraw, sawPause;

void trace(const char* msg) { OutputDebugStringA(msg); }

template <class T> T read(const void* p, Ptr offset) {
    return *reinterpret_cast<const T*>(reinterpret_cast<Ptr>(p) + offset);
}
void* gameGlobal(Ptr rva) { return read<void*>(reinterpret_cast<void*>(base), rva); }
void* player() { return gameGlobal(playerGlobal); }
bool bowState(void* actor) {
    if (!actor) return false;
    const auto state = read<U32>(actor, 0xc8) >> 28;
    return state >= 8 && state <= 10;
}
void* drawnBow(void* actor) {
    if (!actor || (read<U32>(actor, 0xcc) & 0xe0u) < 0x60u) return nullptr;
    const auto process = read<void*>(actor, 0xf8);
    if (!process) return nullptr;
    // Native AttackBlockHandler reads these two equipped objects. The vanilla
    // right-attack bow path uses the right equipped weapon.
    const auto weapon = read<void*>(process, 0xf8);
    return weapon && read<Byte>(weapon, 0x1a) == 0x29 && read<Byte>(weapon, 0x19d) == 7
        ? weapon : nullptr;
}
bool paused() {
    const auto ui = gameGlobal(uiGlobal);
    return !ui || read<U32>(ui, 0x160) != 0;
}
float elapsed() {
    const auto ms = GetTickCount64() - started;
    return ms ? static_cast<float>(ms) * 0.001f : 0.001f;
}
void forget(bool reset) {
    if (reset && owner) vanillaReset(owner, false);
    toggle.interrupt();
    owner = nullptr;
    heldWeapon = nullptr;
    sawDraw = sawPause = false;
}
bool cancelPending(void* actor) {
    if (cancellingBow && (!bowState(actor) || drawnBow(actor) != cancellingBow))
        cancellingBow = nullptr;
    return cancellingBow != nullptr;
}
void cancelDraw() {
    auto actor = player();
    const auto ctx = gameGlobal(actionContextGlobal);
    if (ctx && heldWeapon && drawnBow(actor) == heldWeapon && bowState(actor)) {
        cancellingBow = heldWeapon;
        vanillaCancel(ctx, 0x34, 2); // Native Ready Weapon's bow cancel, not Attack-up.
    }
    forget(true);
}
void beginDraw(void* self, void* weapon, Button* event, void* data) {
    owner = self;
    heldWeapon = weapon;
    started = GetTickCount64();
    held = *event;
    held.next = nullptr;
    vanillaAttack(self, event, data);
    trace("ToggleBowDraw: begin\n");
}

bool validRedraw(void* actor) {
    if (redraw.handler && (redraw.actor != actor || paused() || drawnBow(actor) != redraw.weapon))
        redraw.handler = nullptr;
    return redraw.handler != nullptr;
}

void onAttack(void* self, Button* event, void* data) {
    const auto bindings = gameGlobal(userEventsGlobal);
    if (!event || !bindings || event->type != 0 || event->vtable != base + buttonVtable) {
        vanillaAttack(self, event, data);
        return;
    }
    if (event->event == read<const char*>(bindings, 0x58)) {
        // Skyrim's ForceRelease visits the vanilla right-attack release path.
        // While owning a draw, that is a cancellation, never a second tap.
        if (toggle.latched && self == owner) {
            if (paused()) sawPause = true;
            else cancelDraw();
        } else {
            const auto actor = player();
            if (!cancelPending(actor) && !validRedraw(actor)) vanillaAttack(self, event, data);
        }
        return;
    }
    if (event->event != read<const char*>(bindings, 0x48) || event->device > 2) {
        vanillaAttack(self, event, data);
        return;
    }
    const auto actor = player();
    const bool buffered = validRedraw(actor);
    if (cancelPending(actor) || buffered) {
        if (!buffered && !paused() && event->value > 0 && event->seconds == 0) {
            redraw = {*event, self, actor, cancellingBow, false};
            redraw.press.next = nullptr;
            trace("ToggleBowDraw: buffered Attack during cancel\n");
        } else if (buffered && self == redraw.handler && event->value == 0 &&
                   event->device == redraw.press.device && event->key == redraw.press.key) {
            redraw.released = true;
        }
        return;
    }
    const auto weapon = drawnBow(actor);
    if (toggle.latched && (self != owner || weapon != heldWeapon || paused())) forget(self == owner);
    if (toggle.latched && sawDraw && !bowState(actor)) forget(true);
    switch (toggle.input(event->device, event->key, weapon && !paused(), event->value, event->seconds)) {
    case Output::Pass:
        vanillaAttack(self, event, data);
        break;
    case Output::Begin:
        beginDraw(self, weapon, event, data);
        break;
    case Output::Fire: {
        // A failed or interrupted native draw must not turn into an unsolicited shot.
        if (bowState(actor)) {
            Button release = *event;
            release.next = nullptr;
            release.value = 0.0f;
            release.seconds = elapsed();
            vanillaAttack(self, &release, data);
            trace("ToggleBowDraw: release\n");
            forget(false);
        } else {
            forget(true);
            trace("ToggleBowDraw: second tap ignored; no native bow draw\n");
        }
        break;
    }
    case Output::Suppress:
        break;
    }
}
void onReady(void* self, Button* event, void* data) {
    if (event && event->value > 0 && event->seconds == 0) {
        redraw.handler = nullptr;
        if (toggle.latched) {
            forget(true);
            trace("ToggleBowDraw: vanilla ready/cancel\n");
        }
    }
    vanillaReady(self, event, data);
}
U32 onPulse(void* self, void* events, void* source) {
    cancelPending(player());
    validRedraw(player());
    if (toggle.latched) {
        if (paused()) sawPause = true;
        else if (sawPause) {
            cancelDraw();
            trace("ToggleBowDraw: cancel after paused menu\n");
        } else if (drawnBow(player()) != heldWeapon || (sawDraw && !bowState(player()))) {
            forget(true);
        }
    }
    auto result = vanillaPulse(self, events, source);
    // At 0x7adc2a, the native input sink passes its +0x24 member as argument three.
    auto inputData = reinterpret_cast<void*>(reinterpret_cast<Ptr>(self) + 0x24);
    // Wait until native dispatch has delivered any old ForceRelease this pulse.
    if (const auto actor = player(); validRedraw(actor) && !cancelPending(actor)) {
        const auto handler = redraw.handler;
        redraw.handler = nullptr;
        // PlayerControls' current AttackBlockHandler must still own this binding.
        if (!toggle.latched && self && read<void*>(self, 0x1b8) == handler) {
            auto press = redraw.press;
            if (toggle.input(press.device, press.key, true, press.value, press.seconds) == Output::Begin) {
                if (redraw.released) toggle.input(press.device, press.key, true, 0, 0);
                trace("ToggleBowDraw: replaying buffered Attack\n");
                beginDraw(handler, redraw.weapon, &press, inputData);
            }
        }
    }
    if (toggle.latched && owner && read<Byte>(owner, 8) && !paused() && !sawPause && bowState(player())) {
        sawDraw = true;
        held.seconds = elapsed();
        vanillaAttack(owner, &held, inputData);
    }
    return result;
}

bool signature(Ptr rva, const char* bytes, U32 size) {
    for (U32 i = 0; i < size; ++i)
        if (read<Byte>(reinterpret_cast<void*>(base), rva + i) != static_cast<Byte>(bytes[i])) return false;
    return true;
}
bool install() {
    const auto header = read<U32>(reinterpret_cast<void*>(base), 0x3c);
    const auto image = reinterpret_cast<void*>(base);
    if (read<U32>(image, header) != 0x00004550 || read<U32>(image, header + 8) != 0x6a8c7046 ||
        read<U32>(image, header + 24 + 56) != 0x3929000 ||
        !signature(attackRVA, "\x48\x8b\xc4\x55\x48\x8b\xec\x48\x83\xec\x70", 11) ||
        !signature(cancelRVA, "\x48\x8b\xc4\x44\x89\x40\x18\x89\x50\x10", 10)) return false;
    auto attack = reinterpret_cast<Ptr*>(base + attackSlot);
    auto ready = reinterpret_cast<Ptr*>(base + readySlot);
    auto pulse = reinterpret_cast<Ptr*>(base + pulseSlot);
    if (*attack != base + attackRVA || *ready != base + readyRVA || *pulse != base + pulseRVA ||
        read<Ptr>(image, resetSlot) != base + resetRVA) return false;
    U32 old, unused;
    constexpr Ptr span = readySlot - pulseSlot + sizeof(Ptr);
    if (!VirtualProtect(pulse, span, 0x04, &old)) return false;
    vanillaAttack = reinterpret_cast<Process>(*attack);
    vanillaReady = reinterpret_cast<Process>(*ready);
    vanillaPulse = reinterpret_cast<Pulse>(*pulse);
    vanillaReset = reinterpret_cast<Reset>(base + resetRVA);
    vanillaCancel = reinterpret_cast<Cancel>(base + cancelRVA);
    *attack = reinterpret_cast<Ptr>(&onAttack);
    *ready = reinterpret_cast<Ptr>(&onReady);
    *pulse = reinterpret_cast<Ptr>(&onPulse);
    if (!VirtualProtect(pulse, span, old, &unused)) {
        *attack = base + attackRVA;
        *ready = base + readyRVA;
        *pulse = base + pulseRVA;
        return false;
    }
    return true;
}
void message(Message* msg) {
    if (msg->type == 8) trace(install() ? "ToggleBowDraw: hooks installed\n" : "ToggleBowDraw: unsupported image or hook conflict\n");
    if (msg->type == 2 || msg->type == 7) { forget(false); toggle = {}; cancellingBow = redraw.handler = nullptr; }
}
}

extern "C" {
__declspec(dllexport) extern const Version SKSEPlugin_Version = {
    1, 4, "ToggleBowDraw", "", "", 0, 0, {runtime}, skse231
};
}
extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE* skse) {
    if (!skse || skse->isEditor || skse->build != runtime || skse->version < skse231) return false;
    base = reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
    const auto messaging = static_cast<Messaging*>(skse->query(5));
    return base && messaging && messaging->version >= 2 && messaging->listen(skse->handle(), "SKSE", message);
}
