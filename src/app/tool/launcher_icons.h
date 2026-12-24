#pragma once
#include "core/common.h"
#include "graphics/icon_images.h"
#include <unordered_map>
#include <unordered_set>

// Icons for the launcher that covers the screen where it draws them larger than the icons that are kept
// (DockImages::keptSide): at 200 %, or with a large size chosen. They are loaded on a thread of their own at
// the size at which they are drawn and handed over once; nothing of them stays here, and nothing at all is
// loaded where the kept icons are large enough.
namespace dx::launcher {
// The icons of the launcher that covers the screen, each at the size at which it is drawn. The icons that the
// app keeps for everything else are 128 pixels: a page of them, the pages beside it and what its folders show
// were 12 MB, and stayed after the launcher had closed. Here a tile of 72 pixels takes a third of that, and
// once the launcher has gone only what its first page shows stays (keep()).
// Used by one thread. `side` is the longest side that a picture was wanted at; no picture is larger than that.
class IconShelf {
public:
    using Picture = std::shared_ptr<const DockImages::Image>;
    struct Want {
        std::wstring target;
        int side{};
    };
    // Takes a picture in, made smaller where it is larger than `side`. One that is already there stays where it
    // serves a larger size than the new one. Then the pictures used longest ago go until `budget` bytes hold.
    void put(const std::wstring& target, const Picture& picture, int side, size_t budget) {
        if (!picture || side < 1) return;
        auto& entry = entries_[target];
        if (entry.picture && entry.picture->pixels && entry.side >= side) { entry.used = ++use_; return; }
        // Made before anything is counted: there may be no memory for it.
        auto smaller = DockImages::reduced(*picture, side);
        auto kept = smaller.pixels ? std::make_shared<const DockImages::Image>(std::move(smaller)) : picture;
        bytes_ -= entry.bytes;
        entry.picture = std::move(kept);
        entry.side = side;
        entry.bytes = DockImages::bytes(*entry.picture);
        entry.used = ++use_;
        bytes_ += entry.bytes;
        fit(budget, target);
    }
    // The picture, also one without pixels: the icon was asked for and there is none.
    const DockImages::Image* find(const std::wstring& target) {
        const auto found = entries_.find(target);
        if (found == entries_.end()) return nullptr;
        found->second.used = ++use_;
        return found->second.picture.get();
    }
    // The size that the picture serves; 0 where there is none.
    int side(const std::wstring& target) const {
        const auto found = entries_.find(target);
        return found == entries_.end() ? 0 : found->second.side;
    }
    // Only these stay, each no larger than it is wanted now. A target that is named twice keeps the larger size.
    // One that could not be loaded goes as well: the next time the launcher opens, it is asked for once more.
    void keep(const std::vector<Want>& wanted) {
        std::unordered_map<std::wstring, int> sides;
        for (const auto& want : wanted) {
            auto& most = sides[want.target];
            most = std::max(most, want.side);
        }
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            const auto want = sides.find(entry->first);
            if (want == sides.end() || want->second < 1 || !entry->second.picture || !entry->second.picture->pixels) {
                bytes_ -= entry->second.bytes;
                entry = entries_.erase(entry);
                continue;
            }
            auto& held = entry->second;
            if (held.side > want->second) {
                if (auto smaller = DockImages::reduced(*held.picture, want->second); smaller.pixels) {
                    auto kept = std::make_shared<const DockImages::Image>(std::move(smaller));
                    bytes_ -= held.bytes;
                    held.picture = std::move(kept);
                    held.bytes = DockImages::bytes(*held.picture);
                    bytes_ += held.bytes;
                }
                held.side = want->second;
            }
            ++entry;
        }
    }
    void clear() { entries_.clear(); bytes_ = 0; }
    size_t count() const { return entries_.size(); }
    size_t bytes() const { return bytes_; }

private:
    struct Entry {
        Picture picture;
        int side{};
        size_t bytes{};
        unsigned long long used{};
    };
    // The one that was just put stays, also where it alone is more than the budget.
    void fit(size_t budget, const std::wstring& newest) {
        while (bytes_ > budget && entries_.size() > 1) {
            auto oldest = entries_.end();
            for (auto entry = entries_.begin(); entry != entries_.end(); ++entry)
                if (entry->first != newest && (oldest == entries_.end() || entry->second.used < oldest->second.used)) oldest = entry;
            if (oldest == entries_.end()) return;
            bytes_ -= oldest->second.bytes;
            entries_.erase(oldest);
        }
    }
    std::unordered_map<std::wstring, Entry> entries_;
    size_t bytes_{};
    unsigned long long use_{};
};

// The icons of one picture with transparency. It is drawn twice, on black and on white, and what the two have
// in common is what stays (ui::paintTransparent). The loaders bring icons at any time: one that came between
// the two drawings was the sign for a missing icon in the first and the icon in the second, and all that
// differed turned black. While a Hold lives, what was found first for a target is what is found again, also
// that there was nothing. The icon that came late is painted when its arrival is told.
// Used by one thread.
class HeldIcons {
public:
    using Picture = std::shared_ptr<const DockImages::Image>;
    class Hold {
    public:
        explicit Hold(HeldIcons& icons) : icons_(icons) { ++icons_.holds_; }
        ~Hold() { if (!--icons_.holds_) icons_.found_.clear(); }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
    private:
        HeldIcons& icons_;
    };
    // look() asks the store of the app. Without a Hold it is asked every time.
    template <class Look> Picture find(const std::wstring& target, Look look) {
        if (!holds_) return look();
        if (const auto known = found_.find(target); known != found_.end()) return known->second;
        return found_.emplace(target, look()).first->second;
    }

private:
    std::unordered_map<std::wstring, Picture> found_;
    int holds_{};
};

// What is asked for when the queue of the loaders has room again: the icons of the page on screen that are not
// there, each once for one showing of a page. A page whose icons are more than can be kept would otherwise ask
// for the ones that made way for the others, without end.
template <class Has> std::vector<std::wstring> iconsToAsk(const std::vector<std::wstring>& wanted,
    std::unordered_set<std::wstring>& asked, size_t room, Has has) {
    std::vector<std::wstring> next;
    for (const auto& target : wanted) {
        if (next.size() >= room) break;
        if (has(target) || !asked.insert(target).second) continue;
        next.push_back(target);
    }
    return next;
}

// The icons at more than the kept size, see above the namespace.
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
    // The largest side that is loaded: asked for more, an icon comes at this size.
    static constexpr int largest = 256;
    static constexpr int sideFor(int drawn) { return std::clamp(drawn, 1, largest); }
    // Asks for one more icon, sideFor(side) pixels at its longest. False when no thread could be started.
    bool ask(const std::wstring& target, int side);
    std::vector<Icon> take();
    // Forgets what was asked for and what nobody took.
    void cancel();

private:
    struct State;
    std::shared_ptr<State> state_;
};
}
