#pragma once
#include <stdint.h>

// Feed the successful native calls in order on one thread. A movie slot
// identifies a single clip. Its channel belongs to the whole queue chain.
struct ChannelTracker {
    void set(uint32_t media, uint32_t slot, int32_t option = -1) {
        if (slot >= count) return;
        replace(slot, media ? Chain{++generation, evidence(media), mode(option,fromSet)} : Chain{});
    }

    void queue(uint32_t parent, uint32_t media, uint32_t slot, int32_t option = -1) {
        if (slot >= count) return; // Failed queue, including the empty station.
        Chain chain{};
        if (parent < count && media && clips[parent].id) {
            chain = clips[parent];
            // Lookahead can identify a still-playing unknown root. Conversely,
            // conflicting anchors disqualify the chain until a fresh set.
            chain.flags |= evidence(media);
            chain.options |= mode(option,fromQueue);
            for (auto& clip : clips)
                if (clip.id == chain.id) clip = chain;
        }
        replace(slot, chain);
    }

    void update(uint64_t a, uint64_t b, uint32_t slot) {
        // A detach or an unrelated movie on this screen must release the
        // previous selection. Updates on another screen leave it alone.
        Screen* freeScreen = nullptr;
        for (auto& screen : screens) {
            if (screen.slot < count && screen.a == a && screen.b == b) {
                screen = {};
                freeScreen = &screen;
                break;
            }
            if (screen.slot >= count) freeScreen = &screen;
        }
        if (freeScreen && slot < count && clips[slot].id)
            *freeScreen = {a, b, slot};
    }

    int target() const {
        int selected = -1;
        for (const auto& screen : screens) {
            if (!isMega(screen.slot)) continue;
            const int slot = static_cast<int>(screen.slot);
            if (selected >= 0 && selected != slot) return -1;
            selected = slot;
        }
        return selected;
    }

    bool isMega(uint32_t slot) const {
        if (slot >= count) return false;
        const auto& c = clips[slot];
        // On this build SET arg 3 and QUEUE arg 2 are 1 for the suspected
        // Megamundo chain and 0 for both other stations. The meaning of the
        // field is undocumented. Check both events and veto contradictions.
        if (c.options) return c.options == (fromSet | fromQueue) && !(c.flags & other);
        return c.flags == mega; // legacy observations without either field
    }

private:
    static constexpr uint32_t count = 8; // observed native slots 0 through 7
    enum : unsigned { mega = 1, other = 2 };
    enum : unsigned { fromSet = 1, fromQueue = 2, veto = 4 };
    static unsigned mode(int32_t option, unsigned source) {
        if (option == -1) return 0;
        return option == 1 ? source : veto;
    }
    struct Chain { uint64_t id{}; unsigned flags{},options{}; };
    struct Screen { uint64_t a{}, b{}; uint32_t slot = count; };
    Chain clips[count]{};
    Screen screens[32]{};
    uint64_t generation{};

    void replace(uint32_t slot, Chain chain) {
        // Reallocating a slot does not put its next occupant on air.
        for (auto& screen : screens)
            if (screen.slot == slot) screen = {};
        clips[slot] = chain;
    }

    // Queue evidence from the labelled 20261230 captures and the 20261231
    // native audio run. Broadcast order varies. Short spots such as
    // 02142DF4, AEF38BCA, 7AB3F926, ADD06991 and 7FF26412 occur on both
    // networks. They can inherit a station, never choose or veto one.
    static unsigned evidence(uint32_t media) {
        switch (media) {
        case 0x24E4D33F: case 0x01086E11: case 0xFF8EF8CB: case 0x5248B51A:
        case 0x1C5AC19D: case 0x760F0DF4: case 0xD5B4344D: case 0x2943B8DC:
            return mega;
        case 0xB6219A6E: // Empty chain
        case 0x46E1791C: case 0xE7827E35: case 0x14D5FC57: case 0x4D7E691C:
        case 0x6C8D0687: case 0x931A030B: case 0x86490644:
        case 0xC6911E2D: // Weazel
        case 0xF24BE8DF: case 0x4C1D06AE: case 0xDBE945FC: case 0xB5C4C3EC:
        case 0x45DF4169: case 0xDEAA840C: case 0x7E8D96D0: case 0xFB2C5350:
        case 0xFA838722: case 0x9C71CC79: case 0x921C73D7: case 0xBE4AF64C:
            return other;
        default:
            return 0;
        }
    }
};
