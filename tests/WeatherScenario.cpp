// What the weather service sends is turned into a query and numbers; none of it may end the program. Which place a
// city name means is checked with answers made here.
#include "services/weather.h"
#include "services/weather_place.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <algorithm>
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
        // Similar-sized or distant namesakes must not be selected without a prefecture.
        {L"中村町", {entry(L"中村町", L"PPL", L"JP", L"高知県", 100), entry(L"中村町", L"PPLA", L"JP", L"東京都", 900000)}},
        {L"品川区", {entry(L"品川区", L"PPL", L"JP", L"愛媛県", 422488)}},
        {L"中区", {entry(L"中区", L"PPL", L"JP", L"宮城県"), entry(L"中区", L"PPLL", L"JP", L"熊本県")}},
        {L"南区", {entry(L"南区", L"PPL", L"JP", L"宮城県"), entry(L"南区", L"PPLL", L"JP", L"福岡県")}},
        {L"日の出町", {entry(L"日の出町", L"PPL", L"JP", L"静岡県"), entry(L"日の出町", L"PPL", L"JP", L"神奈川県")}},
        {L"二宮町", {entry(L"二宮町", L"PPLX", L"JP", L"兵庫県")}},
        {L"福岡県", {entry(L"福岡県営春日公園", L"PRK", L"JP", L"福岡県")}},
        {L"利島村", {entry(L"利島村", L"PPL", L"JP", L"東京都", 327)}},
        {L"バレンシア", {entry(L"バレンシア", L"PPLA", L"ES", L"バレンシア州", 800000), entry(L"バレンシア", L"PPLA", L"VE", L"カラボボ州", 1400000)}},
        // For names that end like a division and are not found as they are.
        {L"仙台", {entry(L"仙台", L"PPLA", L"JP", L"宮城県", 1096704)}},
        {L"浜松", {entry(L"浜松", L"PPLA2", L"JP", L"静岡県", 791707), entry(L"浜松", L"PPL", L"JP", L"北海道")}},
        {L"市川", {entry(L"市川", L"PPLX", L"JP", L"千葉県", 496676), entry(L"市川", L"PPL", L"JP", L"青森県")}},
        {L"三鷹", {entry(L"三鷹", L"PPLA2", L"JP", L"東京都")}},
        {L"会津若松", {entry(L"会津若松　", L"PPLA2", L"JP", L"福島県", 118159)}},
        {L"金沢", {entry(L"金沢", L"PPL", L"JP", L"岩手県"), entry(L"金沢", L"PPLA", L"JP", L"石川県", 462361)}},
        {L"中原", {entry(L"中原", L"PPL", L"JP", L"東京都")}},
        {L"杉並", {entry(L"杉並", L"PPLX", L"JP", L"茨城県", 588354)}},
        {L"草津", {entry(L"草津", L"PPLA2", L"JP", L"滋賀県", 143913), entry(L"草津", L"PPL", L"JP", L"群馬県", 6255)}},
        {L"阿蘇", {entry(L"阿蘇", L"PPLA2", L"JP", L"熊本県", 27039), entry(L"阿蘇", L"PPLL", L"JP", L"熊本県")}},
        // Names that are not what the short or the cut name finds: places that tell no people, and namesakes.
        {L"品川町", {entry(L"品川町", L"PPL", L"JP", L"青森県")}},
        {L"白馬町", {entry(L"白馬町", L"PPL", L"JP", L"石川県")}},
        {L"三春町", {entry(L"三春町", L"PPL", L"JP", L"神奈川県")}},
        {L"双葉町", {entry(L"双葉町", L"PPL", L"JP", L"福島県", 6000), entry(L"双葉町", L"PPL", L"JP", L"北海道", 7000)}},
        {L"清水町", {entry(L"清水町", L"PPL", L"JP", L"北海道", 9784), entry(L"清水町", L"PPL", L"JP", L"静岡県")}},
        {L"大田", {entry(L"大田", L"PPL", L"JP", L"沖縄県"), entry(L"大田", L"PPL", L"JP", L"長野県")}},
        {L"大田市", {entry(L"大田市", L"PPL", L"JP", L"島根県", 34354)}},
        {L"太宰府", {entry(L"太宰府", L"PPLA2", L"JP", L"福岡県", 71022)}},
        {L"原市", {entry(L"原市", L"PPL", L"JP", L"群馬県")}},
        {L"坂市", {entry(L"坂市", L"PPL", L"JP", L"青森県")}},
        {L"関町", {entry(L"関町", L"PPL", L"JP", L"熊本県", 9000)}},
        {L"中島", {entry(L"中島", L"PPL", L"JP", L"石川県", 6000)}},
        {L"富山", {entry(L"富山", L"PPL", L"JP", L"福島県"), entry(L"富山", L"MT", L"JP", L"千葉県")}},
        {L"中野", {entry(L"中野", L"PPLA2", L"JP", L"東京都", 344880), entry(L"中野", L"PPLA2", L"JP", L"長野県", 42664)}},
        {L"高原", {entry(L"高原", L"PPL", L"JP", L"奈良県", 1156)}},
        {L"大井", {entry(L"大井", L"PPL", L"JP", L"埼玉県", 50593)}},
        {L"石川", {entry(L"石川", L"PPL", L"JP", L"沖縄県", 22412), entry(L"石川", L"PPL", L"JP", L"京都府")}},
        {L"長野", {entry(L"長野", L"PPLA", L"JP", L"長野県", 372760), entry(L"長野", L"PPL", L"JP", L"秋田県")}},
        {L"和歌山", {entry(L"和歌山市", L"PPLA", L"JP", L"和歌山県", 356729)}},
        {L"山梨", {entry(L"山梨", L"PPLA2", L"JP", L"山梨県", 33435)}},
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
    // Never more than three searches for one name.
    if (found.place == place && found.asked == asked && std::count(found.asked.begin(), found.asked.end(), L'/') <= 3) return;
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
    expect(L"横浜市役所", L"横浜市役所 神奈川県", L"横浜市役所/10 横浜市役所市/10");
    expect(L"パリ", L"パリ イル・ド・フランス", L"パリ/4");
    expect(L"ハルシュタット", L"ハルシュタット オーバーエスターライヒ州", L"ハルシュタット/4");
    expect(L"New York", L"", L"New York/4");
    expect(L"上海", L"上海 上海", L"上海/10");
    expect(L"箱根町", L"箱根町 神奈川県", L"箱根町/4");
    expect(L"利島村", L"利島村 東京都", L"利島村/4");
    expect(L"中村町", L"", L"中村町/4");
    expect(L"中村町 高知県", L"中村町 高知県", L"中村町/100");
    expect(L"品川区", L"", L"品川区/4 品川/10");
    expect(L"中区", L"", L"中区/4");
    expect(L"南区", L"", L"南区/4");
    expect(L"日の出町", L"", L"日の出町/4");
    expect(L"二宮町", L"", L"二宮町/4");
    expect(L"福岡県", L"福岡市 福岡県", L"福岡県/4 福岡/10 福岡市/10");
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

    // A name that ends like a division and is not found is asked once more without that character. A city or a
    // ward is a seat of a government or a large place.
    expect(L"仙台市", L"仙台 宮城県", L"仙台市/4 仙台/10");
    expect(L" 仙台市　", L"仙台 宮城県", L" 仙台市　/4 仙台/10");
    expect(L"浜松市", L"浜松 静岡県", L"浜松市/4 浜松/10");
    expect(L"府中市", L"府中 東京都", L"府中市/4 府中/10");
    expect(L"市川市", L"市川 千葉県", L"市川市/4 市川/10");
    expect(L"三鷹市", L"三鷹 東京都", L"三鷹市/4 三鷹/10");
    expect(L"会津若松市", L"会津若松 福島県", L"会津若松市/4 会津若松/10");
    expect(L"渋谷区", L"渋谷 東京都", L"渋谷区/4 渋谷/10");
    // Without a prefecture, a ward is looked for in 東京都 alone: elsewhere the name is another place.
    expect(L"金沢区", L"", L"金沢区/4 金沢/10");
    expect(L"中原区", L"", L"中原区/4 中原/10");
    expect(L"杉並区", L"", L"杉並区/4 杉並/10");
    // A town or a village is not the city of the same name, and has to have its people told.
    expect(L"軽井沢町", L"軽井沢 長野県", L"軽井沢町/4 軽井沢/10");
    expect(L"草津町", L"草津 群馬県", L"草津町/4 草津/10");
    // A village is cut short only where a prefecture is given: the namesakes are too often elsewhere.
    expect(L"阿蘇村", L"", L"阿蘇村/4");
    expect(L"中島村", L"", L"中島村/4");
    expect(L"中島村 石川県", L"中島 石川県", L"中島村/100 中島/100");
    expect(L"高原町", L"", L"高原町/4 高原/10"); // Too few people for a town: a hamlet of the name.
    // Towns that are not listed, where what is listed under the name is elsewhere.
    expect(L"大井町", L"", L"大井町/4");
    expect(L"東郷町", L"", L"東郷町/4");
    // 中野区 and 中野市 are listed alike, in two prefectures: a city of the name may be either.
    expect(L"中野市", L"", L"中野市/4 中野/10");
    expect(L"中野市 長野県", L"中野 長野県", L"中野市/100 中野/100");
    expect(L"中野区", L"中野 東京都", L"中野区/4 中野/10");
    // A prefecture is its capital or nothing.
    expect(L"長野県", L"長野 長野県", L"長野県/4 長野/10");
    expect(L"和歌山県", L"和歌山市 和歌山県", L"和歌山県/4 和歌山/10");
    expect(L"石川県", L"", L"石川県/4 石川/10");
    expect(L"山梨県", L"", L"山梨県/4 山梨/10");
    expect(L"大阪府", L"", L"大阪府/4 大阪/10");
    // A place abroad is not taken, and nothing is left to ask of a single character.
    expect(L"上海市", L"", L"上海市/4 上海/10");
    expect(L"市", L"", L"市/4");
    expect(L"津市", L"", L"津市/4");
    expect(L"仙台市 宮城県", L"仙台 宮城県", L"仙台市/100 仙台/100");
    expect(L"府中市 広島県", L"", L"府中市/100 府中/100");

    // What a longer name gives for a short one has to show that it is meant: a city by its government or its
    // people, a town by its people, in one prefecture, for two characters or more.
    expect(L"品川", L"", L"品川/10 品川市/10 品川町/10");
    expect(L"白馬", L"", L"白馬/10 白馬市/10 白馬町/10");
    expect(L"三春", L"", L"三春/10 三春市/10 三春町/10");
    expect(L"三春 神奈川県", L"三春町 神奈川県", L"三春/100 三春市/10 三春町/10");
    expect(L"双葉", L"", L"双葉/10 双葉市/10 双葉町/10");
    expect(L"双葉 福島県", L"双葉町 福島県", L"双葉/100 双葉市/10 双葉町/10");
    // A namesake elsewhere counts although it tells no people.
    expect(L"清水", L"", L"清水/10 清水市/10 清水町/10");
    // A city without the mark of a seat, with fewer people than a new city needs.
    expect(L"大田", L"大田市 島根県", L"大田/10 大田市/10");
    expect(L"原", L"", L"原/10 原市/10");
    expect(L"坂", L"", L"坂/10 坂市/10");
    expect(L"関", L"", L"関/10 関市/10");
    expect(L"原 群馬県", L"原市 群馬県", L"原/100 原市/10");
    expect(L"富山市", L"", L"富山市/4 富山/10");
    // The other city of the name is asked for where the one in the prefecture is listed without the ending.
    expect(L"伊達市 福島県", L"伊達 福島県", L"伊達市/100 伊達/100");
    // The prefecture can be written first.
    expect(L"神奈川県 横浜市", L"横浜市 神奈川県", L"横浜市/100");
    expect(L"青森県　横浜", L"横浜 青森県", L"横浜/100 横浜市/10");
    // Only the names of the prefectures are taken for one: 太宰府 ends like one.
    expect(L"福岡県 太宰府", L"太宰府 福岡県", L"太宰府/100");
    expect(L"太宰府 福岡県", L"太宰府 福岡県", L"太宰府/100");

    bool retryFailed = false;
    try {
        dx::weatherFindPlace(L"仙台市", [](const std::wstring& name, unsigned) -> std::vector<dx::WeatherPlace> {
            if (name == L"仙台") throw std::runtime_error("no connection");
            return {};
        });
    } catch (const std::runtime_error&) {
        retryFailed = true;
    }
    require(retryFailed, "a failed second search was taken for no place");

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
    // A hint does not ask to cut the name: that can lead to a place in another prefecture.
    const std::wstring_view plain = dx::weatherNotFoundHint(L"富山市"), qualified = dx::weatherNotFoundHint(L"富山市 富山県");
    require(plain.find(L"都道府県") != std::wstring_view::npos && plain.find(L"外して") == std::wstring_view::npos &&
        qualified.find(L"大きな市") != std::wstring_view::npos && dx::weatherNotFoundHint(L"富山県　富山市") == qualified &&
        dx::weatherNotFoundHint(L"") == plain, "what to write instead");

    // An entry that cannot be read is left out alone.
    bool partly = false;
    try {
        const auto text = L"{\"results\":[{\"admin1\":\"x\"},{\"name\":\"a\",\"population\":null},5,null," +
            entry(L"仙台", L"PPLA", L"JP", L"宮城県", 1096704) + L"]}";
        const auto places = dx::weatherPlaces(winrt::Windows::Data::Json::JsonObject::Parse(text));
        partly = places.size() == 1 && places.front().name == L"仙台";
    } catch (const winrt::hresult_error&) {}
    require(partly, "one broken entry took the answer with it");

    // Where nothing of an answer can be read, the search failed: that says nothing about the name.
    bool unreadable = false;
    try {
        dx::weatherPlaces(winrt::Windows::Data::Json::JsonObject::Parse(L"{\"results\":[{\"admin1\":\"x\"},5]}"));
    } catch (const winrt::hresult_error&) {
        unreadable = true;
    }
    require(unreadable && dx::weatherPlaces(winrt::Windows::Data::Json::JsonObject::Parse(L"{\"results\":[]}")).empty(),
        "an unreadable answer was taken for no place");

    require(dx::weatherRetryDelay(true, 0) >= dx::weatherRenewal && dx::weatherRetryDelay(false, 1) == 60000 &&
        dx::weatherRetryDelay(false, 5) == 960000, "how long to wait before the next request");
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
