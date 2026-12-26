#include <initializer_list>
#include "windowing/policy.h"
int wmain() {
    for (int i = 0; i < 64; i++) {
        State s{bool(i & 1), bool(i & 2), bool(i & 4), bool(i & 8), bool(i & 16), bool(i & 32)};
        if (s.fullscreen || s.switching) {
            for (Mode m : {Mode::Desktop, Mode::Intelligent, Mode::Always})
                if (visible(m, s))
                    return 1;
        } else {
            if (visible(Mode::Desktop, s) != (s.desktop || s.interaction))
                return 2;
            if (visible(Mode::Intelligent, s) != (!s.covered || s.edge || s.interaction))
                return 3;
            if (!visible(Mode::Always, s))
                return 4;
        }
    }
    return 0;
}
