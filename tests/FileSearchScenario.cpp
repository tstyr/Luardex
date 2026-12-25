// The file search sample. "logic" uses no window and no communication. "backends" runs the two ways of searching
// against stand-ins: a window of this process in the place of Everything, and rows made in memory in the place of
// the index. Neither Everything nor the Windows Search service is asked, so neither is proved to answer this way.
#include "../samples/plugins/file-search/everything_client.h"
#include "../samples/plugins/file-search/open.h" // The shell itself is never asked here: it would open windows.
#include "../samples/plugins/file-search/windows_search.h"
#include "../samples/plugins/file-search/screen.h"
#include "plugins/plugin_view.h"

#include <atomic>
#include <comutil.h>
#pragma comment(lib, "comsuppw.lib")
#include <cstdio>
#include <cstdlib>

namespace {
using namespace std::chrono_literals;
using Microsoft::WRL::ComPtr;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

// Changes that are the same on every run.
struct Sequence {
    unsigned state;
    unsigned operator()() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
};

// Bytes that end where no memory is, so that reading one byte past them ends the test.
class Guarded {
public:
    explicit Guarded(const std::vector<std::byte>& bytes) : size_(bytes.size()) {
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        const size_t page = system.dwPageSize, used = (size_ / page + 1) * page;
        base_ = static_cast<std::byte*>(VirtualAlloc(nullptr, used + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        require(base_ != nullptr, "memory for a guarded reply");
        DWORD before = 0;
        require(VirtualProtect(base_ + used, page, PAGE_NOACCESS, &before) != 0, "a page that cannot be read");
        data_ = base_ + used - size_;
        if (size_) std::memcpy(data_, bytes.data(), size_);
    }
    ~Guarded() { VirtualFree(base_, 0, MEM_RELEASE); }
    Guarded(const Guarded&) = delete;
    Guarded& operator=(const Guarded&) = delete;
    const void* data() const { return data_; }
    size_t size() const { return size_; }

private:
    std::byte* base_{};
    std::byte* data_{};
    size_t size_;
};
std::optional<std::vector<Found>> readGuarded(const std::vector<std::byte>& bytes) {
    const Guarded guarded(bytes);
    return readEverythingReply(guarded.data(), guarded.size());
}

struct Item {
    std::wstring name, folder;
    DWORD flags = 0;
    unsigned long long size = 0, modified = 0;
};
void append(std::vector<std::byte>& bytes, const void* data, size_t size) {
    const auto* from = static_cast<const std::byte*>(data);
    bytes.insert(bytes.end(), from, from + size);
}
void put(std::vector<std::byte>& bytes, size_t at, DWORD value) { std::memcpy(bytes.data() + at, &value, sizeof(value)); }
void appendText(std::vector<std::byte>& bytes, const std::wstring& text) {
    const DWORD length = static_cast<DWORD>(text.size());
    append(bytes, &length, sizeof(length));
    append(bytes, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
}
// As Everything lays a reply out: five numbers, a table of flags and positions, then the fields of each item.
std::vector<std::byte> replyOf(const std::vector<Item>& items, DWORD fields = askedFields, DWORD offset = 0) {
    const DWORD head[]{static_cast<DWORD>(items.size()), static_cast<DWORD>(items.size()), offset, fields, sortByNewest};
    std::vector<std::byte> bytes;
    append(bytes, head, sizeof(head));
    bytes.resize(sizeof(head) + items.size() * 8);
    for (size_t i = 0; i < items.size(); ++i) {
        put(bytes, sizeof(head) + i * 8, items[i].flags);
        put(bytes, sizeof(head) + i * 8 + 4, static_cast<DWORD>(bytes.size()));
        if (fields & askName) appendText(bytes, items[i].name);
        if (fields & askPath) appendText(bytes, items[i].folder);
        if (fields & askSize) append(bytes, &items[i].size, 8);
        if (fields & askModified) append(bytes, &items[i].modified, 8);
    }
    return bytes;
}
constexpr size_t headBytes = 20;

void checkQuery() {
    require(readQuery(L"").words.empty() && readQuery(L" \u3000\t ").words.empty() && !readQuery(L" ").impossible,
        "nothing typed asks nothing");
    require(readQuery(L"  report\u30002026\tfinal ").words == std::vector<std::wstring>{L"report", L"2026", L"final"},
        "words are split at spaces, the wide one too");
    for (const wchar_t* typed : {L"a*b", L"a?", L"say \"x\"", L"a|b", L"<a", L"a>", L"C:", L"a\\b", L"a/b", L"size:1"}) {
        const auto query = readQuery(typed);
        require(query.impossible && query.words.empty(), "a sign no file name can hold asks nothing");
    }
    const auto signs = readQuery(L"!old 50% a_b [1] it's a;b &^]-+=~`@#$(){},.");
    require(!signs.impossible && signs.words.size() == 7, "signs a file name can hold are kept");
    require(readQuery(std::wstring(500, L'x')).words.front().size() == queryUnits, "no longer than the field holds");

    require(everythingSearch({L"!old", L"a b"}) == L"\"!old\" \"a b\"", "each word is quoted for Everything");
    require(likeLiteral(L"50%_[x]'") == L"50[%][_][[]x]''", "the signs of LIKE and the quote stand for themselves");
    require(windowsSearchSql({L"it's", L"100%"}) ==
        L"SELECT TOP 50 System.ItemUrl, System.Size, System.DateModified, System.FileAttributes FROM SystemIndex "
        L"WHERE SCOPE='file:' AND System.FileName LIKE '%it''s%' AND System.FileName LIKE '%100[%]%' "
        L"ORDER BY System.DateModified DESC", "the SQL for two words");
    // Whatever is typed, the quotes of the SQL stay in pairs: no word ends the text it is in.
    const std::wstring_view letters = L"a'%_[] ;-\"*";
    Sequence random{7};
    for (int round = 0; round < 2000; ++round) {
        std::wstring typed;
        for (int i = 0; i < 12; ++i) typed += letters[random() % letters.size()];
        const auto sql = windowsSearchSql(readQuery(typed).words);
        require(std::count(sql.begin(), sql.end(), L'\'') % 2 == 0, "quotes stay in pairs");
    }
}

void checkRequest() {
    const auto bytes = everythingQuery(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x1234)), 77, L"\"ab\"",
        sortByName);
    DWORD head[7]{};
    require(bytes.size() == sizeof(head) + 5 * sizeof(wchar_t), "seven numbers and the text with its terminator");
    std::memcpy(head, bytes.data(), sizeof(head));
    require(head[0] == 0x1234 && head[1] == 77 && head[2] == 0 && head[3] == 0 && head[4] == 50 && head[5] == 0x53 &&
        head[6] == 1, "window, reply number, flags, offset, limit, fields and order");
    wchar_t text[5]{};
    std::memcpy(text, bytes.data() + sizeof(head), sizeof(text));
    require(std::wstring_view(text, 5) == std::wstring_view(L"\"ab\"", 5), "the text");
}

void checkReply() {
    const auto good = replyOf({{L"a.txt", L"C:\\work", 0, 2048, 100}, {L"dir", L"C:", 1, ~0ull, ~0ull},
        {L"b.txt", L"\\\\server\\share", 0, 0, 0}});
    const auto items = readGuarded(good);
    require(items && items->size() == 3, "three items");
    require((*items)[0] == Found{L"C:\\work", L"a.txt", false, 2048, 100}, "a file");
    require((*items)[1] == Found{L"C:", L"dir", true, std::nullopt, std::nullopt}, "a folder with nothing known");
    require((*items)[2] == Found{L"\\\\server\\share", L"b.txt", false, 0, std::nullopt}, "a share, a date of zero");
    require(readGuarded(replyOf({}))->empty(), "no match is an answer");
    const auto plainFields = readGuarded(replyOf({{L"a", L"C:"}}, askName | askPath));
    require(plainFields && plainFields->size() == 1 && !(*plainFields)[0].size && !(*plainFields)[0].modified,
        "a reply that leaves out sizes and dates");

    require(!readEverythingReply(nullptr, 20), "no data");
    require(!readGuarded({}), "an empty reply");
    for (size_t length = 0; length < good.size(); ++length) {
        const auto cutShort = readGuarded({good.begin(), good.begin() + static_cast<ptrdiff_t>(length)});
        require(!cutShort || cutShort->size() < 3, "a reply cut short is never whole");
    }

    std::vector<Item> many(51, Item{L"a", L"C:"});
    require(!readGuarded(replyOf(many)), "more items than were asked for");
    many.resize(50);
    require(readGuarded(replyOf(many))->size() == 50, "as many as were asked for");
    require(!readGuarded(replyOf({{L"a", L"C:"}}, askedFields, 1)), "another offset than asked");
    require(!readGuarded(replyOf({{L"a", L"C:"}}, askedFields | 0x4)), "a field that was not asked for");
    require(!readGuarded(replyOf({{L"a", L"C:"}}, askName | askSize)), "a reply without the folders");
    auto unannounced = replyOf({{L"a", L"C:"}});
    put(unannounced, 12, askName | askSize | askModified); // The folder is there, but not said to be.
    require(!readGuarded(unannounced), "a reply that does not say it has the folders");
    auto table = replyOf({});
    put(table, 4, 40);
    require(!readGuarded(table), "a table that reaches past the end");

    // A table of one item, changed in one place each.
    const auto one = replyOf({{L"ab", L"C:\\x", 0, 1, 2}});
    const size_t start = headBytes + 8, nameEnd = start + 4 + 2 * 2;
    const auto changed = [&](size_t at, DWORD value) {
        auto bytes = one;
        put(bytes, at, value);
        return readGuarded(bytes);
    };
    require(!changed(headBytes + 4, static_cast<DWORD>(one.size())), "an item that starts at the end");
    require(!changed(headBytes + 4, 0x7FFFFFF0), "an item that starts far outside");
    require(!changed(headBytes + 4, 0xFFFFFFFF), "a position that would wrap");
    require(!changed(headBytes + 4, 0), "an item that starts inside the head");
    require(!changed(start, 0x7FFFFFFF), "a length that reaches far past the end");
    require(!changed(start, 30000), "a length of a possible path that reaches past the end");
    require(!changed(start, 0xFFFFFFFF), "a length that would wrap");
    auto unterminated = one;
    unterminated[nameEnd] = std::byte{'c'};
    require(!readGuarded(unterminated), "a text without its terminator");
    auto inside = one;
    inside[start + 4] = std::byte{0};
    require(!readGuarded(inside), "a terminator inside the text");
    // A name longer than any path, with all of its characters present, is a broken item and not a long name.
    require(!readGuarded(replyOf({{std::wstring(pathUnits + 1, L'a'), L"C:"}})), "a text longer than any path");
    // A sound item written over the table, and a position that points at it, is not an item.
    auto overlapping = replyOf(std::vector<Item>(8, Item{L"b", L"C:"}));
    std::vector<std::byte> laid;
    appendText(laid, L"a");
    appendText(laid, L"C:");
    laid.resize(laid.size() + 16);
    std::memcpy(overlapping.data() + headBytes + 8, laid.data(), laid.size());
    put(overlapping, headBytes + 4, headBytes + 8);
    const auto overlapped = readGuarded(overlapping);
    require(overlapped && !overlapped->empty() && std::all_of(overlapped->begin(), overlapped->end(),
        [](const Found& found) { return found.name == L"b"; }), "an item inside the table is left out");

    // One broken item leaves the others.
    auto oneBroken = replyOf({{L"a", L"C:"}, {L"b", L"C:"}});
    put(oneBroken, headBytes + 4, 0x7FFFFFF0);
    const auto rest = readGuarded(oneBroken);
    require(rest && rest->size() == 1 && (*rest)[0].name == L"b", "the sound item stays");

    // Names and folders that must never reach the shell.
    const auto hostile = readGuarded(replyOf({{L"a.exe ", L"C:\\x"}, {L"b.", L"C:\\x"}, {L"..", L"C:\\x"},
        {L"c\\d", L"C:\\x"}, {L"e:stream", L"C:\\x"}, {L"f", L""}, {L"f", L"work"}, {L"f", L"shell:startup"},
        {L"f", L"\\\\?\\C:\\x"}, {L"f", L"\\\\.\\pipe"}, {L"f", L"https://example"}, {L"f", L"C:\\x\\.."},
        {L"f", L"C:x"}, {L"f", L"C:\\"}, {L"f", L"\\\\server"}, {L"f", L"\\x"}, {L"kept", L"c:\\x y"}}));
    require(hostile && hostile->size() == 1 && (*hostile)[0].name == L"kept", "only a full path of a sound name");

    // A reply larger than fifty items can need.
    auto huge = replyOf({{L"a", L"C:"}});
    huge.resize(replyBytes + 1);
    require(!readGuarded(huge), "a reply that is too large");

    // Whatever is changed in a reply, reading it stays inside it.
    Sequence random{11};
    for (int round = 0; round < 3000; ++round) {
        auto bytes = good;
        for (int change = 0; change < 3; ++change) {
            const size_t at = random() % (bytes.size() - 3);
            // A number of any size, from two draws, or a small one.
            const unsigned high = random(), low = random();
            put(bytes, at,
                random() % 2 ? static_cast<DWORD>(high << 16 | (low & 0xFFFF)) : static_cast<DWORD>(low % 200));
        }
        const auto read = readGuarded(bytes);
        if (read)
            for (const auto& item : *read) require(usable(item), "what is read can be opened safely");
    }
}

void checkResults() {
    std::vector<Found> items{{L"C:", L"b", false, {}, 5}, {L"C:", L"none"}, {L"C:", L"new", false, {}, 9},
        {L"C:\\z", L"a", false, {}, 5}, {L"C:\\a", L"A", false, {}, 5}};
    arrange(items);
    require(items[0].name == L"new" && items[1].folder == L"C:\\a" && items[2].folder == L"C:\\z" &&
        items[3].name == L"b" && items[4].name == L"none", "newest first, then by name and folder, dateless last");
    std::vector<Found> many(60, Found{L"C:", L"a"});
    arrange(many);
    require(many.size() == foundLimit, "no more than fifty");

    require(plain(L"a\tb\x7F") == L"a b ", "control characters become spaces");
    require(plain(L"\xD800x\xDC00\xD83D\xDE00") == L"\uFFFDx\uFFFD\xD83D\xDE00", "half pairs are replaced");
    require(cut(L"abcdef", 4) == L"abc\u2026" && cut(L"abcd", 4) == L"abcd", "cut to the limit");
    require(cut(L"ab\xD83D\xDE00z", 4) == L"ab\u2026", "a pair is not split");
    require(cutMiddle(L"C:\\aaaa\\bbbb\\cccc", 12) == L"C:\\\u2026bbb\\cccc", "the drive and the end are kept");
    for (size_t units = 8; units < 20; ++units) {
        const auto text = cutMiddle(L"C:\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00"
            L"\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00", units);
        require(text.size() <= units && text == plain(text), "cut in the middle without half pairs");
    }

    require(sizeText(0) == L"0 B" && sizeText(1023) == L"1023 B" && sizeText(1024) == L"1.0 KB" &&
        sizeText(10 * 1024) == L"10 KB" && sizeText(1536 * 1024) == L"1.5 MB" &&
        sizeText(3ull << 30) == L"3.0 GB" && sizeText(1024 * 1024 - 1) == L"1.0 MB" &&
        sizeText(1ull << 50) == L"1024 TB", "sizes");
    require(dateText({2026, 3, 0, 5, 7, 9}) == L"2026/03/05 07:09", "a date");
    require(localDateText(133000000000000000ull).size() == 16 && localDateText(~0ull).empty(), "a file time");

    const Found deep{L"C:\\" + std::wstring(200, L'\u3042') + L"\\last", std::wstring(200, L'\u3044') + L".txt", false,
        12345, 133000000000000000ull};
    require(titleText(deep).size() == 96, "a long name is cut");
    const auto detail = detailText(deep);
    require(detail.size() == 100 && detail.starts_with(L"C:\\\u2026") && detail.find(L"\\last") != std::wstring::npos &&
        detail.ends_with(L"12 KB"), "a long folder gives way to the date and the size");
    require(detailText({L"C:", L"d", true, 5, {}}) == L"C:\\", "a folder has no size, a drive root its backslash");

    require(rowId(12, 7) == L"g12-7" && rowIndex(L"g12-7", 12, 8) == 7, "an id names its list and place");
    require(!rowIndex(L"g11-0", 12, 8) && !rowIndex(L"g12-8", 12, 8) && !rowIndex(L"", 12, 8) &&
        !rowIndex(L"g12-07", 12, 8) && !rowIndex(L"C:\\x.exe", 12, 8), "no other id is a row");

    // The largest list there can be is one the host takes, in one message.
    std::vector<luardex::Row> rows;
    std::vector<std::wstring> texts;
    texts.reserve(150);
    for (size_t i = 0; i < foundLimit; ++i) {
        texts.push_back(rowId(4294967295u, i));
        texts.push_back(titleText(deep));
        texts.push_back(detail);
        rows.push_back({texts[i * 3], texts[i * 3 + 1], texts[i * 3 + 2], L'\uE7C3'});
    }
    luardex::View view;
    view.list(L"results", L"結果", rows, texts[0]);
    const auto bytes = winrt::to_string(view.result().Stringify());
    require(bytes.size() < luardex::wire::lineBytes - 4096, "fifty of the longest rows fit in one line");
}

void checkUrls() {
    require(foundFromUrl(L"file:C:/a b/100%25#.txt") == Found{L"C:\\a b", L"100%25#.txt"}, "a file as it is written");
    require(foundFromUrl(L"FILE:///C:/x.txt") == Found{L"C:", L"x.txt"}, "extra slashes before a drive");
    require(foundFromUrl(L"file://server/share/x") == Found{L"\\\\server\\share", L"x"}, "a share");
    for (const wchar_t* url : {L"", L"file:", L"mapi://x/y", L"https://example/a", L"file:x.txt", L"file:C:/a/../b",
            L"file:C:", L"file://?/C:/x", L"file:shell:startup/x", L"mapi://server/share/x", L"mapi:C:/x"})
        require(!foundFromUrl(url), "nothing but a full path of a sound name");
}

void checkChoice() {
    const HANDLE wanted = CreateEventW(nullptr, TRUE, FALSE, nullptr), givenUp = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    const auto files = std::vector<Found>{{L"C:", L"old", false, {}, 1}, {L"C:", L"new", false, {}, 2}};
    int asked = 0;
    const auto index = [&](IndexState state) {
        return [&asked, state, &files] {
            ++asked;
            return IndexAnswer{state, files};
        };
    };
    const auto first = choose({EverythingState::used, files}, wanted, index(IndexState::used));
    require(asked == 0 && first.fromEverything() && !first.fromIndex() && first.items.front().name == L"new",
        "Everything answers and the index is left alone");
    const auto cancelled = choose({EverythingState::cancelled, {}}, wanted, index(IndexState::used));
    require(asked == 0 && cancelled.cancelled() && cancelled.items.empty(), "a search given up goes no further");
    for (const auto state : {EverythingState::notRunning, EverythingState::notResponding, EverythingState::denied,
            EverythingState::tooOld, EverythingState::loading, EverythingState::refused, EverythingState::noReply,
            EverythingState::badReply}) {
        const int before = asked;
        const auto late = choose({state, files}, givenUp, index(IndexState::used));
        require(asked == before && late.cancelled() && late.items.empty(),
            "a search given up while Everything was asked does not go on to the index");
        const auto second = choose({state, files}, wanted, index(IndexState::used));
        require(asked == before + 1 && second.fromIndex() && !second.fromEverything() && second.items.size() == 2 &&
            second.items.front().name == L"new", "the index answers when Everything cannot");
        const auto reason = everythingReason(state);
        require(reason.empty() == (state == EverythingState::notRunning) && reason.size() <= 128,
            "a reason is given for an Everything that runs and was not used");
    }
    for (const auto state : {IndexState::stopped, IndexState::failed}) {
        const auto none = choose({EverythingState::notRunning, {}}, wanted, index(state));
        require(!none.fromIndex() && none.items.empty() && !indexReason(state).empty() &&
            indexReason(state).size() <= 128, "neither answers, and why");
        require(sourceText(none) == L"いまは検索できません", "and the screen says so");
    }
    require(sourceText(first) == L"Everything で検索" && sourceText(choose({}, wanted, index(IndexState::used))) ==
        L"Windows Search で検索（索引のある場所だけ）", "which way is shown");
    require(unavailableAdvice().size() <= 128, "what can be done fits a line");
    CloseHandle(wanted);
    CloseHandle(givenUp);
}

// Waits for a condition of another thread, with a limit so that a failure does not hang the test.
template <typename Condition> bool until(Condition condition) {
    for (int i = 0; i < 1000; ++i) {
        if (condition()) return true;
        Sleep(5);
    }
    return false;
}

void checkSearcher() {
    std::atomic<int> started = 0, changes = 0, gaveUp = 0;
    std::atomic<bool> release = false;
    std::mutex mutex;
    std::vector<std::wstring> searched;
    const auto search = [&](const std::vector<std::wstring>& words, HANDLE cancel) {
        APTTYPE apartment{};
        APTTYPEQUALIFIER qualifier{};
        require(CoGetApartmentType(&apartment, &qualifier) == S_OK && qualifier != APTTYPEQUALIFIER_IMPLICIT_MTA,
            "the search thread initializes COM itself");
        {
            const std::lock_guard lock(mutex);
            searched.push_back(words.front());
        }
        ++started;
        if (words.front() == L"slow" || words.front() == L"stuck") {
            if (WaitForSingleObject(cancel, 5000) == WAIT_OBJECT_0) ++gaveUp;
            // A search that cannot be stopped: its answer still arrives, late.
            if (words.front() == L"slow") until([&] { return release.load(); });
        }
        Answer answer;
        answer.everything = EverythingState::used;
        answer.items = {{L"C:", words.front()}};
        return answer;
    };
    std::vector<std::wstring> drawn; // What was on screen at each call for a redraw.
    {
        const Searcher* current = nullptr;
        Searcher searcher(search, [&] {
            const auto now = current->shown();
            {
                const std::lock_guard lock(mutex);
                drawn.push_back(now.answer.items.empty() ? L"" : now.answer.items.front().name);
            }
            ++changes;
        });
        current = &searcher;
        searcher.ask(L"   ");
        searcher.ask(L"a*b");
        require(searcher.shown().impossible && !searcher.shown().searching && started == 0,
            "what cannot match is not searched for");

        searcher.ask(L"first");
        require(until([&] { return changes == 1; }), "an answer arrives");
        auto shown = searcher.shown();
        require(shown.answered && !shown.searching && shown.answer.items.front().name == L"first", "and is shown");
        const auto firstId = rowId(shown.generation, 0);
        require(searcher.pick(firstId) == L"C:\\first", "a row of it can be picked");

        searcher.ask(L"first ");
        require(!searcher.shown().searching, "the same words are not searched for again");
        searcher.ask(L"first", true);
        require(until([&] { return changes == 2; }) && started == 2, "unless asked to");
        require(!searcher.pick(firstId), "a row of the older list is not the row of the newer one");

        require(progressText(searcher.shown()).empty(), "nothing is said once there is an answer");
        searcher.ask(L"slow");
        require(until([&] { return started == 3; }) && searcher.shown().searching, "a long search is under way");
        require(!searcher.shown().behind && progressText(searcher.shown()) == L"検索中", "it is the one asked for");
        searcher.ask(L"second");
        searcher.ask(L"third");
        require(until([&] { return gaveUp == 1; }), "it is asked to give up");
        require(searcher.shown().behind && progressText(searcher.shown()) == L"前の検索の終わりを待っています",
            "a search that does not return is said to be waited for");
        release = true;
        require(until([&] { return changes == 4; }),
            "drawn when the next search begins, and again with its answer");
        shown = searcher.shown();
        require(!shown.behind && shown.answer.items.front().name == L"third",
            "the late and the passed-over answers are not shown");
        {
            const std::lock_guard lock(mutex);
            require(searched == std::vector<std::wstring>{L"first", L"first", L"slow", L"third"},
                "what was typed over before its turn is never searched for");
            require(drawn == std::vector<std::wstring>{L"first", L"first", L"first", L"third"},
                "an answer that comes late is never on screen");
        }
        Sleep(100);
        require(changes == 4, "one answer for the last question");

        searcher.ask(L"");
        require(searcher.shown().answer.items.empty() && !searcher.pick(rowId(searcher.shown().generation, 0)),
            "an emptied field empties the list");
        searcher.ask(L"stuck");
        require(until([&] { return started == 5; }), "searching again");
    } // Ending while a search is under way gives it up and returns.
    require(until([&] { return gaveUp == 2; }) && changes == 4, "nothing is drawn after the end");
}

// Enter on the words that are being searched for waits for that answer instead of starting over.
void checkEnterWhileSearching() {
    std::atomic<int> started = 0, changes = 0, gaveUp = 0;
    std::atomic<bool> release = false;
    Searcher searcher([&](const std::vector<std::wstring>& words, HANDLE cancel) {
        ++started;
        until([&] { return release.load(); });
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) ++gaveUp;
        Answer answer;
        answer.everything = EverythingState::used;
        answer.items = {{L"C:", words.front()}};
        return answer;
    }, [&] { ++changes; });
    searcher.ask(L"word");
    require(until([&] { return started == 1; }), "the search is under way");
    searcher.ask(L"word", true);
    searcher.ask(L" word ", true);
    release = true;
    // The answer is on screen before the redraw is asked for, so the redraw is what is waited for.
    require(until([&] { return changes >= 1 && !searcher.shown().searching; }), "the answer arrives");
    require(started == 1 && gaveUp == 0 && changes == 1, "and it is that of the one search");
    searcher.ask(L"word", true);
    require(until([&] { return changes == 2; }) && started == 2, "once answered, Enter searches again");
}

// Without a thread to search on, nothing is left as under way, and Enter tries again.
void checkNoThread() {
    std::atomic<int> searched = 0, changes = 0;
    int tried = 0;
    bool none = true;
    Searcher searcher([&](const std::vector<std::wstring>& words, HANDLE) {
        ++searched;
        Answer answer;
        answer.everything = EverythingState::used;
        answer.items = {{L"C:", words.front()}};
        return answer;
    }, [&] { ++changes; }, [&](std::function<void()> body) {
        ++tried;
        if (none) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        return std::thread(std::move(body));
    });
    const auto ask = [&](bool again) {
        try {
            searcher.ask(L"word", again);
        } catch (...) {
            require(false, "a thread that cannot be made is not thrown at the caller");
        }
    };
    ask(false);
    auto shown = searcher.shown();
    require(tried == 1 && !shown.searching && !shown.answered && shown.unstarted, "nothing is under way");
    require(progressText(shown).empty() && statusText(shown).starts_with(L"検索を始められませんでした"),
        "and the screen says so");
    ask(false);
    require(tried == 1, "the same words alone try no more");
    ask(true);
    require(tried == 2 && searcher.shown().unstarted && !searcher.shown().searching, "Enter tries again");
    none = false;
    ask(true);
    require(until([&] { return changes == 1; }), "and searches once there is a thread");
    shown = searcher.shown();
    require(shown.answered && !shown.unstarted && !shown.searching && searched == 1 &&
        shown.answer.items.front().name == L"word", "with its answer on screen");
}

// A search that cannot be given up, as a query of the index cannot while the provider runs it.
void checkUnstoppable() {
    static_assert(Searcher::patience <= std::chrono::milliseconds(200), "well inside the 500 ms the host gives");
    struct Held {
        std::atomic<bool> started = false, returned = false;
        std::atomic<int> drawn = 0;
        const HANDLE hold = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    };
    const auto held = std::make_shared<Held>(); // Shared, as the search outlives this function's Searcher.
    ULONGLONG before = 0;
    {
        Searcher searcher([held](const std::vector<std::wstring>&, HANDLE) {
            held->started = true;
            WaitForSingleObject(held->hold, 20000);
            held->returned = true;
            return Answer{};
        }, [held] { ++held->drawn; });
        searcher.ask(L"x");
        require(until([&] { return held->started.load(); }), "the search is under way");
        before = GetTickCount64();
    }
    require(GetTickCount64() - before < 5000 && !held->returned,
        "the end does not wait for a search that cannot be given up");
    SetEvent(held->hold);
    require(until([&] { return held->returned.load(); }), "it ends by itself later");
    Sleep(100);
    require(held->drawn == 0, "and draws nothing");
}

// What a plugin does when the host asks it to end while such a search runs: it leaves main().
int endWhileSearching() {
    winrt::init_apartment();
    {
        const auto started = std::make_shared<std::atomic<bool>>(false);
        Searcher searcher([started](const std::vector<std::wstring>&, HANDLE) {
            *started = true;
            Sleep(60000);
            return Answer{};
        }, [] {});
        searcher.ask(L"x");
        if (!until([&] { return started->load(); })) return 3;
    }
    winrt::uninit_apartment();
    return 0;
}

void checkProcessEnds() {
    wchar_t self[MAX_PATH]{};
    require(GetModuleFileNameW(nullptr, self, MAX_PATH) != 0, "the test's own path");
    std::wstring command = L"\"" + std::wstring(self) + L"\" end-while-searching";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    require(CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
        &startup, &child) != 0, "a process of this test");
    const bool ended = WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0;
    if (!ended) TerminateProcess(child.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    require(ended && code == 0, "the process ends although a search still runs");
}

// A window in the place of Everything's.
class FakeEverything {
public:
    enum class Mode { replies, repliesLater, refuses, silent, foreign, otherNumber, broken, hung };
    Mode mode = Mode::replies;
    DWORD_PTR major = 1, minor = 4, revision = 1, loaded = 1, dated = 1;
    std::wstring searched;
    DWORD sort = 0, fields = 0;

