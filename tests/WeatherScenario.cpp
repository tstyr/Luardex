// What the weather service sends is turned into a query and numbers; none of it may end the program. Which place a
// city name means is checked with answers made here.
#include "services/weather.h"
#include "services/weather_place.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <stdexcept>

// The answers are read with the JSON of Windows. Named here: the build of this test lists user32 alone.
#pragma comment(lib, "windowsapp.lib")

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

// Answers made after the shape of those of the search, with the towns that share a name. Nothing is sent.
std::wstring entry(const wchar_t* name, const wchar_t* kind, const wchar_t* country, const wchar_t* region,
    int population = 0) {
    std::wstring text = std::wstring(L"{\"name\":\"") + name + L"\",\"feature_code\":\"" + kind +
        L"\",\"country_code\":\"" + country + L"\",\"admin1\":\"" + region + L"\",\"latitude\":35.0,\"longitude\":139.0";
    if (population) text += L",\"population\":" + std::to_wstring(population);
    return text + L"}";
}
const std::map<std::wstring, std::vector<std::wstring>>& answers() {
    static const std::map<std::wstring, std::vector<std::wstring>> all{
        {L"東京都", {entry(L"東京都", L"PPLC", L"JP", L"東京都", 9733276)}},
        {L"大阪市", {entry(L"大阪市", L"PPLA", L"JP", L"大阪府", 2753862)}},
        {L"京都市", {entry(L"京都市", L"PPLA", L"JP", L"京都府", 1463723)}},
        {L"札幌市", {entry(L"札幌市", L"PPLA", L"JP", L"北海道", 1973832)}},
        {L"那覇市", {entry(L"那覇市", L"PPLA", L"JP", L"沖縄県", 317625)}},
        {L"横浜", {entry(L"横浜", L"PPL", L"JP", L"青森県", 4412), entry(L"横浜", L"PPLX", L"JP", L"福岡県")}},
        {L"横浜市", {entry(L"横浜市", L"PPLA", L"JP", L"神奈川県", 3777491),
            entry(L"横浜市児童遊園地", L"PRK", L"JP", L"神奈川県")}},
        {L"福岡", {entry(L"福岡", L"PPL", L"JP", L"埼玉県"), entry(L"福岡", L"PPL", L"JP", L"岩手県")}},
        {L"福岡市", {entry(L"福岡市", L"PPLA", L"JP", L"福岡県", 1612392)}},
        {L"渋谷", {entry(L"渋谷", L"PPLX", L"JP", L"東京都", 230609), entry(L"渋谷", L"PPL", L"JP", L"大阪府")}},
        {L"軽井沢", {entry(L"軽井沢", L"PPL", L"JP", L"長野県", 20023), entry(L"軽井沢", L"PPL", L"JP", L"岩手県")}},
        {L"府中", {entry(L"府中", L"PPLA2", L"JP", L"東京都", 262790), entry(L"府中", L"PPL", L"JP", L"千葉県")}},
        {L"伊達", {entry(L"伊達", L"PPLA2", L"JP", L"福島県", 59625)}},
        {L"伊達市", {entry(L"伊達市", L"PPLA2", L"JP", L"北海道", 34898)}},
        {L"長岡", {entry(L"長岡", L"PPLA2", L"JP", L"京都府"), entry(L"長岡", L"PPL", L"JP", L"静岡県")}},
        {L"長岡市", {entry(L"長岡市", L"PPLA2", L"JP", L"新潟県", 266936)}},
        {L"中津", {entry(L"中津", L"PPL", L"JP", L"愛媛県"), entry(L"中津", L"PPL", L"JP", L"大阪府")}},
        {L"中津市", {entry(L"中津市", L"PPLA2", L"JP", L"大分県")}},
        {L"広島", {entry(L"広島", L"ISL", L"JP", L"香川県")}},
        {L"広島市", {entry(L"広島市", L"PPLA", L"JP", L"広島県", 1200754)}},
        {L"大村", {entry(L"大村", L"PPL", L"JP", L"群馬県"), entry(L"Dacun", L"PPL", L"CN", L"湖南", 900000)}},
        {L"大村市", {entry(L"大村市", L"PPLA2", L"JP", L"長崎県", 95397)}},
        {L"別府市", {entry(L"別府市", L"PPLA2", L"JP", L"大分県", 122643)}},
        {L"大府市", {entry(L"大府市", L"PPLA2", L"JP", L"愛知県", 93123)}},
        {L"奈良", {entry(L"奈良", L"PPL", L"JP", L"千葉県")}},
        {L"奈良市", {entry(L"奈良", L"PPLA", L"JP", L"奈良県", 367353)}},
        // A park, a longer name and a place abroad are not the city asked for.
        {L"白浜", {entry(L"白浜", L"PPL", L"JP", L"千葉県", 3000)}},
        {L"白浜市", {entry(L"白浜市", L"PRK", L"JP", L"和歌山県", 800000), entry(L"白浜市場", L"PPL", L"JP", L"大阪府", 800000),
            entry(L"白浜市", L"PPL", L"CN", L"浙江", 800000)}},
        {L"箱根町", {entry(L"箱根町", L"PPL", L"JP", L"神奈川県", 11293)}},
        {L"府中町", {entry(L"府中町", L"PPLA2", L"JP", L"広島県", 50746), entry(L"府中町", L"PPL", L"JP", L"大阪府")}},
        {L"川崎", {entry(L"川崎", L"PPL", L"JP", L"福岡県", 17324), entry(L"川崎", L"PPL", L"JP", L"神奈川県")}},
        {L"川崎市", {entry(L"川崎市", L"PPLA2", L"JP", L"神奈川県", 1538262)}},
        {L"パリ", {entry(L"パリ", L"PPLC", L"FR", L"イル・ド・フランス", 2138551)}},
        {L"ハルシュタット", {entry(L"ハルシュタット", L"PPL", L"AT", L"オーバーエスターライヒ州", 800)}},
        {L"上海", {entry(L"上海", L"PPLA", L"CN", L"上海", 24874500)}},
        {L"横浜市役所", {entry(L"横浜市役所", L"PRK", L"JP", L"神奈川県")}},
        // Larger ones further down do not count for a name that is asked as before.
        {L"中村町", {entry(L"中村町", L"PPL", L"JP", L"高知県", 100), entry(L"中村町", L"PPLA", L"JP", L"東京都", 900000)}},
        {L"バレンシア", {entry(L"バレンシア", L"PPLA", L"ES", L"バレンシア州", 800000), entry(L"バレンシア", L"PPLA", L"VE", L"カラボボ州", 1400000)}},
    };
    return all;
}
struct Chosen {
    std::wstring place; // "name region", empty when there is none.
    std::wstring asked; // "name/count" for each search, in order.
};
Chosen choose(std::wstring_view city) {
    Chosen result;
    const auto place = dx::weatherFindPlace(city, [&](const std::wstring& name, unsigned count) {
        result.asked += (result.asked.empty() ? L"" : L" ") + name + L"/" + std::to_wstring(count);
        std::wstring entries;
        if (const auto found = answers().find(name); found != answers().end())
            for (const auto& each : found->second) entries += (entries.empty() ? L"" : L",") + each;
        const auto text = entries.empty() ? std::wstring(L"{\"generationtime_ms\":0.1}") : L"{\"results\":[" + entries + L"]}";
        return dx::weatherPlaces(winrt::Windows::Data::Json::JsonObject::Parse(text));
    });
    if (place) result.place = place->name + L" " + place->region;
    return result;
}
void expect(std::wstring_view city, std::wstring_view place, std::wstring_view asked) {
    const auto found = choose(city);
    if (found.place == place && found.asked == asked) return;
    std::fprintf(stderr, "a city name chose another place or asked another way: %s -> %s [%s]\n",
        winrt::to_string(city).c_str(), winrt::to_string(found.place).c_str(), winrt::to_string(found.asked).c_str());
    std::exit(1);
}

