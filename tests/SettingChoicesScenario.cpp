// The font choices offer the recommended faces and a load row before the installed faces are listed.
#include "app/tool/settings_choices.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {
using namespace dx;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

std::vector<std::wstring> recommended() { return {fontChoices.begin(), fontChoices.end()}; }

std::vector<std::wstring> labels(const std::vector<SettingOption>& options) {
    std::vector<std::wstring> result;
    for (const auto& option : options) result.push_back(option.label);
    return result;
}
}

int main() {
    // Saving reads the button back: what it shows in either language has to give the same answer.
    for (const auto shown : {std::wstring_view(switchChoices[1]), uiEnglish(switchChoices[1])})
        require(switchChosen(shown), "a switch that is on is read back as on");
    for (const auto shown : {std::wstring_view(switchChoices[0]), uiEnglish(switchChoices[0])})
        require(!switchChosen(shown), "a switch that is off is read back as off");
    require(uiEnglish(switchChoices[0]) != uiEnglish(switchChoices[1]), "on and off differ in English");
    int selected = -1;
    auto options = fontOptions(L"Yu Gothic UI", recommended(), true, selected);
    require(labels(options) == std::vector<std::wstring>{L"Segoe UI", L"Yu Gothic UI", L"Meiryo UI",
        L"Roboto + Noto Sans JP", loadFontsLabel},
        "the first list holds the recommended faces and then the load row");
    require(selected == 1, "a saved recommended face is selected in place");
    require(options.back().value == loadFontsOption, "the load row is marked by its value");
    for (size_t i = 0; i + 1 < options.size(); ++i)
        require(options[i].value != loadFontsOption, "faces are never taken for the load row");

    options = fontOptions(L"Roboto + Noto Sans JP", recommended(), true, selected);
    require(selected == 3 && options.size() == 5, "a saved pair of faces is selected in place");
    require(std::wstring_view(ui::robotoNoto.name).size() < LF_FACESIZE, "the name of a pair fits the stored setting");

    options = fontOptions(L"BIZ UDPGothic", recommended(), true, selected);
    require(labels(options) == std::vector<std::wstring>{L"Segoe UI", L"Yu Gothic UI", L"Meiryo UI",
        L"Roboto + Noto Sans JP", L"BIZ UDPGothic", loadFontsLabel},
        "a saved face outside the recommended ones stays before the load row");
    require(selected == 4 && options[static_cast<size_t>(selected)].value != loadFontsOption,
        "the saved face, not the load row, is selected");

    options = fontOptions(L"BIZ UDPGothic", {L"Segoe UI", L"Arial", L"BIZ UDPGothic"}, false, selected);
    require(labels(options) == std::vector<std::wstring>{L"Segoe UI", L"Arial", L"BIZ UDPGothic"},
        "the loaded list has no load row and no second copy of the saved face");
    require(selected == 2, "the saved face is selected in the loaded list");

    options = fontOptions(L"Missing Face", {L"Segoe UI", L"Arial"}, false, selected);
    require(labels(options).back() == L"Missing Face" && selected == 2, "a saved face that is gone is kept at the end");

    std::puts("setting-choices: ok");
}