    FakeEverything() : name_(L"LuardexFakeEverything-" + std::to_wstring(GetCurrentProcessId())),
        ready_(CreateEventW(nullptr, TRUE, FALSE, nullptr)), end_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~FakeEverything() {
        stop();
        CloseHandle(ready_);
        CloseHandle(end_);
    }
    const wchar_t* name() const { return name_.c_str(); }
    // Restarted for each case, so that its answers are set before its thread runs.
    void start() {
        stop();
        ResetEvent(ready_);
        ResetEvent(end_);
        thread_ = std::thread([this] { run(); });
        require(WaitForSingleObject(ready_, 5000) == WAIT_OBJECT_0 && window_, "the stand-in window");
    }
    void stop() {
        if (!thread_.joinable()) return;
        SetEvent(end_);
        thread_.join();
        window_ = nullptr;
    }

private:
    static constexpr UINT later = WM_APP + 1;
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto* self = reinterpret_cast<FakeEverything*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && message == WM_USER) {
            switch (wparam) {
            case everythingMajor: return static_cast<LRESULT>(self->major);
            case everythingMinor: return static_cast<LRESULT>(self->minor);
            case everythingRevision: return static_cast<LRESULT>(self->revision);
            case everythingLoaded: return static_cast<LRESULT>(self->loaded);
            case everythingIndexed: return lparam == everythingModifiedIndexed ? static_cast<LRESULT>(self->dated) : 0;
            default: return 0;
            }
        }
        if (self && message == WM_COPYDATA) return self->query(*reinterpret_cast<const COPYDATASTRUCT*>(lparam));
        if (self && message == later) {
            self->answer();
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    LRESULT query(const COPYDATASTRUCT& copy) {
        if (copy.dwData != everythingQueryData || copy.cbData < 30) return FALSE;
        DWORD head[7]{};
        std::memcpy(head, copy.lpData, sizeof(head));
        replyTo_ = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(head[0]));
        replyData_ = head[1];
        fields = head[5];
        sort = head[6];
        searched.assign(reinterpret_cast<const wchar_t*>(static_cast<const std::byte*>(copy.lpData) + sizeof(head)),
            (copy.cbData - sizeof(head)) / sizeof(wchar_t) - 1);
        if (mode == Mode::refuses) return FALSE;
        if (mode == Mode::repliesLater) PostMessageW(window_, later, 0, 0);
        else if (mode != Mode::silent) answer();
        return TRUE;
    }
    void answer() {
        auto bytes = replyOf({{L"found.txt", L"C:\\fake", 0, 10, 133000000000000000ull}});
        if (mode == Mode::broken) bytes.resize(30);
        const DWORD number = mode == Mode::otherNumber ? replyData_ + 1 : replyData_;
        COPYDATASTRUCT copy{number, static_cast<DWORD>(bytes.size()), bytes.data()};
        // The desktop window belongs to another process than this stand-in.
        const HWND from = mode == Mode::foreign ? GetDesktopWindow() : window_;
        DWORD_PTR taken = 0;
        SendMessageTimeoutW(replyTo_, WM_COPYDATA, reinterpret_cast<WPARAM>(from), reinterpret_cast<LPARAM>(&copy),
            SMTO_ABORTIFHUNG, 2000, &taken);
    }
    void run() {
        WNDCLASSEXW type{sizeof(type)};
        type.lpfnWndProc = proc;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = name_.c_str();
        RegisterClassExW(&type);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, name_.c_str(), L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
            type.hInstance, nullptr);
        if (window_) SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetEvent(ready_);
        if (mode == Mode::hung) WaitForSingleObject(end_, INFINITE); // Reads no message.
        else
            while (MsgWaitForMultipleObjects(1, &end_, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0) {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
            }
        if (window_) DestroyWindow(window_);
    }
    const std::wstring name_;
    const HANDLE ready_, end_;
    HWND window_{}, replyTo_{};
    DWORD replyData_ = 0;
    std::thread thread_;
};

