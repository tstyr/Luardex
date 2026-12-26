// The notes, to-do and GitHub samples: what they keep, what they draw, and when GitHub would be asked. No window and
// no communication: the answers of GitHub are made here, and so is the time.
//   DeskSampleScenario notes|todo|github <folder to work in>
//   DeskSampleScenario github-end <folder>      the process ends while a request has not returned
//   DeskSampleScenario notes-end|todo-end <folder> <program>   the sample program ends with something unsaved
#include "../samples/plugins/github/view.h"
#include "../samples/plugins/github/watch.h"
#include "../samples/plugins/notes/notes.h"
#include "../samples/plugins/todo/todo.h"
#include "plugins/plugin_view.h"

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {
namespace fs = std::filesystem;
using winrt::Windows::Data::Json::JsonObject;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

fs::path fresh(const fs::path& root, const wchar_t* name) {
    const auto folder = root / name;
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder;
}
void put(const fs::path& file, std::string_view bytes) {
    fs::create_directories(file.parent_path());
    const HANDLE out = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    require(out != INVALID_HANDLE_VALUE && WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr),
        "a file of the test is written");
    CloseHandle(out);
}
std::string bytesOf(const fs::path& file) {
    const HANDLE in = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (in == INVALID_HANDLE_VALUE) return {};
    std::string bytes(512 * 1024, '\0');
    DWORD read = 0;
    require(ReadFile(in, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) != 0, "a file is read");
    CloseHandle(in);
    bytes.resize(read);
    return bytes;
}
// The files a sample moved out of the way.
std::vector<fs::path> setAsideIn(const fs::path& folder) {
    std::vector<fs::path> found;
    for (const auto& entry : fs::directory_iterator(folder))
        if (entry.path().filename().native().find(L".broken-") != std::wstring::npos) found.push_back(entry.path());
    return found;
}
// Holds a file as another program would.
struct Held {
    HANDLE file;
    Held(const fs::path& path, DWORD share)
        : file(CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {
        require(file != INVALID_HANDLE_VALUE, "a file is held");
    }
    ~Held() { release(); }
    void release() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
};

// A sample program by itself, spoken to as the host speaks to it.
class Program {
public:
    explicit Program(const fs::path& program) {
        SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE in{}, out{};
        require(CreatePipe(&in, &input_, &inherited, 0) && CreatePipe(&output_, &out, &inherited, 0) &&
            SetHandleInformation(input_, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(output_, HANDLE_FLAG_INHERIT, 0),
            "pipes are made");
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = in;
        startup.hStdOutput = startup.hStdError = out;
        std::wstring command = L"\"" + program.native() + L"\"";
        PROCESS_INFORMATION started{};
        require(CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
            &startup, &started), "the sample starts");
        CloseHandle(started.hThread);
        CloseHandle(in);
        CloseHandle(out);
        process_ = started.hProcess;
    }
    ~Program() {
        TerminateProcess(process_, 1); // Nothing once it has ended.
        CloseHandle(process_);
        close();
        CloseHandle(output_);
    }
    void tell(std::string line) {
        line += '\n';
        DWORD written = 0;
        require(WriteFile(input_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) != 0, "a line is sent");
    }
    // Sends a request and gives its answer, past whatever else the program says before it.
    std::wstring ask(int id, const std::string& method, const std::string& params) {
        tell(R"({"jsonrpc":"2.0","id":)" + std::to_string(id) + R"(,"method":")" + method + R"(","params":)" + params + "}");
        for (;;) {
            std::string line;
            char byte = 0;
            DWORD read = 0;
            while (ReadFile(output_, &byte, 1, &read, nullptr) && read && byte != '\n') line += byte;
            require(read && byte == '\n', "the sample answers");
            const std::wstring text(winrt::to_hstring(line));
            if (JsonObject::Parse(text).GetNamedNumber(L"id", -1) == id) return text;
        }
    }
    // The exit code, after the input is closed.
    DWORD end() {
        close();
        require(WaitForSingleObject(process_, 10000) == WAIT_OBJECT_0, "the sample ends");
        DWORD code = 0;
        require(GetExitCodeProcess(process_, &code) != 0, "it has an exit code");
        return code;
    }

private:
    void close() {
        if (input_) CloseHandle(input_);
        input_ = nullptr;
    }
    HANDLE process_{}, input_{}, output_{};
};

// What could not be saved is tried once more when the sample ends, and it ends cleanly, whether it was told to
// leave or its input was closed.
void checkEnd(const fs::path& root, const fs::path& built, bool todo) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); // Inherited: a fault of the sample shows no dialog.
    const std::string widget = todo ? "list" : "note", field = todo ? "list.add" : "note.1";
    // The last one as a host that gives a folder: there the file lies in that folder.
    for (const auto& [told, given] : {std::pair{true, false}, std::pair{false, false}, std::pair{true, true}}) {
        const auto folder = fresh(root, given ? L"given" : told ? L"told" : L"closed");
        const auto program = folder / built.filename();
        fs::copy_file(built, program);
        const auto file = folder / (given ? L"its own" : L"data") / (todo ? L"list.json" : L"note.json");
        const auto beside = fs::path(file) += L".tmp";
        put(beside, "");

        Program sample(program);
        JsonObject hello = JsonObject::Parse(LR"({"apiVersion":0,"hostVersion":"0.1.0","features":["widget-size"]})");
        hello.SetNamedValue(L"id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(
            todo ? L"io.github.luardex.todo" : L"io.github.luardex.notes"));
        if (given) hello.SetNamedValue(L"dataFolder",
            winrt::Windows::Data::Json::JsonValue::CreateStringValue(file.parent_path().native()));
        sample.ask(1, "initialize", winrt::to_string(hello.Stringify()));
        const std::string render = R"({"target":"widget","widget":")" + widget + R"(","settings":{}})";
        sample.ask(2, "render", render);
        {
            Held held(beside, 0);
            sample.tell(R"({"jsonrpc":"2.0","method":"action","params":{"widget":")" + widget + R"(","id":")" + field +
                R"(","text":"kept at the end","committed":true}})");
            require(sample.ask(3, "render", render).find(L"保存できませんでした") != std::wstring::npos,
                "a save that failed is said");
        }
        require(!fs::exists(file), "nothing is saved while the file beside it is held");
        if (told) sample.tell(R"({"jsonrpc":"2.0","method":"shutdown","params":{}})");
        const DWORD code = sample.end();
        if (code) std::fprintf(stderr, "%s: exit code 0x%08lX\n", told ? "told to leave" : "input closed", code);
        require(code == 0, "it ends cleanly");
        require(bytesOf(file).find("kept at the end") != std::string::npos, "what could not be saved is kept");
        require(!given || !fs::exists(folder / L"data"), "nothing beside the program when a folder is given");
    }
}

// As the host reads a view; it has to take it, and it has to fit in one line.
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
std::vector<const dx::ViewNode*> nodes(const dx::ViewNode& view) {
    std::vector<const dx::ViewNode*> all;
    walk(view, all);
    return all;
}
const dx::ViewNode* part(const dx::ViewNode& view, std::wstring_view id) {
    for (const auto* node : nodes(view))
        if (node->id == id) return node;
    return nullptr;
}
size_t countOf(const dx::ViewNode& view, dx::ViewType type) {
    size_t count = 0;
    for (const auto* node : nodes(view)) count += node->type == type;
    return count;
}
bool says(const dx::ViewNode& view, std::wstring_view words) {
    for (const auto* node : nodes(view))
        if (node->type != dx::ViewType::field && node->text.find(words) != std::wstring::npos) return true;
    return false;
}
int textWidth(std::wstring_view text) { return gh::widthOf(text); }
// The parts of a widget laid out as the host does at 96 dpi: nothing below the room, and no button narrower than
// its words.
void fits(const dx::ViewNode& view, luardex::Size room, const char* what) {
    dx::ViewMetrics sizes;
    sizes.control = 34;
    sizes.slider = 30;
    sizes.cell = 26;
    sizes.caption = 20;
    sizes.measure = [](const dx::ViewNode& node, int width) {
        const int across = textWidth(node.text);
        if (node.type == dx::ViewType::button) return SIZE{across + 28, 34};
        if (node.type == dx::ViewType::toggle) return SIZE{across + 60, 34};
        if (node.type == dx::ViewType::badge) return SIZE{across + 16, 22};
        return SIZE{std::min(across, width), 18 * std::max(1, (across + width - 1) / std::max(1, width))};
    };
    const auto layout = dx::layoutPluginView(view, room.width, sizes);
    require(layout.height <= room.height, what);
    for (const auto& placed : layout.parts) {
        if (placed.node->type == dx::ViewType::button)
            require(placed.box.right - placed.box.left >= textWidth(placed.node->text) + 28, "a button is not cut");
        if (placed.node->type == dx::ViewType::field)
            require(placed.box.right - placed.box.left >= 80, "a field is wide enough to type in");
    }
}