void places() {
    // Short names that the service does not find, or answers with a village of the same name.
    expect(L"東京", L"東京都 東京都", L"東京/10 東京都/10");
    expect(L"大阪", L"大阪市 大阪府", L"大阪/10 大阪市/10");
    expect(L"京都", L"京都市 京都府", L"京都/10 京都市/10");
    expect(L"札幌", L"札幌市 北海道", L"札幌/10 札幌市/10");
    expect(L"那覇", L"那覇市 沖縄県", L"那覇/10 那覇市/10");
    expect(L"横浜", L"横浜市 神奈川県", L"横浜/10 横浜市/10");
    expect(L"福岡", L"福岡市 福岡県", L"福岡/10 福岡市/10");
    expect(L" 横浜　", L"横浜市 神奈川県", L"横浜/10 横浜市/10");
    expect(L"川崎", L"川崎市 神奈川県", L"川崎/10 川崎市/10");
    expect(L"長岡", L"長岡市 新潟県", L"長岡/10 長岡市/10");
    expect(L"広島", L"広島市 広島県", L"広島/10 広島市/10");
    expect(L"別府", L"別府市 大分県", L"別府/10 別府市/10");
    expect(L"大村", L"大村市 長崎県", L"大村/10 大村市/10");
    expect(L"大府", L"大府市 愛知県", L"大府/10 大府市/10");
    expect(L"奈良", L"奈良 奈良県", L"奈良/10 奈良市/10");
    expect(L"中津", L"中津市 大分県", L"中津/10 中津市/10"); // No population is told: the seat of a government.
    // A large place of the very name takes one search.
    expect(L"渋谷", L"渋谷 東京都", L"渋谷/10");
    expect(L"府中", L"府中 東京都", L"府中/10");
    // The larger one stays, where the longer name is a smaller city or nothing at all.
    expect(L"伊達", L"伊達 福島県", L"伊達/10 伊達市/10");
    expect(L"軽井沢", L"軽井沢 長野県", L"軽井沢/10 軽井沢市/10");
    expect(L"白浜", L"白浜 千葉県", L"白浜/10 白浜市/10");
    // A town is asked for only when nothing else was found.
    expect(L"箱根", L"箱根町 神奈川県", L"箱根/10 箱根市/10 箱根町/10");
    expect(L"存在しない", L"", L"存在しない/10 存在しない市/10 存在しない町/10");

    // Names with the ending and names of places abroad are asked once, as they are, as before.
    expect(L"横浜市", L"横浜市 神奈川県", L"横浜市/4");
    expect(L"東京都", L"東京都 東京都", L"東京都/4");
    expect(L"仙台市", L"", L"仙台市/4");
    expect(L"横浜市役所", L"横浜市役所 神奈川県", L"横浜市役所/10 横浜市役所市/10");
    expect(L"パリ", L"パリ イル・ド・フランス", L"パリ/4");
    expect(L"ハルシュタット", L"ハルシュタット オーバーエスターライヒ州", L"ハルシュタット/4");
    expect(L"New York", L"", L"New York/4");
    expect(L"上海", L"上海 上海", L"上海/10");
    expect(L"中村町", L"中村町 高知県", L"中村町/4");
    expect(L"バレンシア", L"バレンシア バレンシア州", L"バレンシア/4");

    // A prefecture after the name keeps to it.
    expect(L"横浜 青森県", L"横浜 青森県", L"横浜/100 横浜市/10");
    expect(L"横浜　神奈川県", L"横浜市 神奈川県", L"横浜/100 横浜市/10");
    expect(L"川崎 神奈川県", L"川崎市 神奈川県", L"川崎/100 川崎市/10");
    expect(L"伊達 北海道", L"伊達市 北海道", L"伊達/100 伊達市/10");
    expect(L"府中 東京都", L"府中 東京都", L"府中/100");
    expect(L"府中 広島県", L"府中町 広島県", L"府中/100 府中市/10 府中町/10");
    expect(L"府中 岩手県", L"", L"府中/100 府中市/10 府中町/10");
    expect(L"横浜市 神奈川県", L"横浜市 神奈川県", L"横浜市/100");

    // A search that fails leaves no choice: the village of the first answer would be another place.
    bool failed = false;
    try {
        dx::weatherFindPlace(L"横浜", [](const std::wstring& name, unsigned) {
            if (name == L"横浜市") throw std::runtime_error("no connection");
            return std::vector<dx::WeatherPlace>{{L"横浜", L"青森県", L"JP", L"PPL", 4412, 41, 141}};
        });
    } catch (const std::runtime_error&) {
        failed = true;
    }
    require(failed, "a failed search gave a place");

    const std::wstring_view named = dx::weatherNotFoundHint(L"仙台市"), example = dx::weatherNotFoundHint(L"府中 広島県");
    require(named.find(L"外して") != std::wstring_view::npos && example.find(L"大阪市") != std::wstring_view::npos &&
        dx::weatherNotFoundHint(L"") == example, "what to write instead");
}
}

int main() {
    winrt::init_apartment();
    places();
    using dx::weatherQuery;
    require(weatherQuery(35.689487, 139.691706) == L"latitude=35.68949&longitude=139.69171", "a place changed its query");
    require(weatherQuery(-90, -180) == L"latitude=-90.00000&longitude=-180.00000", "the edge of the map was refused");
    constexpr double huge = 1e300, infinite = std::numeric_limits<double>::infinity(),
        none = std::numeric_limits<double>::quiet_NaN();
    for (const double value : {90.001, -90.001, huge, -huge, infinite, -infinite, none})
        require(weatherQuery(value, 0).empty(), "a latitude outside the earth was used");
    for (const double value : {180.001, -180.001, huge, -huge, infinite, -infinite, none})
        require(weatherQuery(0, value).empty(), "a longitude outside the earth was used");

    require(dx::weatherNumber(21.5) == 22 && dx::weatherNumber(-3.4) == -3 && dx::weatherNumber(0) == 0,
        "a temperature was rounded differently");
    for (const double value : {100000., -100000., huge, -huge, infinite, -infinite, none})
        require(!dx::weatherNumber(value), "a number that no forecast can have was shown");
    std::puts("weather checks passed");
}