void checkEverythingClient() {
    using State = EverythingState;
    using Mode = FakeEverything::Mode;
    const HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    FakeEverything fake;
    // Long where an answer is expected, so that a busy machine does not fail; short only where running out of
    // time is the right outcome.
    const EverythingWait patient{5000, 5000}, noResults{5000, 400}, noTaking{300, 400};
    EverythingWait wait = patient;
    const auto ask = [&] { return askEverything({L"fou", L"!x"}, cancel, fake.name(), wait); };
    require(ask().state == State::notRunning, "no window, no Everything");

    for (const auto mode : {Mode::replies, Mode::repliesLater}) {
        fake.mode = mode;
        fake.start();
        const auto answer = ask();
        require(answer.state == State::used && answer.items.size() == 1 &&
            fullPath(answer.items.front()) == L"C:\\fake\\found.txt", "results from the window");
        require(ask().state == State::used, "a second query, with a new reply window");
        fake.stop();
        require(fake.searched == L"\"fou\" \"!x\"" && fake.fields == askedFields && fake.sort == sortByNewest,
            "what was asked");
    }
    fake.mode = Mode::replies;
    fake.dated = 0;
    fake.start();
    require(ask().state == State::used, "without indexed dates");
    fake.stop();
    require(fake.sort == sortByName, "sorted by name when the dates are not indexed");
    fake.dated = 1;

    const auto outcome = [&](Mode mode) {
        fake.mode = mode;
        fake.start();
        const auto state = ask().state;
        fake.stop();
        return state;
    };
    fake.minor = 3;
    fake.revision = 4;
    require(outcome(Mode::replies) == State::tooOld, "1.3 has another form of query");
    fake.minor = 4;
    fake.revision = 0;
    require(outcome(Mode::replies) == State::tooOld, "as has 1.4.0");
    fake.minor = 5;
    require(outcome(Mode::replies) == State::used, "1.5");
    fake.minor = 4;
    fake.revision = 1;
    fake.loaded = 0;
    require(outcome(Mode::replies) == State::loading, "the database is being loaded");
    fake.loaded = 1;
    require(outcome(Mode::refuses) == State::refused, "a query that is not taken");
    require(outcome(Mode::broken) == State::badReply, "results that cannot be read");
    wait = noResults;
    require(outcome(Mode::silent) == State::noReply, "no results in time");
    require(outcome(Mode::foreign) == State::badReply, "results sent by another program are not taken");
    require(outcome(Mode::otherNumber) == State::noReply, "results of another query are not taken");

    fake.mode = Mode::hung;
    fake.start();
    wait = noTaking;
    const auto before = GetTickCount64();
    require(ask().state == State::notResponding && GetTickCount64() - before < 3000, "a hung window is not waited on");
    fake.stop();

    fake.mode = Mode::silent;
    fake.start();
    SetEvent(cancel);
    require(askEverything({L"x"}, cancel, fake.name(), {5000, 60000}).state == State::cancelled, "a search given up");
    ResetEvent(cancel);
    std::thread later([&] {
        Sleep(200);
        SetEvent(cancel);
    });
    const auto waiting = GetTickCount64();
    const auto state = askEverything({L"x"}, cancel, fake.name(), {5000, 60000}).state;
    later.join();
    require(state == State::cancelled && GetTickCount64() - waiting < 5000, "given up while waiting for results");
    fake.stop();
    CloseHandle(cancel);
}