luardex::Input typed(std::wstring id, std::wstring text, std::wstring widget = {}, bool committed = false) {
    luardex::Input input;
    input.id = std::move(id);
    input.text = std::move(text);
    input.committed = committed;
    if (widget.empty()) input.panel = L"any";
    else input.widget = std::move(widget);
    return input;
}
luardex::Input pressed(std::wstring id, std::wstring widget = {}, std::wstring item = {}) {
    luardex::Input input;
    input.id = std::move(id);
    input.item = std::move(item);
    if (widget.empty()) input.panel = L"any";
    else input.widget = std::move(widget);
    return input;
}
luardex::Input switched(std::wstring id, bool on, std::wstring widget = {}) {
    auto input = pressed(std::move(id), std::move(widget));
    input.on = on;
    return input;
}

void checkPlace() {
    require(kept::dataFolder(L"C:\\p\\Data\\plugins\\notes\\a.exe", L"io.x.notes") == L"C:\\p\\Data\\plugin-data\\io.x.notes",
        "an installed plugin keeps its files in the profile, outside its own folder");
    require(kept::dataFolder(L"C:\\p\\Data.Dev\\Plugins\\n\\a.exe", L"io.x.notes") ==
        L"C:\\p\\Data.Dev\\plugin-data\\io.x.notes", "each profile has its own, whatever the case of the folder");
    require(kept::dataFolder(L"C:\\build\\notes\\Release\\a.exe", L"io.x.notes") == L"C:\\build\\notes\\Release\\data",
        "anywhere else they stay beside the program");
    require(!kept::programPath().empty(), "the program knows where it is");
}

void checkFile(const fs::path& root) {
    const auto folder = fresh(root, L"file");
    std::wstring value;
    const auto take = [&](const JsonObject& content) {
        value = content.GetNamedString(L"value");
        return true;
    };
    const auto holding = [](const wchar_t* text) {
        JsonObject content;
        content.SetNamedValue(L"value", winrt::Windows::Data::Json::JsonValue::CreateStringValue(text));
        return content;
    };
    kept::File file(folder / L"inner", L"one", 256);
    require(file.load(take) == kept::Load::empty, "no file is an empty start");
    require(file.save(holding(L"first")) && file.load(take) == kept::Load::loaded && value == L"first",
        "what was saved is read, in a folder made for it");
    require(!fs::exists(file.temporary()), "nothing is left beside it");

    // A save that stopped on the way leaves a part of a file beside the old one.
    put(file.temporary(), "{\"value\":\"ha");
    require(file.load(take) == kept::Load::loaded && value == L"first", "the old content is still there");
    require(file.save(holding(L"second")) && !fs::exists(file.temporary()) && file.load(take) == kept::Load::loaded &&
        value == L"second", "the next save replaces both");
    {
        Held held(file.path(), FILE_SHARE_READ); // Cannot be replaced while it is held like this.
        require(!file.save(holding(L"third")), "a save that cannot replace the file says so");
        require(file.load(take) == kept::Load::loaded && value == L"second", "and leaves what was there");
    }
    require(!file.save(holding(std::wstring(300, L'x').c_str())), "more than the limit is not written");

    const auto aside = [&](std::string_view bytes, const char* what) {
        const auto before = setAsideIn(folder / L"inner").size();
        put(file.path(), bytes);
        value = L"untouched";
        require(file.load(take) == kept::Load::setAside, what);
        const auto kept = folder / L"inner" / file.asideName();
        require(setAsideIn(folder / L"inner").size() == before + 1 && bytesOf(kept) == bytes && !fs::exists(file.path()) &&
            value == L"untouched", "it has another name and every byte of it, and nothing was taken");
    };
    aside("{\"value\":\"cut", "a file cut short is set aside");
    aside("", "an empty one");
    aside("[1,2]", "one of another shape");
    aside("{\"value\":5}", "one with a value of another kind");
    aside("{\"value\":\"\xC3\x28\"}", "one that is not UTF-8");
    aside("{\"value\":\"a\",\"x\":" + std::string(40, '[') + std::string(40, ']') + "}", "one nested too deeply");
    aside("{\"value\":\"" + std::string(300, 'a') + "\"}", "one that is too large");
    require(setAsideIn(folder / L"inner").size() == 7, "none of them was written over by a later one");
    put(file.path(), "\xEF\xBB\xBF{\"value\":\"bom\"}");
    require(file.load(take) == kept::Load::loaded && value == L"bom", "a mark of UTF-8 at the start is taken");
    {
        put(file.path(), "{\"value\":\"busy\"}");
        Held held(file.path(), 0);
        require(file.load(take) == kept::Load::unavailable && fs::exists(file.path()),
            "a file another program holds is neither taken nor moved");
    }
    require(kept::line(L"a\tb\nc\x7F") == L"a b c ", "control characters become spaces");
    require(kept::line(std::wstring(127, L'a') + L"\xD83D\xDE00").size() == 127, "no half of a pair at the end");
}

