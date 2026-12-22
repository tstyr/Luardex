#pragma once

#include "core/common.h"

namespace dx {

// One control of the component window of the debug menu: a component in one state, in one theme section.
struct DebugCell {
    enum class Kind { toggle, segment, command, choice, text, nav, slider, bar, debug };
    // In the order of the window's columns.
    enum class State { normal, hover, pressed, disabled, focus, selected };
    Kind kind{};
    State state{};
    int section{}, row{}, column{}, segment{}, module{};
    HWND window{};
};

}
