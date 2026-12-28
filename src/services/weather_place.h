#pragma once
// Which place a city name means. The search finds no 東京 or 大阪 as they are commonly written, and answers 横浜 with
// a village of that name. The caller gives the search, so nothing here communicates.
#include "services/weather.h"
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
struct WeatherPlace {
    std::wstring name, region, country, kind; // kind is the feature code of GeoNames, such as PPLA or PPL.
    double population{}, latitude{}, longitude{}; // The population is 0 where the service does not say it.
};

// The places of one answer of the search, in its order.
inline std::vector<WeatherPlace> weatherPlaces(const winrt::Windows::Data::Json::JsonObject& answer) {
    std::vector<WeatherPlace> places;
    if(!answer.HasKey(L"results"))return places;
    constexpr double none=std::numeric_limits<double>::quiet_NaN();
    const auto results=answer.GetNamedArray(L"results");
    for(const auto& entry:results){
        try{
            const auto place=entry.GetObject();
            places.push_back({std::wstring(place.GetNamedString(L"name")),std::wstring(place.GetNamedString(L"admin1",L"")),
                std::wstring(place.GetNamedString(L"country_code",L"")),std::wstring(place.GetNamedString(L"feature_code",L"")),
                place.GetNamedNumber(L"population",0),place.GetNamedNumber(L"latitude",none),place.GetNamedNumber(L"longitude",none)});
        }catch(const winrt::hresult_error&){
            // An entry without a name, or with another kind of value, is left out. The others are as good without it.
        }
    }
    // With nothing to read in an answer that has entries, the search failed: that says nothing about the name.
    if(places.empty()&&results.Size())throw winrt::hresult_error(E_INVALIDARG);
    return places;
}

// Katakana or Latin letters alone are how places abroad are usually written.
inline bool weatherJapaneseName(std::wstring_view name) {
    bool japanese=false;
    for(const wchar_t c:name){
        const bool kanji=(c>=0x3400&&c<=0x9fff)||(c>=0xf900&&c<=0xfaff)||c==L'々';
        const bool hiragana=c>=0x3041&&c<=0x309f,katakana=c>=0x30a0&&c<=0x30ff;
        if(!kanji&&!hiragana&&!katakana)return false;
        japanese=japanese||kanji||hiragana;
    }
    return japanese;
}

// A Japanese name without the 市 or other suffix that identifies the division.
inline bool weatherShortName(std::wstring_view name) {
    // These are whole names of cities although they end like a division, and are not found as they are.
    for(const auto* city:{L"京都",L"別府",L"大村",L"大府"})
        if(name==city)return true;
    return weatherJapaneseName(name)&&std::wstring_view(L"市都府県区町村").find(name.back())==std::wstring_view::npos;
}

// Whether a place listed without the last character of the typed name can be the division that name says. Hamlets of
// the same name are all over the country, so the place has to show that it is that kind of place.
inline bool weatherDivisionPlace(const WeatherPlace& place,std::wstring_view typed,bool anyPrefecture) {
    if(place.country!=L"JP"||!place.kind.starts_with(L"PPL"))return false;
    const auto stem=typed.substr(0,typed.size()-1);
    const bool capital=place.kind==L"PPLA"||place.kind==L"PPLC",seat=capital||place.kind==L"PPLA2"; // Of a city or more.
    switch(typed.back()){
    case L'都': case L'府': case L'県': // The capital of that very prefecture, listed with or without 市.
        return capital&&place.region==typed&&(place.name==stem||place.name==std::wstring(stem)+L"市");
    case L'市': return place.name==stem&&(seat||place.population>=100000);
    case L'区': // Wards of other cities are not listed, so what is found outside 東京都 is another place.
        return place.name==stem&&(seat||place.population>=100000)&&(!anyPrefecture||place.region==L"東京都");
    // 町 and 村. A city of the name is not meant, and hamlets have fewer people than the towns that are listed.
    default: return place.name==stem&&!seat&&place.population>=5000;
    }
}

// GeoNames also uses names such as 日の出町 for neighborhoods. A full name needs evidence that the
// result is the administrative place meant by the query, even when the spelling matches.
inline bool weatherNamedDivision(const WeatherPlace& place,std::wstring_view name,std::wstring_view region) {
    if(place.country!=L"JP"||!place.kind.starts_with(L"PPL")||weatherTrimmed(place.name)!=name)return false;
    if(weatherPrefecture(name))
        return place.region==name&&(place.kind==L"PPLA"||place.kind==L"PPLC");
    if(!region.empty())return place.region==region;
    if(!weatherPrefecture(place.region))return false;
    const bool seat=place.kind.starts_with(L"PPLA")||place.kind==L"PPLC";
    switch(name.back()){
    case L'市': return seat||place.population>0;
    case L'区': return place.region==L"東京都"&&(seat||place.population>=100000);
    default: return seat||place.population>0;
    }
}

