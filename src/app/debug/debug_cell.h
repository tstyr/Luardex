#pragma once

#include "core/common.h"

namespace dx {

// One control of the component window of the debug menu: a component in one state, in one theme section.
struct DebugCell {
    // tile and level are the controls of the control centre.
    enum class Kind { toggle, segment, command, choice, text, nav, slider, bar, debug, tile, level };
    // In the order of the window's columns; a category may leave some out.
    enum class State { normal, hover, pressed, disabled, focus, selected };
    Kind kind{};
    State state{};
    int section{}, row{}, column{}, segment{}, module{};
    HWND window{};
};

}