void checkNotes(const fs::path& root) {
    const auto folder = fresh(root, L"notes");
    {
        notes::Notes memo(folder);
        auto view = hostRead(memo.widget(L"note", {252, 248}));
        require(countOf(view, dx::ViewType::field) == 4, "as many lines as the room holds");
        const auto* first = part(view, L"note.0");
        require(first && first->live && first->typed.empty() && first->text == L"メモ", "the first line, sent as typed");
        require(!fs::exists(folder / L"note.json"), "looking writes nothing");

        require(memo.use(typed(L"note.0", L"milk", L"note")) && memo.use(typed(L"note.2", L"  eggs  ", L"note")),
            "typing is drawn again");
        require(bytesOf(folder / L"note.json").find("milk") != std::string::npos, "and is saved at once");
        require(!memo.use(typed(L"note.0", L"milk", L"note", true)), "Enter on a saved line changes nothing");
        view = hostRead(memo.widget(L"note", {252, 248}));
        require(part(view, L"note.0")->typed == L"milk" && part(view, L"note.2")->typed == L"  eggs  ",
            "the text goes back exactly as it was typed");

        // One model: the panel and the widget see and keep each other's lines.
        view = hostRead(memo.panel());
        require(countOf(view, dx::ViewType::field) == 24 && part(view, L"note.0")->typed == L"milk", "the panel has all");
        require(memo.use(typed(L"note.5", L"from the panel")) && memo.use(typed(L"note.1", L"from the widget", L"note")),
            "written on both");
        view = hostRead(memo.panel());
        require(part(view, L"note.5")->typed == L"from the panel" && part(view, L"note.1")->typed == L"from the widget",
            "neither lost the other");
        view = hostRead(memo.widget(L"note", {252, 248}));
        require(countOf(view, dx::ViewType::field) <= 4 && says(view, L"ほかに 1 行"), "what is not in sight is counted");

        // Each widget has its own sheet.
        require(part(hostRead(memo.widget(L"note2", {252, 248})), L"note2.0")->typed.empty(), "the second sheet is empty");
        require(memo.use(typed(L"note2.0", L"other sheet", L"note2")), "written there");
        require(part(hostRead(memo.widget(L"note", {252, 248})), L"note.0")->typed == L"milk" &&
            bytesOf(folder / L"note.json").find("other sheet") == std::string::npos &&
            bytesOf(folder / L"note2.json").find("milk") == std::string::npos, "and each has its own file");
        require(!memo.use(typed(L"note.0", L"wrong", L"note2")), "a widget writes on its own sheet only");
        for (const auto* id : {L"note.12", L"note.01", L"note.", L"note", L"other.0", L"..\\x.0"})
            require(!memo.use(typed(id, L"wrong")), "a part that is not there does nothing");
        require(countOf(hostRead(memo.widget(L"other", {252, 248})), dx::ViewType::field) == 0, "nor an unknown widget");

        require(memo.use(typed(L"note.3", std::wstring(200, L'x') + L"\t", L"note")), "a long line");
        require(part(hostRead(memo.panel()), L"note.3")->typed == std::wstring(128, L'x'), "is cut to what a field holds");
        require(memo.use(typed(L"note.3", L"", L"note")) && part(hostRead(memo.panel()), L"note.3")->typed.empty(),
            "a line can be emptied");
    }
    {
        notes::Notes memo(folder); // As after a restart.
        const auto view = hostRead(memo.panel());
        require(part(view, L"note.0")->typed == L"milk" && part(view, L"note.2")->typed == L"  eggs  " &&
            part(view, L"note2.0")->typed == L"other sheet", "read again");
        for (const int width : {92, 120, 252, 332, 452})
            for (int height = 20; height <= 452; ++height)
                fits(hostRead(memo.widget(L"note", {width, height})), {width, height}, "a sheet stays in its widget");
        require(countOf(hostRead(memo.widget(L"note", {92, 20})), dx::ViewType::field) == 0, "no field where none fits");
        require(countOf(hostRead(memo.widget(L"note", {92, 54})), dx::ViewType::field) == 1,
            "one line before the words about the others");
    }
    // Content that is not what was written here keeps its bytes under another name.
    const auto lines = [](size_t count, const std::string& each) {
        std::string json = "{\"version\":1,\"lines\":[";
        for (size_t at = 0; at < count; ++at) json += (at ? "," : "") + ("\"" + each + "\"");
        return json + "]}";
    };
    for (const auto& bad : {lines(13, "a"), lines(1, std::string(129, 'a')), lines(1, "a\\tb"),
             std::string("{\"version\":2,\"lines\":[]}"), std::string("{\"version\":1,\"lines\":[1]}"),
             std::string("{\"version\":1,\"lines\":[\"cut")}) {
        const auto one = fresh(root, L"notes-bad");
        put(one / L"note.json", bad);
        notes::Notes memo(one);
        const auto view = hostRead(memo.widget(L"note", {252, 248}));
        require(part(view, L"note.0")->typed.empty() && says(view, L"壊れたファイル"), "set aside and said");
        require(setAsideIn(one).size() == 1 && bytesOf(setAsideIn(one)[0]) == bad, "with every byte");
        for (int height = 20; height <= 452; ++height)
            fits(hostRead(memo.widget(L"note", {92, height})), {92, height}, "with the notice as well");
        require(memo.use(typed(L"note.0", L"new", L"note")) && setAsideIn(one).size() == 1, "and a new one is begun");
    }
    // A file that cannot be read is not written over.
    {
        const auto one = fresh(root, L"notes-held");
        put(one / L"note.json", lines(1, "precious"));
        notes::Notes memo(one);
        Held held(one / L"note.json", 0);
        auto view = hostRead(memo.widget(L"note", {252, 248}));
        require(part(view, L"note.0")->disabled && says(view, L"読み込めません"), "no typing while it cannot be read");
        require(!memo.use(typed(L"note.0", L"new", L"note")), "and nothing is taken");
        held.release();
        require(bytesOf(one / L"note.json") == lines(1, "precious"), "the file is as it was");
        view = hostRead(memo.widget(L"note", {252, 248}));
        require(!part(view, L"note.0")->disabled && part(view, L"note.0")->typed == L"precious", "read at the next draw");
    }
    // A save that fails is said, and tried again.
    {
        const auto one = fresh(root, L"notes-full");
        notes::Notes memo(one);
        require(memo.use(typed(L"note.0", L"kept", L"note")), "written");
        fs::create_directories(one / L"note.json.tmp"); // The file beside cannot be made now.
        require(memo.use(typed(L"note.1", L"not yet", L"note")), "drawn");
        auto view = hostRead(memo.widget(L"note", {252, 248}));
        require(says(view, L"保存できませんでした") && part(view, L"note.1")->typed == L"not yet", "said, and still shown");
        require(bytesOf(one / L"note.json").find("kept") != std::string::npos, "the saved content stays");
        fs::remove(one / L"note.json.tmp");
        memo.flush(); // As at the end of the plugin.
        require(bytesOf(one / L"note.json").find("not yet") != std::string::npos, "saved after all");
        require(!says(hostRead(memo.widget(L"note", {252, 248})), L"保存できませんでした"), "and no longer said");
    }
    // Two full sheets in three bytes a letter are still one view the host takes.
    {
        notes::Notes memo(fresh(root, L"notes-panel"));
        for (const auto* sheet : {L"note", L"note2"})
            for (size_t line = 0; line < notes::lineCount; ++line)
                require(memo.use(typed(std::wstring(sheet) + L"." + std::to_wstring(line), std::wstring(128, L'\u3042'))),
                    "written from the panel");
        const auto view = hostRead(memo.panel());
        require(countOf(view, dx::ViewType::field) == 2 * notes::lineCount, "the panel has every line");
    }
}

std::vector<std::wstring> titlesOf(const dx::ViewNode& view, std::wstring_view id) {
    std::vector<std::wstring> titles;
    if (const auto* list = part(view, id))
        for (const auto& entry : list->entries) titles.push_back(entry.title);
    return titles;
}

