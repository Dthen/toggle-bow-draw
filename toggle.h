#pragma once

enum class Edge { Down, Repeat, Up };
enum class Output { Pass, Begin, Fire, Suppress };

struct Toggle {
    bool latched = false;
    bool ownsPress = false;

    Output input(bool eligible, Edge edge) {
        if (edge != Edge::Down) {
            const auto result = ownsPress ? Output::Suppress : Output::Pass;
            if (edge == Edge::Up) ownsPress = false;
            return result;
        }
        ownsPress = eligible;
        if (!eligible) {
            interrupt();
            return Output::Pass;
        }
        latched = !latched;
        return latched ? Output::Begin : Output::Fire;
    }

    // Keep swallowing the release of a press we already consumed.
    void interrupt() { latched = false; }
};

// A mapped Attack event, not a physical button hard-coded by the mod.
struct BowInput : Toggle {
    unsigned pressDevice = 0, pressKey = 0;

    Output input(unsigned device, unsigned key, bool eligible, float value, float seconds) {
        // Skyrim's flat keyboard, mouse and gamepad devices only.
        if (device > 2) return Output::Pass;
        const auto edge = value == 0 ? Edge::Up : seconds == 0 ? Edge::Down : Edge::Repeat;
        const bool owned = ownsPress && pressDevice == device && pressKey == key;
        // Do not turn an overlapping press or an orphaned release into a shot.
        if (!owned && latched && (ownsPress || edge != Edge::Down)) return Output::Suppress;
        if (!owned && edge != Edge::Down) return Output::Pass;
        const auto result = Toggle::input(eligible, edge);
        if (edge == Edge::Down && ownsPress) {
            pressDevice = device;
            pressKey = key;
        }
        return result;
    }
};
