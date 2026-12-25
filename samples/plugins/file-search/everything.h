#pragma once
// The messages of Everything's published IPC, written and read. No window here (everything_client.h sends them).
// The numbers follow voidtools' public everything_ipc.h (MIT, see docs/licenses.md). Nothing of it is included.
#include "results.h"
#include <cstring>

inline constexpr wchar_t everythingClass[] = L"EVERYTHING_TASKBAR_NOTIFICATION";
// WM_USER, with the question in wParam.
inline constexpr WPARAM everythingMajor = 0, everythingMinor = 1, everythingRevision = 2, everythingLoaded = 401,
    everythingIndexed = 411;
inline constexpr LPARAM everythingModifiedIndexed = 4; // For everythingIndexed.
inline constexpr ULONG_PTR everythingQueryData = 18;   // WM_COPYDATA: the second form of a query, since 1.4.1.
inline constexpr DWORD askName = 0x1, askPath = 0x2, askSize = 0x10, askModified = 0x40;
inline constexpr DWORD askedFields = askName | askPath | askSize | askModified;
inline constexpr DWORD sortByName = 1, sortByNewest = 14;
// Fifty items with the longest paths stay below this.
inline constexpr size_t replyBytes = 4 * 1024 * 1024;

// Seven numbers and the text with its terminator. replyTo is a window handle, of which Windows keeps 32 bits.
inline std::vector<std::byte> everythingQuery(HWND replyTo, DWORD replyData, std::wstring_view search, DWORD sort) {
    const DWORD head[]{static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(replyTo)), replyData, 0 /* flags */, 0 /* offset */,
        static_cast<DWORD>(foundLimit), askedFields, sort};
    std::vector<std::byte> bytes(sizeof(head) + (search.size() + 1) * sizeof(wchar_t));
    std::memcpy(bytes.data(), head, sizeof(head));
    std::memcpy(bytes.data() + sizeof(head), search.data(), search.size() * sizeof(wchar_t));
    return bytes;
}

// Reads bytes that another program wrote: every position and length is checked before it is followed.
class ReplyBytes {
public:
    ReplyBytes(const void* data, size_t size) : data_(static_cast<const std::byte*>(data)), size_(size) {}
    size_t size() const { return size_; }
    template <typename Value> bool read(unsigned long long& at, Value& value) const {
        if (at > size_ || size_ - at < sizeof(value)) return false;
        std::memcpy(&value, data_ + at, sizeof(value));
        at += sizeof(value);
        return true;
    }
    // A count of characters, the characters and a terminator.
    bool text(unsigned long long& at, std::wstring& value) const {
        DWORD length = 0;
        if (!read(at, length)) return false;
        if (length > pathUnits) return false; // Also keeps the sum below from running over.
        const unsigned long long bytes = (static_cast<unsigned long long>(length) + 1) * sizeof(wchar_t);
        if (size_ - at < bytes) return false;
        std::wstring whole(length + size_t{1}, L'\0');
        std::memcpy(whole.data(), data_ + at, static_cast<size_t>(bytes));
        if (whole.back() != L'\0') return false;
        whole.pop_back();
        if (whole.find(L'\0') != std::wstring::npos) return false;
        value = std::move(whole);
        at += bytes;
        return true;
    }

private:
    const std::byte* data_;
    size_t size_;
};

// Nothing when the reply as a whole cannot be trusted. An item that is broken, or that names something that
// must not be opened, is left out.
inline std::optional<std::vector<Found>> readEverythingReply(const void* data, size_t size) {
    if (!data || size > replyBytes) return std::nullopt;
    const ReplyBytes bytes(data, size);
    unsigned long long at = 0;
    DWORD total = 0, count = 0, offset = 0, fields = 0, sort = 0;
    if (!bytes.read(at, total) || !bytes.read(at, count) || !bytes.read(at, offset) || !bytes.read(at, fields) ||
        !bytes.read(at, sort)) return std::nullopt;
    if (count > foundLimit) return std::nullopt; // More than was asked for.
    if (offset != 0) return std::nullopt;
    // The items hold the fields in the order of the bits, so an unknown one would shift all that follow.
    if (fields & ~askedFields) return std::nullopt;
    if ((fields & (askName | askPath)) != (askName | askPath)) return std::nullopt;
    // Where the items' own fields may begin. Every read of the table is checked like any other.
    const unsigned long long table = at + static_cast<unsigned long long>(count) * 2 * sizeof(DWORD);

    std::vector<Found> items;
    DWORD broken = 0;
    for (DWORD index = 0; index < count; ++index) {
        DWORD flags = 0, start = 0;
        if (!bytes.read(at, flags) || !bytes.read(at, start)) return std::nullopt;
        Found found;
        found.directory = (flags & 3) != 0; // A folder or a drive.
        unsigned long long from = start, value = 0;
        bool whole = start >= table;
        if (whole) whole = bytes.text(from, found.name) && bytes.text(from, found.folder);
        if (whole && (fields & askSize)) {
            whole = bytes.read(from, value);
            if (whole && value != ~0ull) found.size = value; // All bits: not known.
        }
        if (whole && (fields & askModified)) {
            whole = bytes.read(from, value);
            if (whole && value != ~0ull && value != 0) found.modified = value;
        }
        if (!whole) ++broken;
        else if (usable(found)) items.push_back(std::move(found));
    }
    if (count && broken == count) return std::nullopt; // Not laid out as expected at all.
    return items;
}