void checkTodo(const fs::path& root) {
    using Titles = std::vector<std::wstring>;
    const auto folder = fresh(root, L"todo");
    const luardex::Size room{252, 332};
    {
        todo::Todo lists(folder);
        auto view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.add") && !part(view, L"list.add")->live && !part(view, L"list.items") &&
            says(view, L"何もありません"), "an empty list");
        require(!fs::exists(folder / L"list.json"), "looking writes nothing");
        require(!lists.use(typed(L"list.add", L"not yet", L"list")), "only Enter adds");
        require(!lists.use(typed(L"list.add", L" \u3000 ", L"list", true)), "nothing from spaces");
        for (const auto* text : {L"one", L"  two ", L"three"})
            require(lists.use(typed(L"list.add", text, L"list", true)), "added");
        view = hostRead(lists.widget(L"list", room));
        require(titlesOf(view, L"list.items") == Titles{L"one", L"two", L"three"}, "in order, without the spaces");
        require(part(view, L"list.add")->typed.empty(), "the field is empty again");
        require(part(view, L"list.done")->disabled && part(view, L"list.remove")->disabled, "nothing is chosen");
        require(!lists.use(pressed(L"list.done", L"list")) && !lists.use(pressed(L"list.remove", L"list")),
            "a press without a chosen row does nothing");
        require(!lists.use(pressed(L"list.items", L"list", L"i9")) && !lists.use(pressed(L"list.items", L"list", L"x1")),
            "a row that is not there is not chosen");

        require(lists.use(pressed(L"list.items", L"list", L"i2")), "a row is chosen");
        view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.items")->selected == L"i2" && !part(view, L"list.done")->disabled &&
            !part(view, L"list.up")->disabled && !part(view, L"list.down")->disabled, "and the buttons work");
        require(part(hostRead(lists.panel()), L"list.items")->selected.empty(), "the panel has its own choice");
        require(lists.use(pressed(L"list.up", L"list")), "moved");
        require(!lists.use(pressed(L"list.up", L"list")), "not above the top");
        require(titlesOf(hostRead(lists.widget(L"list", room)), L"list.items") == Titles{L"two", L"one", L"three"},
            "two is first");
        require(lists.use(pressed(L"list.done", L"list")), "marked");
        require(!lists.use(pressed(L"list.done", L"list")), "a second press before the next drawing does not undo it");
        view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.items")->entries[0].detail == L"完了" && part(view, L"list.done")->text == L"戻す" &&
            part(view, L"list.items")->text == L"残り 2 件", "and said, on the same button");
        for (const int width : {128, 199}) // There the word would leave the title a letter or two.
            require(part(hostRead(lists.widget(L"list", {width, 332})), L"list.items")->entries[0].detail.empty() &&
                part(hostRead(lists.widget(L"list", {width, 332})), L"list.items")->entries[0].glyph != 0,
                "a narrow widget says it with the check mark alone");
        require(part(hostRead(lists.widget(L"list", {200, 332})), L"list.items")->entries[0].detail == L"完了" &&
            part(hostRead(lists.panel()), L"list.items")->entries[0].detail == L"完了", "wider ones and the panel say it");
        require(lists.use(pressed(L"list.done", L"list")) && !lists.use(pressed(L"list.done", L"list")),
            "taken back, once");
        require(part(hostRead(lists.widget(L"list", room)), L"list.done")->text == L"完了", "it marks again");

        // The panel and the widget each remember what their own button did when they drew it.
        require(lists.use(pressed(L"list.items", {}, L"i2")), "chosen in the panel too");
        require(part(hostRead(lists.panel()), L"list.done")->text == L"完了", "both say to mark it");
        require(lists.use(pressed(L"list.done", L"list")), "marked on the desktop");
        require(part(hostRead(lists.panel()), L"list.done")->text == L"戻す", "the panel is drawn again");
        require(!lists.use(pressed(L"list.done", L"list")), "the widget, not drawn again, does not undo it");
        require(lists.use(pressed(L"list.done")) && !lists.use(pressed(L"list.done")), "the panel takes it back, once");
        require(lists.use(pressed(L"list.done", L"list")), "and the widget still marks");

        require(lists.use(switched(L"list.hide", true, L"list")), "done ones are hidden");
        view = hostRead(lists.widget(L"list", room));
        require(titlesOf(view, L"list.items") == Titles{L"one", L"three"} && part(view, L"list.done")->disabled,
            "and the hidden one is no longer chosen on screen");
        // Up and down pass over what is hidden.
        require(lists.use(pressed(L"list.items", L"list", L"i3")) && lists.use(pressed(L"list.up", L"list")), "moved up");
        require(titlesOf(hostRead(lists.widget(L"list", room)), L"list.items") == Titles{L"three", L"one"}, "past one");
        require(lists.use(switched(L"list.hide", false, L"list")), "shown again");
        require(titlesOf(hostRead(lists.widget(L"list", room)), L"list.items") == Titles{L"two", L"three", L"one"},
            "the hidden one kept its place");

        // The panel and the widget change one list, and an older press reaches nothing else.
        require(lists.use(pressed(L"list.items", {}, L"i1")), "chosen in the panel");
        require(lists.use(pressed(L"list.items", L"list", L"i1")) && lists.use(pressed(L"list.remove", L"list")),
            "removed on the desktop");
        require(!lists.use(pressed(L"list.done")) && !lists.use(pressed(L"list.remove")),
            "the panel's press does not land on another item");
        require(lists.use(typed(L"list.add", L"four", {}, true)), "added in the panel");
        require(titlesOf(hostRead(lists.widget(L"list", room)), L"list.items") == Titles{L"two", L"three", L"four"},
            "both are kept");

        // Each widget has its own list.
        require(titlesOf(hostRead(lists.widget(L"list2", room)), L"list2.items").empty(), "the second is empty");
        require(lists.use(typed(L"list2.add", L"elsewhere", L"list2", true)), "added there");
        require(bytesOf(folder / L"list.json").find("elsewhere") == std::string::npos &&
            bytesOf(folder / L"list2.json").find("three") == std::string::npos, "each has its own file");
        require(!lists.use(typed(L"list2.add", L"wrong", L"list", true)), "a widget changes its own list only");
        require(countOf(hostRead(lists.widget(L"other", room)), dx::ViewType::field) == 0, "nor an unknown widget");
    }
    {
        todo::Todo lists(folder); // As after a restart.
        auto view = hostRead(lists.widget(L"list", room));
        require(titlesOf(view, L"list.items") == Titles{L"two", L"three", L"four"} &&
            part(view, L"list.items")->entries[0].detail == L"完了", "read again");
        require(lists.use(typed(L"list.add", L"five", L"list", true)), "added");
        require(part(hostRead(lists.widget(L"list", room)), L"list.items")->entries[3].id == L"i5",
            "the number of a removed item is not used again");

        // Up to the limit, and what was typed past it stays in the field.
        while (lists.list(0).items().size() < todo::itemLimit)
            require(lists.use(typed(L"list.add", std::wstring(200, L'\u3042'), L"list", true)), "added");
        require(lists.use(typed(L"list.add", L"one too many", L"list", true)) &&
            lists.list(0).items().size() == todo::itemLimit, "not past the limit");
        view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.add")->typed == L"one too many" && says(view, L"これ以上は加えられません"),
            "kept, with the reason");
        require(says(hostRead(lists.widget(L"list", {92, 20})), L"満杯"), "in a few letters where the sentence cannot fit");
        for (int height = 20; height <= 452; ++height)
            fits(hostRead(lists.widget(L"list", {92, height})), {92, height}, "with the reason as well");
        require(lists.use(typed(L"list.add", L" ", L"list", true)), "the field is emptied and entered");
        view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.add")->typed.empty() && !says(view, L"これ以上は加えられません"), "what was kept is let go");
        require(!lists.use(typed(L"list.add", L"", L"list", true)), "and nothing is left to let go");
        require(lists.use(typed(L"list.add", L"one too many", L"list", true)), "typed again");
        require(lists.use(pressed(L"list.items", L"list", L"i2")) && lists.use(pressed(L"list.remove", L"list")), "removed");
        require(!says(hostRead(lists.widget(L"list", room)), L"これ以上は加えられません"), "no longer said once there is room");
        require(lists.use(typed(L"list.add", L"one too many", L"list", true)), "room again");
        require(part(hostRead(lists.widget(L"list", room)), L"list.add")->typed.empty(), "and the field empties");
        while (lists.list(1).items().size() < todo::itemLimit)
            require(lists.use(typed(L"list2.add", std::wstring(128, L'\u3044'), L"list2", true)), "the second as well");
        view = hostRead(lists.panel()); // Two full lists: as many rows as one view may hold, in one line.
        require(part(view, L"list.items")->entries.size() == todo::itemLimit &&
            part(view, L"list2.items")->entries.size() == todo::itemLimit, "the panel has all of them");

        // The rows of a widget follow the chosen one down.
        const auto last = L"i" + std::to_wstring(lists.list(0).items().back().number);
        require(lists.use(pressed(L"list.items", L"list", last)), "the last one is chosen");
        view = hostRead(lists.widget(L"list", room));
        require(part(view, L"list.items")->selected == last && part(view, L"list.items")->entries.back().id == last &&
            part(view, L"list.items")->entries.size() < todo::itemLimit && says(view, L"ほか"),
            "it is in sight, and the rest are counted");

        for (const bool hide : {false, true}) {
            lists.use(switched(L"list.hide", hide, L"list"));
            for (const int width : {92, 115, 116, 149, 150, 239, 240, 252, 452})
                for (int height = 20; height <= 452; ++height)
                    fits(hostRead(lists.widget(L"list", {width, height})), {width, height}, "a full list stays in its widget");
        }
        const auto at = [&](int width, int height) { return hostRead(lists.widget(L"list", {width, height})); };
        require(countOf(at(92, 20), dx::ViewType::field) == 0 && says(at(92, 20), L"残り"), "too low for the field");
        require(part(at(92, 80), L"list.add") && !part(at(92, 80), L"list.items"), "the field first");
        require(part(at(92, 160), L"list.items") && part(at(92, 160), L"list.done") && !part(at(92, 160), L"list.up"),
            "then a row with the button that marks it");
        require(part(at(252, 332), L"list.up") && part(at(252, 332), L"list.remove") && part(at(252, 332), L"list.hide"),
            "all of the buttons where there is room");
    }
    // Sizes with an empty list, and with all of it hidden.
    {
        const auto one = fresh(root, L"todo-hidden");
        todo::Todo lists(one);
        const auto every = [&] {
            for (const int width : {92, 150, 252})
                for (int height = 20; height <= 200; ++height)
                    fits(hostRead(lists.widget(L"list", {width, height})), {width, height}, "without rows");
        };
        every();
        require(lists.use(typed(L"list.add", L"done soon", L"list", true)) &&
            lists.use(pressed(L"list.items", L"list", L"i1")) && lists.use(pressed(L"list.done", L"list")) &&
            lists.use(switched(L"list.hide", true, L"list")), "all done and hidden");
        const auto view = hostRead(lists.widget(L"list", {252, 332}));
        require(!part(view, L"list.items") && says(view, L"終わり 1 件") && part(view, L"list.hide"),
            "they can be shown again");
        every();
    }
    const auto items = [](const std::string& rows, const char* next = "100") {
        return "{\"version\":1,\"next\":" + std::string(next) + ",\"hideDone\":false,\"items\":[" + rows + "]}";
    };
    std::string many;
    for (int number = 1; number <= 41; ++number)
        many += (number > 1 ? "," : "") + ("{\"id\":" + std::to_string(number) + ",\"text\":\"a\",\"done\":false}");
    const std::string one = "{\"id\":1,\"text\":\"a\",\"done\":false}";
    for (const auto& bad : {items(many), items(one + "," + one), items(one, "1"),
             items("{\"id\":1,\"text\":\"\",\"done\":false}"), items("{\"id\":1.5,\"text\":\"a\",\"done\":false}"),
             items("{\"id\":1,\"text\":\"" + std::string(129, 'a') + "\",\"done\":false}"),
             items("{\"id\":1,\"text\":\"a\"}"), std::string("{\"version\":1,\"items\":[")}) {
        const auto at = fresh(root, L"todo-bad");
        put(at / L"list.json", bad);
        todo::Todo lists(at);
        const auto view = hostRead(lists.widget(L"list", {252, 332}));
        require(!part(view, L"list.items") && says(view, L"壊れたファイル"), "set aside and said");
        require(setAsideIn(at).size() == 1 && bytesOf(setAsideIn(at)[0]) == bad, "with every byte");
        for (int height = 20; height <= 452; ++height)
            fits(hostRead(lists.widget(L"list", {92, height})), {92, height}, "with the notice as well");
    }
    {
        const auto at = fresh(root, L"todo-held");
        put(at / L"list.json", items(one));
        todo::Todo lists(at);
        Held held(at / L"list.json", 0);
        const auto view = hostRead(lists.widget(L"list", {252, 332}));
        require(part(view, L"list.add")->disabled && !lists.use(typed(L"list.add", L"new", L"list", true)),
            "nothing is changed while it cannot be read");
        require(!says(view, L"何もありません"), "and the list is not said to be empty");
        held.release();
        require(bytesOf(at / L"list.json") == items(one), "the file is as it was");
    }
}