// search(name, count) gives what the service finds for a name, best first. A Japanese administrative
// name may also be listed without its suffix. A short Japanese name takes at most two searches more. A prefecture
// before or after a space, as in "横浜 青森県", keeps only the places there. Empty when there is no place: without
// a prefecture, a place that does not show it is the one meant is left alone rather than taken from another. What
// a search throws goes to the caller: without its answer the choice could fall on another town.
template<class Search>
std::optional<WeatherPlace> weatherFindPlace(std::wstring_view city,Search&& search) {
    const auto written=weatherCityName(city);
    const auto name=written.name,region=written.region;
    const bool shortName=weatherShortName(name);
    const bool prefecture=weatherPrefecture(name);
    const bool division=!shortName&&!name.empty()&&(prefecture||
        (std::wstring_view(L"市区町村").find(name.back())!=std::wstring_view::npos&&weatherJapaneseName(name.substr(0,name.size()-1))));
    const auto divided=[&]()->std::optional<WeatherPlace>{
        // The search wants two characters or more.
        if(name.size()<3||std::wstring_view(L"市都府県区町村").find(name.back())==std::wstring_view::npos)return std::nullopt;
        // A village cut short is too often a namesake in another prefecture.
        if(region.empty()&&name.back()==L'村')return std::nullopt;
        // 大井町 and 東郷町 are not listed; what is listed under 大井 and 東郷 is in another prefecture.
        if(region.empty()&&(name==L"大井町"||name==L"東郷町"))return std::nullopt;
        std::optional<WeatherPlace> best;
        bool elsewhere{};
        for(auto& place:search(std::wstring(name.substr(0,name.size()-1)),region.empty()?10u:100u)){
            place.name=std::wstring(weatherTrimmed(place.name)); // 会津若松 is listed with a space after it.
            if((region.empty()||place.region==region)&&weatherDivisionPlace(place,name,region.empty())){
                elsewhere=elsewhere||(best&&best->region!=place.region);
                if(!best||place.population>best->population)best=std::move(place);
            }
        }
        // Two prefectures have such a place, as 中野 for 中野市: which one is meant cannot be told.
        if(elsewhere)best.reset();
        return best;
    };
    if(division){
        const auto found=search(std::wstring(region.empty()?city:name),region.empty()?4u:100u);
        const WeatherPlace* first{};
        for(const auto& place:found){
            if(!weatherNamedDivision(place,name,region))continue;
            if(first&&first->region!=place.region)return std::nullopt;
            if(!first)first=&place;
        }
        if(first)return *first;
        // A misleading full name supplies no reason to pick another prefecture for a town or village.
        if(region.empty()&&!found.empty()&&(name.back()==L'町'||name.back()==L'村'))return std::nullopt;
        if(auto place=divided())return place;
        // Some capitals, such as 福岡市, are indexed only with 市 and aren't in the stem search.
        if(prefecture&&!found.empty()&&region.empty()){
            const auto stem=name.substr(0,name.size()-1);
            for(auto& place:search(std::wstring(stem)+L"市",10u))
                if(weatherDivisionPlace(place,name,true))return std::move(place);
        }
        return std::nullopt;
    }
    if(region.empty()&&!shortName){
        auto found=search(std::wstring(city),4u);
        if(found.empty())return divided();
        return std::move(found.front());
    }
    const auto within=[&](const WeatherPlace& place){return region.empty()||place.region==region;};
    // A prefecture can be far down the list of places of the same name.
    const std::vector<WeatherPlace> found=search(std::wstring(name),region.empty()?10u:100u);
    const auto first=std::find_if(found.begin(),found.end(),within);
    // A large place of the very name is the one meant.
    if(first!=found.end()&&(!shortName||first->population>=100000))return *first;
    if(!shortName)return divided();

    const auto town=[](const WeatherPlace& place){return place.country==L"JP"&&place.kind.starts_with(L"PPL");};
    const auto seat=[](const WeatherPlace& place){return place.kind.starts_with(L"PPLA")||place.kind==L"PPLC";};
    std::vector<WeatherPlace> longer;
    // Without a prefecture, what the longer name gives has to show that it is what the name means.
    const auto searchAs=[&](const wchar_t* ending,auto&& likely){
        const auto full=std::wstring(name)+ending;
        for(auto& place:search(full,10u))
            // Some cities are listed without the ending, such as 奈良.
            if(town(place)&&(place.name==full||place.name==name)&&within(place)&&(!region.empty()||likely(place)))
                longer.push_back(std::move(place));
    };
    searchAs(name==L"東京"?L"都":L"市",
        // Some cities are listed without the mark of a seat, also small ones. A hamlet called 市 tells no people.
        [&](const WeatherPlace& place){return seat(place)||place.population>=5000;});
    // A town of one character, or of a name that two prefectures have, is not guessed.
    if(longer.empty()&&first==found.end()&&(!region.empty()||name.size()>=2)){
        searchAs(L"町",[](const WeatherPlace&){return true;});
        if(region.empty()){
            // A namesake in another prefecture counts also where it tells no people.
            const auto other=[&](const WeatherPlace& place){return place.region!=longer.front().region;};
            if(std::any_of(longer.begin(),longer.end(),other))longer.clear();
            std::erase_if(longer,[](const WeatherPlace& place){return place.population<5000;});
        }
    }
    // The most people; the seat of a government where that does not tell.
    const WeatherPlace* best{};
    const auto consider=[&](const WeatherPlace& place){
        if(!best||place.population>best->population||(place.population==best->population&&seat(place)&&!seat(*best)))
            best=&place;
    };
    for(const auto& place:longer)consider(place);
    // Of the very name, the first one as before, and others only where they are towns of Japan.
    for(auto at=first;at!=found.end();++at)
        if(within(*at)&&(at==first||town(*at)))consider(*at);
    if(!best)return std::nullopt;
    return *best;
}
}