// Calls a member of an automation object by name. The arguments are given in their written order.
_variant_t call(IDispatch* object, const wchar_t* name, WORD kind, std::vector<_variant_t> arguments = {}) {
    DISPID id{};
    auto* text = const_cast<wchar_t*>(name);
    require(SUCCEEDED(object->GetIDsOfNames(IID_NULL, &text, 1, LOCALE_USER_DEFAULT, &id)), "a member of the recordset");
    std::reverse(arguments.begin(), arguments.end());
    DISPPARAMS parameters{arguments.data(), nullptr, static_cast<UINT>(arguments.size()), 0};
    DISPID value = DISPID_PROPERTYPUT;
    if (kind == DISPATCH_PROPERTYPUT) {
        parameters.rgdispidNamedArgs = &value;
        parameters.cNamedArgs = 1;
    }
    _variant_t result;
    require(SUCCEEDED(object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, kind, &parameters, &result, nullptr, nullptr)),
        "a call of the recordset");
    return result;
}

struct __declspec(uuid("00000283-0000-0010-8000-00AA006D2EA4")) RecordsetRowset : IDispatch {
    virtual HRESULT __stdcall get_Rowset(IUnknown** rowset) = 0;
};

// The OLE DB rows of a recordset of ADO that is filled here, with columns as windowsSearchSql names them.
void checkRows() {
    require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    {
        CLSID type{};
        ComPtr<IDispatch> recordset;
        require(SUCCEEDED(CLSIDFromProgID(L"ADODB.Recordset", &type)) &&
            SUCCEEDED(CoCreateInstance(type, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&recordset))), "ADO");
        call(recordset.Get(), L"CursorLocation", DISPATCH_PROPERTYPUT, {3L}); // A cursor in memory.
        const _variant_t fields = call(recordset.Get(), L"Fields", DISPATCH_PROPERTYGET);
        const struct {
            const wchar_t* name;
            long type, size;
        } columns[]{{L"url", 202, 2000}, {L"size", 21, 8}, {L"modified", 7, 8}, {L"attributes", 19, 4}};
        for (const auto& column : columns)
            call(fields.pdispVal, L"Append", DISPATCH_METHOD, {column.name, column.type, column.size, 0x20L});
        call(recordset.Get(), L"Open", DISPATCH_METHOD);
        const auto add = [&](std::initializer_list<std::pair<long, _variant_t>> values) {
            call(recordset.Get(), L"AddNew", DISPATCH_METHOD);
            for (const auto& [column, value] : values) {
                const _variant_t field = call(fields.pdispVal, L"Item", DISPATCH_PROPERTYGET, {column});
                call(field.pdispVal, L"Value", DISPATCH_PROPERTYPUT, {value});
            }
            call(recordset.Get(), L"Update", DISPATCH_METHOD);
        };
        const _variant_t date(46000.5, VT_DATE); // 2025-12-09 12:00.
        add({{0, L"file:C:/work/a.txt"}, {1, static_cast<unsigned long long>(5000000000ull)}, {2, date}, {3, 32L}});
        add({{0, L"file:C:/work/sub"}, {1, static_cast<unsigned long long>(0)}, {2, date}, {3, 16L}});
        add({{0, L"mapi://mail/1"}});
        add({{0, L"file:C:/work/bare"}});

        ComPtr<RecordsetRowset> source;
        ComPtr<IUnknown> unknown;
        ComPtr<IRowset> rows;
        require(SUCCEEDED(recordset.As(&source)) && SUCCEEDED(source->get_Rowset(&unknown)) &&
            SUCCEEDED(unknown.As(&rows)) && SUCCEEDED(rows->RestartPosition(DB_NULL_HCHAPTER)), "the rows of it");
        const HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const auto answer = readRows(rows.Get(), cancel);
        require(answer.state == IndexState::used && answer.items.size() == 3, "three rows are files");
        SYSTEMTIME utc{2025, 12, 0, 9, 12};
        FILETIME time{};
        require(SystemTimeToFileTime(&utc, &time) != 0, "the date of the rows");
        const auto modified = static_cast<unsigned long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
        require(answer.items[0] == Found{L"C:\\work", L"a.txt", false, 5000000000ull, modified}, "a file");
        require(answer.items[1] == Found{L"C:\\work", L"sub", true, std::nullopt, modified}, "a folder");
        require(answer.items[2] == Found{L"C:\\work", L"bare"}, "columns without a value");

        require(SUCCEEDED(rows->RestartPosition(DB_NULL_HCHAPTER)), "again");
        SetEvent(cancel);
        const auto cancelled = readRows(rows.Get(), cancel);
        require(cancelled.state == IndexState::cancelled && cancelled.items.empty(), "a search given up");

        // The query is the step that cannot be interrupted: it is not begun for a search already given up.
        int executed = 0;
        const auto execute = [&](ComPtr<IRowset>& result) {
            ++executed;
            result = rows;
            return S_OK;
        };
        require(SUCCEEDED(rows->RestartPosition(DB_NULL_HCHAPTER)), "once more");
        require(runQuery(cancel, execute).state == IndexState::cancelled && executed == 0,
            "no query for a search given up");
        ResetEvent(cancel);
        const auto ran = runQuery(cancel, execute);
        require(ran.state == IndexState::used && ran.items.size() == 3 && executed == 1, "otherwise it is run and read");
        require(runQuery(cancel, [](ComPtr<IRowset>&) { return E_FAIL; }).state == IndexState::failed &&
            runQuery(cancel, [](ComPtr<IRowset>&) { return S_OK; }).state == IndexState::failed, "a query without rows");
        CloseHandle(cancel);
    }
    CoUninitialize();
}