// ---- GitHub ----

gh::Reply answer(int status, std::string body = {}, std::wstring etag = {}) {
    gh::Reply reply;
    reply.reached = true;
    reply.status = status;
    reply.body = std::move(body);
    reply.etag = std::move(etag);
    reply.remaining = L"50";
    return reply;
}
const std::string infoBody = R"({"stargazers_count":12,"open_issues_count":5,"full_name":"example/sample"})";
const std::string releaseBody = R"([{"tag_name":"v1.2.0","published_at":"2026-01-02T03:04:05Z","prerelease":false}])";
std::string checksBody(const std::string& runs, int total) {
    return "{\"total_count\":" + std::to_string(total) + ",\"check_runs\":[" + runs + "]}";
}
const std::string passed = R"({"status":"completed","conclusion":"success"})";
const std::wstring twoPulls = L"<https://api.github.com/repositories/1/pulls?state=open&per_page=1&page=2>; rel=\"next\", "
    L"<https://api.github.com/repositories/1/pulls?state=open&per_page=1&page=2>; rel=\"last\"";

// What stands in for GitHub: every request is noted, and answered as for a repository that is well.
struct Server {
    std::vector<std::pair<std::wstring, std::wstring>> asked; // Path and ETag.
    std::function<std::optional<gh::Reply>(const std::wstring&, const std::wstring&)> other;
    long long now = 1'800'000'000;
    int changed = 0;

    gh::Reply get(const std::wstring& path, const std::wstring& etag) {
        asked.emplace_back(path, etag);
        require(gh::allowedPath(path), "only paths of a repository are asked for");
        if (other)
            if (auto reply = other(path, etag)) return *reply;
        if (path.find(L"/pulls?") != std::wstring::npos) {
            auto reply = answer(200, "[{}]", L"W/\"pulls\"");
            reply.link = twoPulls;
            return reply;
        }
        if (path.find(L"/releases?") != std::wstring::npos)
            return etag.empty() ? answer(200, releaseBody, L"W/\"release\"") : answer(304);
        if (path.find(L"/check-runs") != std::wstring::npos)
            return etag.empty() ? answer(200, checksBody(passed, 1), L"W/\"checks\"") : answer(304);
        return etag.empty() ? answer(200, infoBody, L"W/\"info\"") : answer(304);
    }
    std::unique_ptr<gh::Monitor> monitor(const fs::path& folder) {
        return std::make_unique<gh::Monitor>(folder,
            [this](const std::wstring& path, const std::wstring& etag) { return get(path, etag); },
            [this] { return now; }, [this] { ++changed; });
    }
    size_t round(gh::Monitor& monitor) { // The requests of one refresh.
        asked.clear();
        monitor.refresh();
        return asked.size();
    }
};

