// Controller button logic shared by pad.cpp and its tests (no Windows dependencies):
// two actions per button, combos (hold one button + press another), and modifier buttons
// that do their own action when tapped alone.
#pragma once
#include <stdint.h>

template <int N, int NC>
struct ComboEngine {
    struct Combo { uint8_t mod, btn; uint16_t code; };
    static const uint8_t UNUSED = 0xFF;
    int held[N] = {};            // combo slot + 1 a button is firing, 0 = none
    bool deferred[N] = {};       // modifier pressed, waiting to see whether it's a tap
    bool used[N] = {};           // a combo was made with this modifier while held
    bool active[N] = {};         // the button's own actions are currently pressed

    // fire(code, down, tap) for codes != 0. tap = a modifier pressed alone: the caller should
    // keep it pressed for a moment (polled hotkeys miss an instant press+release) - only
    // fire(code, true, true) is sent for a tap.
    template <class Fire>
    void edge(int i, bool down, const bool* in, const uint16_t* a1, const uint16_t* a2, const Combo* combos, Fire fire) {
        auto both = [&](bool d) { if (a1[i]) fire(a1[i], d, false); if (a2[i]) fire(a2[i], d, false); };
        auto tap = [&]() { if (a1[i]) fire(a1[i], true, true); if (a2[i]) fire(a2[i], true, true); };
        auto isMod = [&](int b) { for (int k = 0; k < NC; k++) if (combos[k].mod == b && combos[k].code) return true; return false; };
        if (down) {
            for (int k = 0; k < NC; k++) {
                const Combo& c = combos[k];
                if (c.mod != UNUSED && c.btn == i && c.code && in[c.mod]) { held[i] = k + 1; used[c.mod] = true; fire(c.code, true, false); return; }
            }
            if (isMod(i)) { deferred[i] = true; used[i] = false; return; }
            active[i] = true; both(true);
        } else {
            if (held[i]) { fire(combos[held[i] - 1].code, false, false); held[i] = 0; return; }
            if (deferred[i]) { deferred[i] = false; if (!used[i]) tap(); return; }
            if (active[i]) { active[i] = false; both(false); }
        }
    }
    void reset() { for (int i = 0; i < N; i++) { held[i] = 0; deferred[i] = false; used[i] = false; active[i] = false; } }
};