// Which way a press goes to the shell, with stand-ins for it: nothing is shown or opened. The files are real, as
// what is there decides too.
void checkPresses() {
    using Show = bool (*)(const std::wstring&);
    using Open = bool (*)(const std::wstring&, const std::wstring&);
    const ShellWays real;
    require(real.show.target<Show>() && *real.show.target<Show>() == &showInFolder &&
        real.byPath.target<Open>() && *real.byPath.target<Open>() == &openByPath &&
        real.itself.target<Open>() && *real.itself.target<Open>() == &openItself,
        "showing and opening are what their names say");
    require(folderOf(L"C:\\a\\b.txt") == L"C:\\a" && folderOf(L"C:\\b.txt") == L"C:\\" &&
        folderOf(L"\\\\server\\share\\b") == L"\\\\server\\share", "the folder an item is in");
    for (const wchar_t* name : {L"a.txt", L"a.tar.gz", L".conf", L"v1 beta.exe", L"data.xyz"})
        require(hasExtension(name), "a name with an extension");
    for (const wchar_t* name : {L"setup", L"a.b c", L"v1.2 beta", L"my tool"})
        require(!hasExtension(name), "a name the shell would complete into another");

    wchar_t temporary[MAX_PATH]{};
    require(GetTempPathW(MAX_PATH, temporary) != 0, "a place for files");
    const std::wstring root = std::wstring(temporary) + L"luardex-file-search-" + std::to_wstring(GetCurrentProcessId());
    require(CreateDirectoryW(root.c_str(), nullptr) != 0, "a folder of this run");
    const std::wstring files[]{root + L"\\tool.exe", root + L"\\my notes.txt", root + L"\\setup", root + L"\\a.b c"};
    const std::wstring folders[]{root + L"\\plain", root + L"\\v1.2"};
    for (const auto& file : files) { // Empty: nothing here is ever run.
        const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        require(handle != INVALID_HANDLE_VALUE, "a file of this run");
        CloseHandle(handle);
    }
    for (const auto& folder : folders) require(CreateDirectoryW(folder.c_str(), nullptr) != 0, "a folder in it");

    std::vector<std::wstring> asked;
    bool answer = true;
    const ShellWays shell{
        [&](const std::wstring& path) { asked.push_back(L"show " + path); return answer; },
        [&](const std::wstring& path, const std::wstring& folder) {
            asked.push_back(L"path " + path + L" in " + folder);
            return answer;
        },
        [&](const std::wstring& folder, const std::wstring& name) {
            asked.push_back(L"item " + name + L" in " + folder);
            return answer;
        }};
    const auto does = [&](bool open, const std::wstring& path, const std::wstring& expected) {
        asked.clear();
        return actOn(open, path, shell) && asked == std::vector<std::wstring>{expected};
    };
    for (const auto& file : files) require(does(false, file, L"show " + file), "showing only shows a file");
    for (const auto& folder : folders) require(does(false, folder, L"show " + folder), "and only shows a folder");
    for (const wchar_t* name : {L"tool.exe", L"my notes.txt"})
        require(does(true, root + L"\\" + name, L"path " + root + L"\\" + name + L" in " + root),
            "opening starts in the folder of the item");
    for (const wchar_t* name : {L"setup", L"a.b c", L"plain", L"v1.2"})
        require(does(true, root + L"\\" + name, L"item " + std::wstring(name) + L" in " + root),
            "a folder or a name without an extension is not handed over as a path");
    wchar_t windows[MAX_PATH]{};
    require(GetWindowsDirectoryW(windows, MAX_PATH) != 0, "a folder at the root of a drive");
    const std::wstring system = windows;
    require(does(true, system, L"item " + system.substr(3) + L" in " + system.substr(0, 3)), "a root keeps its slash");

    answer = false;
    require(!actOn(false, files[0], shell) && !actOn(true, files[0], shell) && !actOn(true, folders[0], shell),
        "a failure of the shell is passed on");
    answer = true;
    asked.clear();
    require(!actOn(true, root + L"\\gone.exe", shell) && !actOn(false, root + L"\\gone.exe", shell) && asked.empty(),
        "what is no longer there is not asked for");

    for (const auto& file : files) DeleteFileW(file.c_str());
    for (const auto& folder : folders) RemoveDirectoryW(folder.c_str());
    RemoveDirectoryW(root.c_str());
}

