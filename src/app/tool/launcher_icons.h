#pragma once
#include "core/common.h"
#include "graphics/icon_images.h"
#include <compressapi.h>
#include <array>
#include <deque>
#include <unordered_map>
#include <unordered_set>

// The icons of the launcher that covers the screen: what it keeps of them, packed while it is closed
// (IconShelf), and how it gets those that it draws larger than the icons of the app (SharpIcons).
namespace dx::launcher {
// The pixels of icons in less memory, by a compression that is part of Windows (XPRESS with Huffman coding).
// 78 icons of 108 pixels took 28 % of their size, 0.2 ms each to pack and 0.1 ms to unpack. Used by one thread.
class IconPacker {
public:
    IconPacker() = default;
    ~IconPacker() { release(); }
    IconPacker(const IconPacker&) = delete;
    IconPacker& operator=(const IconPacker&) = delete;
    // Empty where there is nothing to pack, and where Windows cannot do it.
    std::vector<BYTE> pack(const DockImages::Image& image);
    // visible: that of the picture that was packed. Without pixels where it cannot be read.
    DockImages::Image unpack(const std::vector<BYTE>& packed, const RECT& visible);
    // Gives back the memory that this takes to work. The next use asks Windows for it again.
    void release();

private:
    COMPRESSOR_HANDLE packer_{};
    DECOMPRESSOR_HANDLE unpacker_{};
    std::vector<BYTE> room_;
};

// The icons of the launcher that covers the screen, each at the size at which it is drawn. The icons that the
// app keeps for everything else are 128 pixels: a page of them, the pages beside it and what its folders show
// were 12 MB, and stayed after the launcher had closed. Here a tile of 72 pixels takes a third of that, and
// once the launcher has gone all of them are packed (rest()): opened again, it has every icon that it had, and
// asks the shell for none. Kept as they are, only those of the first page had room, and the others were loaded
// anew each time.
// Used by one thread. `side` is the longest side that a picture was wanted at; no picture is larger than that.
class IconShelf {
public:
    using Picture = std::shared_ptr<const DockImages::Image>;
    struct Want {
        std::wstring target;
        int side{};
    };
    // Packed, icons take 28 to 33 % of their size: what fits while the launcher is open fits when it is closed.
    static constexpr size_t packedShare = 3;
    // Takes a picture in, made smaller where it is larger than `side`. One that is already there stays where it
    // serves a larger size than the new one. Then the pictures used longest ago are packed until `budget` bytes
    // hold the others, and packed ones go until a third of `budget` holds them.
    void put(const std::wstring& target, const Picture& picture, int side, size_t budget) {
        if (!picture || side < 1) return;
        budget_ = budget;
        auto& entry = entries_[target];
        const bool there = entry.bytes || !entry.packed.empty();
        // Nor does an icon that is there make way for one that could not be loaded.
        if (there && (entry.side >= side || !picture->pixels)) {
            entry.used = ++use_;
            // A smaller tile also means a smaller budget, even when this icon needs no replacement.
            // If it no longer fits packed, keep the requested icon open just as find() would.
            if (!entry.picture && entry.packed.size() > budget_ / packedShare) find(target);
            else fit(target);
            return;
        }
        // Made before anything is counted: there may be no memory for it.
        auto smaller = DockImages::reduced(*picture, side);
        auto kept = smaller.pixels ? std::make_shared<const DockImages::Image>(std::move(smaller)) : picture;
        dropPacked(entry);
        hold(entry, std::move(kept));
        entry.side = side;
        entry.used = ++use_;
        fit(target);
    }
    // The picture, also one without pixels: the icon was asked for and there is none. It is unpacked where it was
    // packed. What this gives is there until the next picture is put or found.
    const DockImages::Image* find(const std::wstring& target) {
        const auto found = entries_.find(target);
        if (found == entries_.end()) return nullptr;
        auto& entry = found->second;
        entry.used = ++use_;
        if (!entry.picture) {
            auto image = packer_.unpack(entry.packed, entry.visible);
            if (!image.pixels) { drop(found); return nullptr; } // It is asked for again.
            hold(entry, std::make_shared<const DockImages::Image>(std::move(image)));
            fit(target);
        }
        return entry.picture.get();
    }
    // The size that the picture serves; 0 where there is none.
    int side(const std::wstring& target) const {
        const auto found = entries_.find(target);
        return found == entries_.end() ? 0 : found->second.side;
    }
    // The launcher has gone, and with it all that own() does not know: a search shows icons of files and settings,
    // which would stay for good and in the end push out those of the pages. first: as for rest(), so that a
    // picture that is put after this does not push it out either.
    template <class Own> void retain(Own own, const std::vector<Want>& first) {
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            if (own(entry->first)) ++entry;
            else entry = drop(entry);
        }
        use(first);
    }
    // The launcher has gone: everything is packed. first: what it shows first when it opens, which is the last to
    // go where a third of `budget` is too little for all. One that could not be loaded goes: the next time the
    // launcher opens, it is asked for once more. At most `most` pictures are packed; false where some are left.
    bool rest(const std::vector<Want>& first, size_t budget, size_t most = SIZE_MAX) {
        budget_ = budget;
        bool able = true; // Windows can pack. Asked once more by the next call and not for every picture.
        std::unordered_set<std::wstring> stays;
        for (const auto& want : first) stays.insert(want.target);
        use(first);
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            auto& held = entry->second;
            if (!held.picture) { ++entry; continue; }
            if (!held.bytes) { entry = drop(entry); continue; }
            if (able && held.packed.empty()) {
                if (!most) return false;
                --most;
            }
            bool folded = false;
            if (able || !held.packed.empty()) folded = fold(held);
            able = able && folded;
            // Where Windows cannot pack, the first page stays as it is and the rest goes, as it did before.
            if (!folded && !stays.contains(entry->first)) entry = drop(entry);
            else ++entry;
        }
        fitPacked();
        packer_.release();
        return true;
    }
    void clear() { entries_.clear(); bytes_ = packed_ = 0; packer_.release(); }
    size_t count() const { return entries_.size(); }
    size_t bytes() const { return bytes_ + packed_; }
    size_t packedBytes() const { return packed_; }