void checkReading() {
    for (const auto* text : {L"example/Sample-Repo", L"a/b", L"  a-b/c_d.e  ", L"A1/.github", L"a/a..b"})
        require(gh::parseRepo(text).has_value(), "a name of a repository");
    require(gh::parseRepo(L" Octo-Cat/Hello.World ")->full() == L"Octo-Cat/Hello.World", "as written, without spaces");
    for (const auto* text : {L"", L"a", L"a/", L"/b", L"a/b/c", L"-a/b", L"a-/b", L"a--b/c", L"a_b/c", L"a.b/c",
             L"a/.", L"a/..", L"a/b c", L"a /b", L"a/b?x", L"a/b#x", L"a/b&x", L"a/%2e%2e", L"a\\b", L"a/b\\c",
             L"https://github.com/a/b", L"github.com/a/b", L"a@evil.example/b", L"a:443/b", L"\uFF41/b", L"a/b\r\nHost: x"})
        require(!gh::parseRepo(text), "not a name of a repository");
    require(gh::parseRepo(std::wstring(39, L'a') + L"/" + std::wstring(100, L'b')).has_value(), "the longest one");
    require(!gh::parseRepo(std::wstring(40, L'a') + L"/b") && !gh::parseRepo(L"a/" + std::wstring(101, L'b')),
        "nothing longer");

    require(std::wstring_view(gh::host) == L"api.github.com", "one host only");
    const auto repo = *gh::parseRepo(L"example/sample");
    for (const auto each : gh::parts) require(gh::allowedPath(gh::pathOf(repo, each)), "the four paths");
    for (const auto* path : {L"/user", L"/repos/a/../user", L"/repos/a/./b", L"/repos//a", L"/repos/a/b/",
             L"//evil.example/repos/a/b", L"https://evil.example/repos/a/b", L"/repos/a/b\r\nHost: evil.example",
             L"/repos/a/b@c", L"/repos/a/%2e%2e/b"})
        require(!gh::allowedPath(path), "no other path");

    require(gh::outcomeOf({}) == gh::Outcome::failed, "no answer");
    require(gh::outcomeOf(answer(200)) == gh::Outcome::fresh && gh::outcomeOf(answer(304)) == gh::Outcome::unchanged &&
        gh::outcomeOf(answer(404)) == gh::Outcome::missing && gh::outcomeOf(answer(422)) == gh::Outcome::missing &&
        gh::outcomeOf(answer(500)) == gh::Outcome::failed && gh::outcomeOf(answer(403)) == gh::Outcome::failed &&
        gh::outcomeOf(answer(429)) == gh::Outcome::limited, "what a status says");
    for (const int moved : {301, 302, 307, 308}) require(gh::outcomeOf(answer(moved)) == gh::Outcome::moved, "a redirect");

    const long long now = 1000000;
    require(gh::limitedUntil(answer(200), now) == 0, "no limit while requests are left");
    auto spent = answer(403);
    spent.remaining = L"0";
    spent.reset = L"1001800";
    require(gh::outcomeOf(spent) == gh::Outcome::limited && gh::limitedUntil(spent, now) == 1001800, "until the reset");
    spent.status = 200;
    require(gh::limitedUntil(spent, now) == 1001800, "the last request of an hour says so as well");
    spent.reset = L"9999999999";
    require(gh::limitedUntil(spent, now) == now + gh::longestLimit, "not for longer than an hour");
    spent.reset = L"5";
    require(gh::limitedUntil(spent, now) == now + 1, "a time that has passed");
    spent.reset = L"soon";
    require(gh::limitedUntil(spent, now) == now + 60, "no time said");
    auto later = answer(403);
    later.retryAfter = L"120";
    require(gh::outcomeOf(later) == gh::Outcome::limited && gh::limitedUntil(later, now) == now + 120, "retry-after");
    require(gh::limitedUntil(answer(429), now) == now + 60, "a 429 without headers");

    const auto info = gh::readInfo(infoBody);
    require(info && info->stars == 12 && info->openIssues == 5, "stars and open issues");
    for (const auto* bad : {"", "[]", "{", R"({"stargazers_count":-1,"open_issues_count":1})",
             R"({"stargazers_count":"1","open_issues_count":1})", R"({"stargazers_count":1.5,"open_issues_count":1})",
             R"({"message":"Not Found"})"})
        require(!gh::readInfo(bad), "not what was asked for");
    require(!gh::readInfo(std::string("{\"a\":") + std::string(100000, '[')), "nor something nested without end");

    require(gh::readPulls("[{}]", twoPulls) == 2, "the number of the last page");
    require(gh::readPulls("[{}]", L"<https://x/?per_page=1&page=37>; rel=\"last\"") == 37, "not the per_page");
    require(!gh::readPulls("[{}]", L"<https://x/?per_page=1>; rel=\"last\""), "a last page without its number");
    require(!gh::readPulls("[{}]", L"<https://x/?after=abc>; rel=\"next\""), "more, and not how many");
    require(gh::readPulls("[{}]", L"") == 1 && gh::readPulls("[]", L"") == 0, "all of them in the body");
    require(!gh::readPulls("{}", L""), "not a list");

    const auto release = gh::readRelease(releaseBody);
    require(release && release->tag == L"v1.2.0" && release->date == L"2026-01-02" && !release->early, "a release");
    const auto early = gh::readRelease(R"([{"tag_name":"v2.0.0-alpha.1","prerelease":true,"published_at":null}])");
    require(early && early->early && early->date.empty(), "a pre-release without a date");
    require(gh::readRelease("[]") && gh::readRelease("[]")->tag.empty(), "none yet");
    require(gh::readRelease("[{\"tag_name\":\"a\\nb" + std::string(200, 'c') + "\"}]")->tag.size() == 64, "a long tag is cut");
    for (const auto* bad : {"", "{}", "[1]", "[{}]", R"([{"tag_name":""}])"}) require(!gh::readRelease(bad), "not a release");

    const auto ci = [](const std::string& runs, int total) { return gh::readChecks(checksBody(runs, total)); };
    const std::string skipped = R"({"status":"completed","conclusion":"skipped"})";
    const std::string neutral = R"({"status":"completed","conclusion":"neutral"})";
    const std::string running = R"({"status":"in_progress","conclusion":null})";
    require(ci("", 0) == gh::Ci::none && ci(passed + "," + skipped + "," + neutral, 3) == gh::Ci::success, "passed");
    for (const auto* end : {"failure", "cancelled", "timed_out", "action_required", "startup_failure", "stale"})
        require(ci(passed + ",{\"status\":\"completed\",\"conclusion\":\"" + end + "\"}," + running, 3) == gh::Ci::failure,
            "failed, whatever else there is");
    require(ci(passed + "," + running, 2) == gh::Ci::running, "still running");
    require(ci(R"({"status":"queued"})", 1) == gh::Ci::running, "not begun");
    require(ci(passed, 200) == gh::Ci::tooMany, "success is not said of checks that were not sent");
    require(!gh::readChecks("{}") && !gh::readChecks(R"({"total_count":1,"check_runs":[1]})"), "not a list of checks");
}