// Without a thread to open on, the next press is not told to wait for one that never began.
void checkNoThreadToOpen() {
    std::atomic<int> acted = 0, changes = 0;
    int tried = 0;
    bool none = true;
    Opener opener([&](bool, const std::wstring&) {
        ++acted;
        return true;
    }, [&] { ++changes; }, [&](std::function<void()> body) {
        ++tried;
        if (none) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        return std::thread(std::move(body));
    });
    const auto press = [&] {
        try {
            return opener.start(true, L"C:\\x.txt");
        } catch (...) {
            require(false, "a thread that cannot be made is not thrown at the one who pressed");
            return false;
        }
    };
    for (int attempt = 1; attempt <= 2; ++attempt) {
        require(!press() && tried == attempt && acted == 0, "nothing is done, and each press tries again");
        require(opener.wait(0ms), "and nothing is under way");
        require(opener.notice().starts_with(L"操作を始められませんでした"), "and why is said");
    }
    none = false;
    require(press() && opener.wait(5s) && acted == 1 && opener.notice().empty() && changes == 0,
        "it is done once there is a thread");
}

// A screen of the sample, with a search and an opening that do nothing but answer. What it draws is read by the
// host's own reader and laid out with sizes like the app's.
struct Desk : std::enable_shared_from_this<Desk> {
    std::mutex mutex;
    Answer answer;                                    // What the next search returns.
    std::vector<std::pair<bool, std::wstring>> acted; // Open or not, and the path.
    std::atomic<int> changes = 0, searches = 0;
    std::atomic<bool> holdSearch = false, holdAct = false, actFails = false;

    Searcher::Search search() {
        return [this, keep = shared_from_this()](const std::vector<std::wstring>&, HANDLE) {
            ++searches;
            until([this] { return !holdSearch.load(); });
            const std::lock_guard lock(mutex);
            return answer;
        };
    }
    Opener::Act act() {
        return [this, keep = shared_from_this()](bool open, const std::wstring& path) {
            APTTYPE apartment{};
            APTTYPEQUALIFIER qualifier{};
            require(CoGetApartmentType(&apartment, &qualifier) == S_OK &&
                (apartment == APTTYPE_STA || apartment == APTTYPE_MAINSTA),
                "the shell is asked from a thread of a single-threaded apartment");
            {
                const std::lock_guard lock(mutex);
                acted.emplace_back(open, path);
            }
            until([this] { return !holdAct.load(); });
            return !actFails.load();
        };
    }
    std::function<void()> changed() { return [this, keep = shared_from_this()] { ++changes; }; }
    size_t actCount() {
        const std::lock_guard lock(mutex);
        return acted.size();
    }
};

dx::ViewNode hostRead(const luardex::View& view) {
    std::wstring error;
    const auto result = view.result();
    auto read = dx::parsePluginView(result, error);
    require(read.has_value(), "the host takes the view");
    require(winrt::to_string(result.Stringify()).size() < luardex::wire::lineBytes - 4096, "the view fits in one line");
    return *read;
}
void walk(const dx::ViewNode& node, std::vector<const dx::ViewNode*>& all) {
    all.push_back(&node);
    for (const auto& child : node.children) walk(child, all);
}
std::vector<std::wstring> labelsOf(const dx::ViewNode& view) {
    std::vector<const dx::ViewNode*> all;
    walk(view, all);
    std::vector<std::wstring> labels;
    for (const auto* node : all)
        if (node->type == dx::ViewType::label) labels.push_back(node->text);
    return labels;
}
const dx::ViewNode* partOf(const dx::ViewNode& view, dx::ViewType type, std::wstring_view id = {}) {
    std::vector<const dx::ViewNode*> all;
    walk(view, all);
    for (const auto* node : all)
        if (node->type == type && (id.empty() || node->id == id)) return node;
    return nullptr;
}
bool says(const dx::ViewNode& view, std::wstring_view text) {
    const auto labels = labelsOf(view);
    return std::find(labels.begin(), labels.end(), text) != labels.end();
}
int laidOut(const dx::ViewNode& view, int width) {
    dx::ViewMetrics sizes;
    sizes.control = 34;
    sizes.slider = 30;
    sizes.cell = 26;
    sizes.measure = [](const dx::ViewNode& node, int width) {
        const int across = static_cast<int>(node.text.size()) * 13;
        if (node.type == dx::ViewType::button) return SIZE{across + 28 + (node.glyph ? 24 : 0), 34};
        return SIZE{std::min(across, width), 18 * std::max(1, (across + width - 1) / std::max(1, width))};
    };
    return dx::layoutPluginView(view, width, sizes).height;
}

