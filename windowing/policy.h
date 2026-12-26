#pragma once
enum class Mode { Desktop, Intelligent, Always };
struct State {
    bool desktop = false, fullscreen = false, covered = false, edge = false, interaction = false,
         switching = false;
};
inline bool visible(Mode mode, State s) {
    if (s.switching || s.fullscreen)
        return false;
    if (s.interaction)
        return true;
    if (mode == Mode::Desktop)
        return s.desktop;
    return mode == Mode::Always || !s.covered || s.edge;
}