void checkRounds(const fs::path& root) {
    const std::wstring base = L"/repos/example/sample";
    const auto folder = fresh(root, L"github");
    Server server;
    {
        auto monitor = server.monitor(folder);
        require(!monitor->choose(L""), "nothing is set");
        require(server.round(*monitor) == 0 && !monitor->wait() && !monitor->shown().configured,
            "and nothing is asked");
        require(monitor->choose(L"not a name") && server.round(*monitor) == 0 && !monitor->wait() &&
            monitor->shown().invalid, "nor for what is not a name");
        require(!monitor->choose(L"not a name"), "the same again changes nothing");

        require(monitor->choose(L"example/sample"), "set");
        require(monitor->wait() == std::chrono::seconds(0), "due at once");
        require(server.round(*monitor) == 4 && server.changed == 2, "one round of four requests");
        require(server.asked[0].first == base && server.asked[1].first == base + L"/pulls?state=open&per_page=1" &&
            server.asked[2].first == base + L"/releases?per_page=1" &&
            server.asked[3].first == base + L"/commits/main/check-runs?per_page=100", "of these");
        for (const auto& [path, etag] : server.asked) require(etag.empty(), "nothing to compare with yet");
        auto shown = monitor->shown();
        require(shown.stars == 12 && shown.pulls == 2 && shown.issues == 3 && shown.release->tag == L"v1.2.0" &&
            shown.ci == gh::Ci::success && shown.fetched == server.now && shown.problem == gh::Problem::none,
            "what was heard; issues do not count the pull requests");

        require(monitor->wait() == std::chrono::seconds(900), "the next in 15 minutes");
        server.now += 899;
        require(server.round(*monitor) == 0, "not a second sooner");
        ++server.now;
        require(server.round(*monitor) == 4, "then again");
        require(server.asked[0].second == L"W/\"info\"" && server.asked[1].second.empty() &&
            server.asked[2].second == L"W/\"release\"" && server.asked[3].second == L"W/\"checks\"",
            "with the ETags, but for the count in a header");
        shown = monitor->shown();
        require(shown.stars == 12 && shown.ci == gh::Ci::success && shown.fetched == server.now, "304 keeps the figures");
    }
    {
        auto monitor = server.monitor(folder); // As after a restart.
        require(monitor->choose(L"example/sample"), "the setting arrives again");
        auto shown = monitor->shown();
        require(shown.stars == 12 && shown.issues == 3 && shown.release->tag == L"v1.2.0" && shown.ci == gh::Ci::success,
            "the figures are read again");
        require(server.round(*monitor) == 0 && monitor->wait() == std::chrono::seconds(900), "and a restart asks no sooner");

        // A limit: the rest of the round is left out, and nothing is asked until it ends.
        server.now += 900;
        const long long reset = server.now + 1800;
        server.other = [&](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path.find(L"/pulls?") == std::wstring::npos) return std::nullopt;
            auto reply = answer(403);
            reply.remaining = L"0";
            reply.reset = std::to_wstring(reset);
            return reply;
        };
        require(server.round(*monitor) == 2, "nothing is asked after the limit");
        shown = monitor->shown();
        require(shown.problem == gh::Problem::limited && shown.limitedNow && shown.next == reset && shown.stars == 12,
            "said, with what was known before");
        server.now += 1799;
        require(server.round(*monitor) == 0, "waiting");
    }
    server.other = {};
    {
        auto monitor = server.monitor(folder);
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 0 && monitor->shown().limitedNow, "a restart does not lift a limit");
        monitor->choose(L"example/another");
        require(server.round(*monitor) == 0, "nor does another repository");
        ++server.now;
        require(server.round(*monitor) == 4, "it ends at its time");
    }
    {
        auto monitor = server.monitor(fresh(root, L"github-states"));
        monitor->choose(L"example/sample");
        const auto when = [&](int status, const wchar_t* ending) {
            server.other = [status, ending](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
                if (path.find(ending) == std::wstring::npos) return std::nullopt;
                if (!status) return gh::Reply{};
                return answer(status);
            };
            server.now += 3600;
            return server.round(*monitor);
        };
        // The last request of an hour was answered: the rest wait.
        server.other = [&](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path != base) return std::nullopt;
            auto reply = answer(200, infoBody);
            reply.remaining = L"0";
            reply.reset = std::to_wstring(server.now + 600);
            return reply;
        };
        require(server.round(*monitor) == 1 && monitor->shown().stars == 12 && monitor->shown().limitedNow,
            "nothing more when none is left");

        require(when(0, L"/repos/") == 1 && monitor->shown().problem == gh::Problem::offline, "no answer ends the round");
        require(monitor->wait() == std::chrono::seconds(900), "and waits like any other");
        require(monitor->shown().stars == 12, "with the figures of before");
        require(when(301, L"/repos/") == 1 && monitor->shown().problem == gh::Problem::moved,
            "a redirect is not followed");
        require(when(500, L"/pulls?") == 2 && monitor->shown().problem == gh::Problem::refused &&
            monitor->shown().status == 500, "an error is told with its number");
        require(when(304, L"/pulls?") == 2 && monitor->shown().problem == gh::Problem::refused,
            "304 to a request without an ETag is not an answer");
        require(when(404, L"/releases?") == 4 && monitor->shown().release->tag.empty() &&
            monitor->shown().problem == gh::Problem::none, "no release is not an error");
        require(when(422, L"/check-runs") == 4 && monitor->shown().ci == gh::Ci::noBranch &&
            monitor->shown().problem == gh::Problem::none, "nor is a repository without main");
        server.other = [](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path.find(L"/releases?") == std::wstring::npos) return std::nullopt;
            return answer(200, "not json", L"W/\"bad\"");
        };
        server.now += 3600;
        require(server.round(*monitor) == 4 && monitor->shown().problem == gh::Problem::unreadable, "told");
        server.other = {};
        server.now += 3600;
        require(server.round(*monitor) == 4 && server.asked[2].second.empty() && monitor->shown().release->tag == L"v1.2.0",
            "what could not be read is asked for without its ETag");
        require(when(404, L"/repos/") == 1 && monitor->shown().problem == gh::Problem::notFound && !monitor->shown().stars &&
            monitor->shown().ci == gh::Ci::unknown, "a repository that is gone has no figures");
        server.other = [](const std::wstring&, const std::wstring&) -> std::optional<gh::Reply> { throw 1; };
        server.now += 3600;
        require(server.round(*monitor) == 1 && monitor->shown().problem == gh::Problem::offline && !monitor->shown().busy,
            "a request that fails in itself is no answer");
        server.other = {};
    }
    // Another repository: its figures only, and each name its own 15 minutes.
    {
        auto monitor = server.monitor(fresh(root, L"github-two"));
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 4, "the first");
        require(monitor->choose(L"example/another") && !monitor->shown().stars, "not shown under the other name");
        require(server.round(*monitor) == 0 && monitor->wait() == std::chrono::seconds(60), "a minute apart");
        server.now += 60;
        require(server.round(*monitor) == 4 && server.asked[0].first == L"/repos/example/another" &&
            server.asked[0].second.empty(), "then without the ETags of the first");
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 0 && monitor->wait() == std::chrono::seconds(840),
            "going back does not ask sooner");
        require(monitor->shown().next == server.now + 840, "and says when");

        // A clock set back holds nothing off for longer than usual.
        server.now -= 100000;
        require(monitor->wait() == std::chrono::seconds(900), "15 minutes from the new time");
        server.now += 900;
        require(server.round(*monitor) == 4, "and no more");

        // Chosen while a round is under way: what comes back for the old one is dropped.
        server.now += 900;
        server.other = [&](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path == L"/repos/example/sample") monitor->choose(L"example/third");
            return std::nullopt;
        };
        require(server.round(*monitor) == 1, "the rest of it is not asked");
        const auto shown = monitor->shown();
        require(shown.repo == L"example/third" && !shown.stars && !shown.busy && !shown.fetched, "nothing of the old one");
        server.other = {};
    }
    // The same with the figures in the answer, as in the first round of a repository.
    {
        auto monitor = server.monitor(fresh(root, L"github-switch"));
        monitor->choose(L"example/sample");
        server.other = [&](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path == L"/repos/example/sample") monitor->choose(L"example/third");
            return std::nullopt;
        };
        require(server.round(*monitor) == 1 && !monitor->shown().stars, "nothing of the old one is taken");
        server.other = {};
    }
    // The open issues of one repository are not counted with the pull requests of another.
    {
        auto monitor = server.monitor(fresh(root, L"github-issues"));
        const auto unreadable = [](const std::wstring& name) {
            return [name](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
                if (path == L"/repos/example/" + name) return answer(200, "{}");
                return std::nullopt;
            };
        };
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 4 && monitor->shown().issues, "counted");
        server.other = unreadable(L"another");
        monitor->choose(L"example/another");
        server.now += 60;
        require(server.round(*monitor) == 4 && monitor->shown().pulls && !monitor->shown().issues,
            "not with the number of the repository before");
        server.other = {};
        server.now += 900;
        require(server.round(*monitor) == 4 && monitor->shown().issues, "counted again");
        server.other = [](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path == L"/repos/example/another") return answer(404);
            return std::nullopt;
        };
        server.now += 900;
        require(server.round(*monitor) == 1 && !monitor->shown().stars, "gone");
        server.other = unreadable(L"another");
        server.now += 900;
        require(server.round(*monitor) == 4 && !monitor->shown().issues, "nor with the number from before it was gone");
        // An answer that was too large to be read arrives as one with nothing in it.
        server.other = [](const std::wstring& path, const std::wstring&) -> std::optional<gh::Reply> {
            if (path.find(L"/check-runs") != std::wstring::npos) return answer(200);
            return std::nullopt;
        };
        server.now += 900;
        require(server.round(*monitor) == 4 && monitor->shown().problem == gh::Problem::unreadable,
            "said to be unreadable, not unreachable");
        server.other = {};
    }
    // The time of a round is on disk before the first request goes out: an end on the way asks no sooner.
    {
        const auto at = fresh(root, L"github-early");
        auto monitor = server.monitor(at);
        monitor->choose(L"example/sample");
        std::optional<std::chrono::seconds> restarted;
        server.other = [&](const std::wstring&, const std::wstring&) -> std::optional<gh::Reply> {
            if (!restarted) {
                auto again = server.monitor(at);
                again->choose(L"example/sample");
                restarted = again->wait();
            }
            return std::nullopt;
        };
        server.now += 3600;
        monitor->refresh();
        require(restarted == std::chrono::seconds(900), "as after a restart during a round");
        server.other = {};
    }
    // A file that is not what was written is set aside.
    {
        const auto at = fresh(root, L"github-bad");
        put(at / L"github.json", "{\"version\":1,");
        auto monitor = server.monitor(at);
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 4 && setAsideIn(at).size() == 1, "and a new one is begun");
    }
    {
        // A file that is wrong near its end: nothing of it is taken, its limit and its times included.
        const auto at = fresh(root, L"github-part");
        put(at / L"github.json", R"({"version":1,"notBefore":1800003000,"recent":[{"repo":"example/sample","at":1800000000}],)"
            R"("stars":7,"fetched":1,"ci":0,"etags":["","","",""]})");
        auto monitor = server.monitor(at);
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 4 && monitor->shown().stars == 12 && setAsideIn(at).size() == 1,
            "nothing of a broken file holds a round back");
    }
    // While another program holds the file it is left as it is.
    {
        const auto at = fresh(root, L"github-held");
        put(at / L"github.json", "kept");
        Held held(at / L"github.json", 0);
        auto monitor = server.monitor(at);
        monitor->choose(L"example/sample");
        require(server.round(*monitor) == 4, "asked all the same");
        held.release();
        require(bytesOf(at / L"github.json") == "kept", "and nothing is written over it");
    }
}

