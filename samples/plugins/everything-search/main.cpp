// Files and folders in the launcher search, found by voidtools' Everything through its command line program
// es.exe. Without es.exe, or while Everything does not run, there are no candidates. What is typed goes to es.exe
// on its command line and is neither logged nor kept; choosing a candidate opens it as a double click does.
#include "../file-search/open.h"
#include "../file-search/opener.h"
#include "../workspace-bridge/command.h"
#include "everything.h"
#include "luardex_data.h"
#include <map>

namespace {
static_assert(everything::resultLimit == luardex::wire::searchResults);
static_assert(everything::titleUnits == luardex::wire::searchTitleUnits);
static_assert(everything::noteUnits == luardex::wire::searchNoteUnits);
static_assert(everything::queryMost == luardex::wire::searchQueryUnits);

// The host drops an answer after half a second.
constexpr DWORD searchMilliseconds = 300;

std::wstring wide(std::u16string_view text) { return std::wstring(text.begin(), text.end()); }

// A bare name is looked for on PATH. Otherwise it has to be the full path of an .exe on a drive.
std::optional<std::wstring> esProgram(const std::wstring& setting) {
    const std::wstring name = setting.empty() ? L"es.exe" : setting;
    if (name.size() < 5 || _wcsicmp(name.c_str() + name.size() - 4, L".exe") != 0) return std::nullopt;
    if (name.find_first_of(L"\\/:") == std::wstring::npos) return bridge::findProgram(name);
    if (bridge::onDrive(name) && bridge::isFile(name)) return name;
    return std::nullopt;
}

bool act(bool open, const std::wstring& path) { return actOn(open, path); }
}

int main() {
    // A drive that is not ready must not bring up a dialog.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    std::wstring esPath = L"es.exe";
    std::size_t limit = everything::resultLimit;
    // What each candidate of the latest search would open.
    std::map<std::wstring, std::wstring, std::less<>> offered;
    std::optional<std::uint64_t> current;
    DWORD reported = 0;          // The last exit code of es.exe that was logged.
    Opener opener(act, [] {});   // The launcher has closed: there is nothing to draw again.

    luardex::Plugin plugin;
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        esPath = values.text(L"es-path", L"es.exe");
        limit = static_cast<std::size_t>(std::clamp(values.whole(L"limit", 8), 1, 8));
    }});
    plugin.searchWithContext = [&](const luardex::SearchRequest& request) {
        offered.clear();
        current = request.generation;
        luardex::Results results;
        const std::u16string query(request.query.begin(), request.query.end());
        const std::size_t most = std::min(limit, request.limit);
        const auto arguments = everything::searchArguments(query, most);
        if (!arguments) return results;
        const auto program = esProgram(esPath);
        if (!program) return results;
        const auto printed = bridge::runProgram(*program, wide(*arguments), searchMilliseconds, 512 * 1024);
        if (printed.end != bridge::Printed::End::done) return results;
        if (printed.exitCode != 0) { // 8: Everything does not run. 4 or 6: an es.exe without these switches.
            if (printed.exitCode != reported) luardex::log(L"es.exe ended with " + std::to_wstring(printed.exitCode));
            reported = printed.exitCode;
            return results;
        }
        reported = 0;
        for (const auto& found : everything::parseResults(printed.output, most)) {
            const std::wstring id = wide(found.id);
            results.add(id, wide(found.title), wide(found.description), L"Everything", 0xE8A5);
            offered[id] = wide(found.path);
        }
        return results;
    };
    plugin.activateWithContext = [&](std::wstring_view id, std::uint64_t generation) {
        if (current != generation) return;
        const auto found = offered.find(id);
        if (found == offered.end()) return;
        opener.start(true, found->second);
        offered.clear();
    };
    const int ended = luardex::run(plugin);
    opener.wait(std::chrono::seconds(2)); // What was chosen is opened before the program ends.
    return ended;
}