private:
    struct Entry {
        Picture picture;          // Nothing while it is only there packed.
        std::vector<BYTE> packed; // Stays when the picture is unpacked, so that it is packed once.
        RECT visible{};
        int side{};
        size_t bytes{};           // Of the picture.
        unsigned long long used{};
    };
    using Entries = std::unordered_map<std::wstring, Entry>;
    void use(const std::vector<Want>& wants) {
        for (const auto& want : wants)
            if (const auto found = entries_.find(want.target); found != entries_.end()) found->second.used = ++use_;
    }
    void hold(Entry& entry, Picture picture) {
        bytes_ -= entry.bytes;
        entry.picture = std::move(picture);
        entry.bytes = DockImages::bytes(*entry.picture);
        entry.visible = entry.picture->visible;
        bytes_ += entry.bytes;
    }
    void dropPacked(Entry& entry) {
        packed_ -= entry.packed.size();
        // Clearing a vector leaves its allocation on the shelf, outside the budget just returned.
        std::vector<BYTE>().swap(entry.packed);
    }
    Entries::iterator drop(Entries::iterator entry) {
        bytes_ -= entry->second.bytes;
        packed_ -= entry->second.packed.size();
        return entries_.erase(entry);
    }
    // Only the packed form stays. False where there is none; the picture is then still there.
    bool fold(Entry& entry) {
        if (entry.packed.empty()) {
            entry.packed = packer_.pack(*entry.picture);
            packed_ += entry.packed.size();
        }
        if (entry.packed.empty()) return false;
        bytes_ -= std::exchange(entry.bytes, 0);
        entry.picture.reset();
        return true;
    }
    template <class Which> Entries::iterator oldest(Which which) {
        auto found = entries_.end();
        for (auto entry = entries_.begin(); entry != entries_.end(); ++entry)
            if (which(*entry) && (found == entries_.end() || entry->second.used < found->second.used)) found = entry;
        return found;
    }
    // The one that was just put or found stays, also where it alone is more than the budget.
    void fit(const std::wstring& newest) {
        while (bytes_ > budget_) {
            const auto entry = oldest([&](const auto& item) { return item.second.bytes && item.first != newest; });
            if (entry == entries_.end()) break;
            if (!fold(entry->second)) drop(entry);
        }
        fitPacked();
    }
    void fitPacked() {
        while (packed_ > budget_ / packedShare) {
            const auto entry = oldest([](const auto& item) { return !item.second.packed.empty(); });
            if (entry == entries_.end()) return;
            if (entry->second.picture) dropPacked(entry->second);
            else drop(entry);
        }
    }
    Entries entries_;
    IconPacker packer_;
    size_t bytes_{}, packed_{}, budget_{};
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

// What the launcher will ask for when it opens for the first time, loaded before that: a few icons at a time, in
// the order of the pages and each asked for once. It ends when all have been read, or when nothing has moved for so
// long that the loaders must be waiting for a drive that is gone.
class IconsAhead {
public:
    static constexpr int stillMost = 200; // Looks in a row that find nothing changed.
    bool planned() const { return planned_; }
    bool over() const { return over_; }
    size_t asked() const { return asked_; }
    // wants: the first page first. No more than `most` of them, which is what the shelf holds.
    void plan(const std::vector<IconShelf::Want>& wants, size_t most) {
        forget();
        planned_ = true;
        std::unordered_set<std::wstring> known;
        for (const auto& want : wants) {
            if (left_.size() >= most) break;
            if (known.insert(want.target).second) left_.push_back(want);
        }
    }
    // A window has opened. What it shows it asks for itself, and what comes first may be something else after it.
    void forget() {
        left_.clear();
        planned_ = false;
        still_ = 0;
        seen_ = {};
    }
    // The settings may have changed what the launcher shows first, or how large.
    void again() {
        forget();
        over_ = false;
        asked_ = 0;
    }
    // One look at how things stand. underway and there: how many icons the loaders have before them or are reading,
    // and how many they have brought, whoever asked for them.
    void look(size_t underway, size_t there) {
        const std::array<size_t, 3> now{left_.size() + 1, underway, there};
        still_ = now == seen_ ? still_ + 1 : 0;
        seen_ = now;
        if ((planned_ && left_.empty() && !underway) || still_ >= stillMost) {
            forget();
            over_ = true;
        }
    }
    // The next `part` of those that has(want) does not know, to be asked for now.
    template <class Has> std::vector<std::wstring> next(size_t part, Has has) {
        std::vector<std::wstring> now;
        while (!left_.empty() && now.size() < part) {
            if (!has(left_.front())) now.push_back(left_.front().target);
            left_.pop_front();
        }
        asked_ += now.size();
        return now;
    }

private:
    std::deque<IconShelf::Want> left_;
    std::array<size_t, 3> seen_{};
    size_t asked_{};
    int still_{};
    bool planned_{}, over_{};
};

// Icons for tiles that are larger than the icons that the app keeps (DockImages::keptSide): at 200 %, or with a
// large size chosen. They are loaded on a thread of their own at the size at which they are drawn and handed
// over once, to the shelf; nothing of them stays here, and nothing at all is loaded where the kept icons are
// large enough.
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