void checkPicture(const fs::path& root) {
    Server server;
    auto monitor = server.monitor(fresh(root, L"github-view"));
    const auto draw = [&](int width, int height) { return hostRead(gh::draw(monitor->shown(), {width, height})); };
    const auto every = [&](const char* what) {
        for (const int width : {92, 120, 200, 252, 332, 452})
            for (int height = 20; height <= 452; ++height) fits(draw(width, height), {width, height}, what);
    };
    require(says(draw(332, 100000), L"設定でリポジトリ（owner/name）を入れると確認します"), "nothing set");
    every("without a repository");
    monitor->choose(L"x");
    require(says(draw(332, 100000), L"owner/name の形"), "not a name");
    every("with a wrong name");
    monitor->choose(L"example/sample");
    require(says(draw(332, 100000), L"まだ確認していません"), "not asked yet");
    every("before the first round");
    server.round(*monitor);
    const auto all = draw(332, 100000);
    for (const auto* words : {L"example/sample", L"CI 成功", L"スター 12", L"Issue 3・PR 2", L"版 v1.2.0", L"公開 2026-01-02",
             L"に確認"})
        require(says(all, words), "all of it in the panel");
    require(countOf(draw(332, 100000), dx::ViewType::button) == 0, "nothing to press, so the widget lets clicks through");
    every("with figures");
    const auto low = draw(120, 24);
    require(countOf(low, dx::ViewType::badge) == 1 && countOf(low, dx::ViewType::text) == 0 &&
        countOf(low, dx::ViewType::label) == 0, "the checks come first");
    const auto middle = draw(252, 90);
    require(says(middle, L"CI 成功") && says(middle, L"スター 12") && says(middle, L"example/sample") &&
        !says(middle, L"版 v1.2.0"), "then the stars and the name");
    server.other = [](const std::wstring&, const std::wstring&) -> std::optional<gh::Reply> { return gh::Reply{}; };
    server.now += 900;
    server.round(*monitor);
    require(says(draw(332, 100000), L"GitHub に接続できません") && says(draw(332, 100000), L"スター 12"),
        "offline is said, and the figures stay");
    require(says(draw(92, 20), L"接続なし") && countOf(draw(92, 20), dx::ViewType::badge) == 0,
        "where the sentence cannot fit, a few letters say that the figures are old");
    every("offline");
    server.other = [&](const std::wstring&, const std::wstring&) -> std::optional<gh::Reply> {
        auto reply = answer(429);
        reply.retryAfter = L"3000";
        return reply;
    };
    server.now += 900;
    server.round(*monitor);
    require(says(draw(332, 100000), L"回数の上限です。") && says(draw(332, 100000), L"以降に確認します"),
        "a limit is said with its end");
    every("limited");
    require(gh::widthOf(gh::oneLine(std::wstring(100, L'a'), 92)) <= 92 &&
        gh::widthOf(gh::oneLine(std::wstring(100, L'\u3042'), 92)) <= 92, "a long name is cut");
}

// What the stand-in that never returns was asked.
std::atomic<int> entered = 0;
gh::Reply never(const std::wstring&, const std::wstring&) {
    ++entered;
    for (;;) Sleep(1000);
}

// The panel and the widget, as the plugin is told of them, start and stop the rounds.
void checkFollowing(const fs::path& root) {
    const auto monitor = std::make_shared<gh::Monitor>(fresh(root, L"github-follow"),
        [](const std::wstring&, const std::wstring&) { return gh::Reply{}; }, [] { return 1'800'000'000ll; }, [] {});
    monitor->choose(L"example/sample");
    gh::Watch watch(monitor);
    luardex::Plugin plugin;
    gh::follow(plugin, watch);
    require(!watch.running(), "nothing on screen");
    plugin.panelState(L"repo", true);
    require(watch.running(), "the panel starts them");
    plugin.panelState(L"repo", false);
    require(!watch.running(), "and stops them");
    plugin.widgetState(L"repo", true);
    require(watch.running(), "so does the widget");
    plugin.widgetState(L"repo", false);
    require(!watch.running(), "and stops them");
}

int endWhileRequesting(const fs::path& root) {
    checkFollowing(root); // Its thread may still be saving, so it is checked where the process ends without waiting.
    const auto began = GetTickCount64();
    const auto monitor = std::make_shared<gh::Monitor>(fresh(root, L"github-end"), never, [] { return 1'800'000'000ll; },
        [] {});
    {
        gh::Watch watch(monitor);
        watch.panel(true);
        require(!watch.running() && !entered, "nothing runs without a repository");
        monitor->choose(L"example/sample");
        watch.panel(false);
        watch.repoChanged();
        require(!watch.running() && !entered, "nor while nothing is on screen");
        watch.widget(true);
        require(watch.running(), "it runs while the widget is");
        while (!entered) {
            require(GetTickCount64() - began < 10000, "the request begins");
            Sleep(10);
        }
        // The callbacks of the plugin go on while the request does not return.
        const auto pressed = GetTickCount64();
        require(monitor->shown().busy, "under way");
        watch.widget(false);
        require(!watch.running(), "nothing more once it has left the screen");
        watch.widget(true);
        monitor->choose(L"example/another");
        watch.repoChanged();
        watch.widget(false);
        require(GetTickCount64() - pressed < 400, "none of it waits for the request");
    }
    require(entered == 1, "one request at a time");
    std::puts("passed");
    return 0; // The request has not returned. Ending must not wait for it.
}
}

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment();
    const std::wstring_view name = argc > 1 ? argv[1] : L"";
    if (argc < 3) {
        std::fprintf(stderr, "notes, todo, github, github-end, notes-end or todo-end, a folder, and for the last two a program\n");
        return 2;
    }
    const fs::path root = argv[2];
    if (name == L"notes") {
        checkPlace();
        checkFile(root);
        checkNotes(root);
    } else if (name == L"todo") {
        checkTodo(root);
    } else if (name == L"github") {
        checkReading();
        checkRounds(root);
        checkPicture(root);
    } else if (name == L"github-end") {
        return endWhileRequesting(root);
    } else if ((name == L"notes-end" || name == L"todo-end") && argc == 4) {
        checkEnd(root, argv[3], name == L"todo-end");
    } else {
        std::fprintf(stderr, "unknown part\n");
        return 2;
    }
    std::puts("passed");
    return 0;
}
