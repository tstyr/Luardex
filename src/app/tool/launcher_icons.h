#pragma once
#include "core/common.h"
#include "graphics/icon_images.h"
#include <unordered_set>

// Icons for the launcher that covers the screen where it draws them larger than the icons that are kept
// (DockImages::keptSide): at 200 %, or with a large size chosen. They are loaded on a thread of their own at
// the size at which they are drawn and handed over once; nothing of them stays here, and nothing at all is
// loaded where the kept icons are large enough.
namespace dx::launcher {
class SharpIcons {
public:
    struct Icon {
        std::wstring target;
        int side{};
        DockImages::Image image; // Without pixels where the icon could not be loaded.
    };
    SharpIcons();
    ~SharpIcons();
    SharpIcons(const SharpIcons&) = delete;
    SharpIcons& operator=(const SharpIcons&) = delete;
    // The owner gets `message` when icons can be taken.
    void attach(HWND owner, UINT message);
    // Asks for one more icon, `side` pixels at its longest. False when no thread could be started.
    bool ask(const std::wstring& target, int side);
    std::vector<Icon> take();
    // Forgets what was asked for and what nobody took.
    void cancel();

private:
    struct State;
    std::shared_ptr<State> state_;
};
}