luardex::Input typedInput(std::wstring text, bool committed = false) {
    luardex::Input input;
    input.id = L"q";
    input.text = std::move(text);
    input.committed = committed;
    return input;
}
luardex::Input pressed(std::wstring_view id, std::wstring_view item = {}) {
    luardex::Input input;
    input.id = id;
    input.item = item;
    return input;
}
Answer everythingFound(size_t count) {
    Answer answer;
    answer.everything = EverythingState::used;
    for (size_t i = 0; i < count; ++i)
        answer.items.push_back({L"C:\\work", L"item" + std::to_wstring(i), i == 1, 10, 133000000000000000ull});
    return answer;
}
// Uses a part and waits until the search it began, if it did, has answered.
void ask(Screen& screen, std::wstring text, bool committed = false) {
    screen.use(typedInput(std::move(text), committed));
    require(until([&] { return !screen.searching(); }), "the search answers");
}

void checkScreen() {
    using dx::ViewType;
    {
        const auto held = std::make_shared<Desk>(); // Shared, as threads of the sample may outlive the Screen.
        Desk& desk = *held;
        Screen screen(desk.search(), desk.act(), desk.changed());
        auto view = hostRead(screen.draw());
        const auto* field = partOf(view, ViewType::field, L"q");
        require(field && field->live && field->typed.empty() && says(view, L"ファイル名の一部を入力してください"),
            "an untouched screen asks for a name");
        require(!partOf(view, ViewType::list) && !partOf(view, ViewType::button), "and has nothing to choose");
        require(screen.use(pressed(L"show")) == Redraw::none && screen.use(pressed(L"found", L"g1-0")) == Redraw::none &&
            screen.use(pressed(L"other")) == Redraw::none, "parts that are not there do nothing");

        desk.answer = everythingFound(3);
        desk.holdSearch = true;
        require(screen.use(typedInput(L"item ")) == Redraw::later, "a search has begun and nothing new to draw");
        view = hostRead(screen.draw());
        require(says(view, L"検索中") && partOf(view, ViewType::field)->typed == L"item " &&
            !partOf(view, ViewType::list), "under way, with the text as it was typed");
        desk.holdSearch = false;
        require(until([&] { return desk.changes == 1; }), "the answer asks for a redraw");

        view = hostRead(screen.draw());
        const auto* list = partOf(view, ViewType::list, L"found");
        require(says(view, L"Everything で検索") && labelsOf(view).size() == 1, "which way was used, and no more");
        require(list && list->entries.size() == 3 && list->text == L"3 件" && list->selected.empty(), "the results");
        require(list->entries[0].title == L"item0" && list->entries[0].detail.starts_with(L"C:\\work") &&
            list->entries[0].glyph == L'\uE7C3' && list->entries[1].glyph == L'\uE8B7', "a file and a folder");
        require(partOf(view, ViewType::button, L"show")->disabled && partOf(view, ViewType::button, L"open")->disabled,
            "nothing is chosen yet");
        require(partOf(view, ViewType::button, L"show")->text == L"フォルダーで表示" &&
            view.children[2].children.front().id == L"show", "showing comes first");
        require(screen.use(pressed(L"open")) == Redraw::none && !desk.actCount(), "nothing chosen, nothing opened");

        const auto second = list->entries[1].id;
        require(screen.use(pressed(L"found", second)) == Redraw::now, "a row is chosen");
        view = hostRead(screen.draw());
        require(partOf(view, ViewType::list)->selected == second && !partOf(view, ViewType::button, L"show")->disabled &&
            !partOf(view, ViewType::button, L"open")->disabled, "and the buttons work");
        require(!desk.actCount(), "choosing a row opens nothing");
        require(screen.use(pressed(L"show")) == Redraw::now && screen.opener().wait(5s), "show");
        require(screen.use(pressed(L"open")) == Redraw::now && screen.opener().wait(5s), "open");
        {
            const std::lock_guard lock(desk.mutex);
            require(desk.acted == std::vector<std::pair<bool, std::wstring>>{{false, L"C:\\work\\item1"},
                {true, L"C:\\work\\item1"}}, "the chosen row, shown and then opened");
        }
        require(desk.changes == 1 && screen.opener().notice().empty(), "nothing to say when it worked");

        desk.actFails = true;
        screen.use(pressed(L"show"));
        require(until([&] { return desk.changes == 2; }), "a failure asks for a redraw");
        require(says(hostRead(screen.draw()), L"フォルダーで表示できませんでした"), "and is said");
        screen.use(pressed(L"found", second));
        require(!says(hostRead(screen.draw()), L"フォルダーで表示できませんでした"), "until something else is done");
        screen.use(pressed(L"open"));
        require(until([&] { return desk.changes == 3; }), "another failure");
        require(says(hostRead(screen.draw()), L"開けませんでした"), "of opening");
        desk.actFails = false;

        desk.holdAct = true;
        const size_t before = desk.actCount();
        screen.use(pressed(L"show"));
        require(until([&] { return desk.actCount() == before + 1; }), "under way");
        require(screen.use(pressed(L"open")) == Redraw::now && desk.actCount() == before + 1, "one at a time");
        require(says(hostRead(screen.draw()), L"前の操作の終わりを待っています"), "said when pressed again");
        desk.holdAct = false;
        require(until([&] { return desk.changes == 4; }), "the notice goes away");
        require(!says(hostRead(screen.draw()), L"前の操作の終わりを待っています") && desk.actCount() == before + 1,
            "and the passed-over press is not run later");

        require(screen.use(typedInput(L"item")) == Redraw::now && desk.searches == 1, "the same words search no more");
        require(screen.use(typedInput(L"a\nb")) == Redraw::none &&
            partOf(hostRead(screen.draw()), ViewType::field)->typed == L"item", "no such text comes from a field");
        ask(screen, L"item", true);
        require(until([&] { return desk.searches == 2 && desk.changes == 5; }), "Enter searches again");
        view = hostRead(screen.draw());
        require(partOf(view, ViewType::list)->selected.empty() && partOf(view, ViewType::button, L"open")->disabled,
            "a newer list has nothing chosen");
        const size_t done = desk.actCount();
        require(screen.use(pressed(L"open")) == Redraw::none && screen.use(pressed(L"found", second)) == Redraw::none &&
            desk.actCount() == done, "a row of the older list opens nothing");

        require(screen.use(typedInput(L"a|b")) == Redraw::now, "what cannot match is drawn at once");
        view = hostRead(screen.draw());
        require(says(view, L"ファイル名に使えない文字（\\ / : * ? \" < > |）が含まれています") &&
            !partOf(view, ViewType::list), "and says why");

        // The next search waits for one that does not return.
        desk.holdSearch = true;
        screen.use(typedInput(L"one"));
        require(until([&] { return desk.searches == 3; }), "under way");
        screen.use(typedInput(L"two"));
        require(says(hostRead(screen.draw()), L"前の検索の終わりを待っています"), "the wait is said");
        desk.holdSearch = false;
        require(until([&] { return !screen.searching(); }), "both return");
    }
    // A widget holds what fits in its room, six rows at most; the panel all of them.
    {
        const auto held = std::make_shared<Desk>(); // Shared, as threads of the sample may outlive the Screen.
        Desk& desk = *held;
        Screen screen(desk.search(), desk.act(), desk.changed());
        desk.answer = everythingFound(10);
        ask(screen, L"item");
        require(partOf(hostRead(screen.draw()), ViewType::list)->entries.size() == 10, "the panel");
        const auto rows = [&](int width, int height) {
            const auto view = hostRead(screen.draw(luardex::Size{width, height}));
            const auto* list = partOf(view, ViewType::list);
            return list ? list->entries.size() : 0;
        };
        require(rows(292, 332) == 4 && rows(292, 452) == 6 && rows(292, 2000) == 6 && rows(292, 200) == 1,
            "rows by the room");
        require(partOf(hostRead(screen.draw(luardex::Size{292, 332})), ViewType::list)->text == L"10 件のうち 4 件",
            "how many are not in the widget is said");
        auto view = hostRead(screen.draw(luardex::Size{292, 120}));
        require(!partOf(view, ViewType::list) && !partOf(view, ViewType::button) &&
            says(view, L"一覧を出すにはウィジェットを大きくしてください"), "too small for a list");

        const auto third = partOf(hostRead(screen.draw()), ViewType::list)->entries[2].id;
        screen.use(pressed(L"found", third));
        view = hostRead(screen.draw(luardex::Size{292, 332}));
        require(partOf(view, ViewType::list)->selected == third && !partOf(view, ViewType::button, L"open")->disabled,
            "a chosen row in sight");
        view = hostRead(screen.draw(luardex::Size{292, 240}));
        require(partOf(view, ViewType::list)->entries.size() == 2 && partOf(view, ViewType::list)->selected.empty() &&
            partOf(view, ViewType::button, L"open")->disabled, "a row no longer in sight cannot be opened");

        // With room to spare below, whatever is said above the list: a reason, and a failure to show.
        for (const size_t found : {1u, 6u, 50u})
            for (const int said : {0, 1, 2}) {
                desk.answer = everythingFound(found);
                if (said) {
                    desk.answer.everything = EverythingState::denied;
                    desk.answer.index = IndexState::used;
                }
                ask(screen, L"item", true);
                if (said == 2) {
                    desk.actFails = true;
                    screen.use(pressed(L"found", partOf(hostRead(screen.draw()), ViewType::list)->entries[0].id));
                    screen.use(pressed(L"show"));
                    require(screen.opener().wait(5s) && says(hostRead(screen.draw()), L"フォルダーで表示できませんでした"),
                        "a failure on screen");
                }
                for (const int width : {92, 200, 292, 452})
                    for (int height = 220; height <= 452; height += 3) { // Through every number of rows.
                        view = hostRead(screen.draw(luardex::Size{width, height}));
                        if (partOf(view, ViewType::list))
                            require(laidOut(view, width) <= height - 8, "the list ends above the bottom");
                    }
            }
    }
    // Every way the two searches can end.
    {
        const auto held = std::make_shared<Desk>(); // Shared, as threads of the sample may outlive the Screen.
        Desk& desk = *held;
        Screen screen(desk.search(), desk.act(), desk.changed());
        const EverythingState first[]{EverythingState::used, EverythingState::notRunning,
            EverythingState::notResponding, EverythingState::denied, EverythingState::tooOld, EverythingState::loading,
            EverythingState::refused, EverythingState::noReply, EverythingState::badReply, EverythingState::cancelled};
        const IndexState second[]{IndexState::used, IndexState::stopped, IndexState::failed, IndexState::cancelled,
            IndexState::notAsked};
        for (const auto everything : first)
            for (const auto index : second)
                for (const size_t found : {0u, 50u}) {
                    Answer answer = everythingFound(found);
                    answer.everything = everything;
                    answer.index = index;
                    for (auto& item : answer.items) {
                        item.folder = L"C:\\" + std::wstring(200, L'\u3042');
                        item.name = std::wstring(200, L'\u3044');
                    }
                    desk.answer = answer;
                    ask(screen, L"x", true);
                    const auto view = hostRead(screen.draw());
                    hostRead(screen.draw(luardex::Size{292, 332}));
                    const bool available = answer.fromEverything() || answer.fromIndex();
                    require(says(view, sourceText(answer)), "which way, or that there is none");
                    require(everythingReason(everything).empty() || says(view, everythingReason(everything)),
                        "why not Everything");
                    require(indexReason(index).empty() || says(view, indexReason(index)), "why not the index");
                    require(says(view, unavailableAdvice()) != available, "what can be done when there is neither");
                    require(says(view, L"該当するファイルやフォルダーはありません") == (available && !found),
                        "an empty list is said to be one");
                    if (found)
                        require(partOf(view, ViewType::list)->entries.size() == 50 &&
                            partOf(view, ViewType::list)->text == L"50 件まで表示", "fifty, and there may be more");
                }
    }
    // While other words are searched for, the list is still that of the earlier ones: nothing of it is opened.
    {
        const auto held = std::make_shared<Desk>();
        Desk& desk = *held;
        Screen screen(desk.search(), desk.act(), desk.changed());
        desk.answer = everythingFound(3);
        ask(screen, L"item");
        const auto row = partOf(hostRead(screen.draw()), ViewType::list)->entries[0].id;
        screen.use(pressed(L"found", row));
        desk.holdSearch = true;
        screen.use(typedInput(L"other"));
        for (const auto& view : {hostRead(screen.draw()), hostRead(screen.draw(luardex::Size{292, 332}))})
            require(partOf(view, ViewType::list) && partOf(view, ViewType::button, L"show")->disabled &&
                partOf(view, ViewType::button, L"open")->disabled, "the buttons are off until the answer arrives");
        // A widget may not have been drawn again yet, so a press can still come. It is answered with a redraw.
        const auto opened = screen.use(pressed(L"open")), shownThere = screen.use(pressed(L"show"));
        require(screen.opener().wait(5s) && !desk.actCount(), "and a press opens nothing");
        require(opened == Redraw::now && shownThere == Redraw::now, "and the screen is brought up to date");
        desk.holdSearch = false;
        require(until([&] { return !screen.searching(); }), "the answer arrives");
        screen.use(pressed(L"found", partOf(hostRead(screen.draw()), ViewType::list)->entries[0].id));
        require(!partOf(hostRead(screen.draw()), ViewType::button, L"open")->disabled &&
            screen.use(pressed(L"open")) == Redraw::now && screen.opener().wait(5s) && desk.actCount() == 1,
            "a row of the new list is opened");
    }
    // The two screens of the plugin, and when the host is told.
    {
        const auto held = std::make_shared<Desk>();
        Desk& desk = *held;
        std::atomic<int> redrawn = 0, started = 0, stopped = 0;
        Screens screens(desk.search(), desk.act(), desk.changed(),
            {[&] { ++redrawn; }, [&] { ++started; }, [&] { ++stopped; }});
        const auto onWidget = [](luardex::Input input) {
            input.widget = L"search";
            return input;
        };
        const auto onPanel = [](luardex::Input input) {
            input.panel = L"search";
            return input;
        };
        const luardex::Size room{292, 332};
        const auto typed = [](const dx::ViewNode& view) { return partOf(view, ViewType::field)->typed; };

        desk.answer = everythingFound(2);
        desk.holdSearch = true;
        screens.use(onWidget(typedInput(L"item")));
        require(started == 1 && redrawn == 0, "a search begun on the widget is not drawn at once");
        require(says(hostRead(screens.widget(room)), L"検索中") && stopped == 0, "late redraws go on while it searches");
        require(typed(hostRead(screens.panel())).empty(), "the panel has its own words");
        desk.holdSearch = false;
        require(until([&] { return desk.changes == 1; }), "the answer asks for a redraw");
        require(partOf(hostRead(screens.widget(room)), ViewType::list) && stopped == 1,
            "they end with the draw that shows the answer");
        screens.widgetShown(true);
        require(stopped == 1, "coming on screen ends nothing");
        screens.widgetShown(false);
        require(stopped == 2, "leaving the screen ends them");

        screens.use(onWidget(typedInput(L"a|b")));
        require(redrawn == 1 && started == 1, "what needs no search is drawn at once");
        desk.holdSearch = true;
        screens.use(onPanel(typedInput(L"words")));
        require(redrawn == 2 && started == 1, "the panel is drawn as its search begins");
        require(typed(hostRead(screens.panel())) == L"words" && typed(hostRead(screens.widget(room))) == L"a|b",
            "each screen keeps its own");
        screens.use(onPanel(pressed(L"show")));
        require(redrawn == 2 && !desk.actCount(), "a part that does nothing asks for nothing");
        desk.holdSearch = false;
        require(until([&] { return desk.changes == 2; }), "answered");
    }
}
}

int main(int argc, char** argv) {
    const std::string_view part = argc > 1 ? argv[1] : "";
    if (part == "logic") {
        checkQuery();
        checkRequest();
        checkReply();
        checkResults();
        checkUrls();
        checkChoice();
        checkSearcher();
        checkEnterWhileSearching();
        checkNoThread();
        checkUnstoppable();
        checkProcessEnds();
        checkPresses();
        checkNoThreadToOpen();
        checkScreen();
    } else if (part == "end-while-searching") {
        return endWhileSearching();
    } else if (part == "backends") {
        checkEverythingClient();
        checkRows();
    } else {
        std::fprintf(stderr, "logic or backends\n");
        return 2;
    }
    std::puts("passed");
    return 0;
}
