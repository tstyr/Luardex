#include "services/weather.h"
#include "services/weather_place.h"
#include "core/background.h"
#include "core/worker_apartment.h"
#include "core/storage.h"
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <chrono>
#include <mutex>

namespace dx {
using namespace winrt::Windows::Data::Json;
struct Weather::Data {
    mutable std::mutex mutex;
    HWND owner{};
    ULONGLONG next{}, generation{}, requested{};
    unsigned failures{};
    std::wstring city;
    Forecast forecast;
    // The values that are there stay.
    void failed() {
        forecast.stale=true;forecast.busy=false;forecast.notFound=false;
        failures=std::min(5u,failures+1);
        next=ticks()+weatherRetryDelay(false,failures);
    }
    // The service answered and knows no such name.
    void unknown() {
        forecast.stale=true;forecast.busy=false;forecast.notFound=true;
        failures=0;
        next=ticks()+weatherRetryDelay(true,failures);
    }
};
namespace {
struct HttpHandle {
    HINTERNET value;
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};
std::wstring queryEncode(std::wstring_view input) {
    const auto utf8 = winrt::to_string(input);
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring result;
    for (unsigned char byte : utf8) {
        if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9'))
            result += static_cast<wchar_t>(byte);
        else { result += L'%'; result += hex[byte >> 4]; result += hex[byte & 15]; }
    }
    return result;
}
JsonObject get(const wchar_t* server, const std::wstring& path) {
    HttpHandle session{WinHttpOpen(L"Luardex/0.1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    WinHttpSetTimeouts(session.value, 4000, 4000, 4000, 6000);
    HttpHandle connection{WinHttpConnect(session.value, server, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    HttpHandle request{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value || !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr))
        throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    DWORD status{}, size=sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200)
        throw winrt::hresult_error(E_FAIL);
    std::string bytes;
    char chunk[8192];
    const auto started=ticks();
    for (;;) {
        // The time limits above hold for each part. A server that sends a little at a time would never end.
        if(ticks()-started>30000)throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        // Asked first how much has come: a read waits until all that it asked for is there.
        DWORD ready{},read{};
        if (!WinHttpQueryDataAvailable(request.value, &ready)) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
        if (!ready) break;
        if (!WinHttpReadData(request.value, chunk, std::min<DWORD>(ready,sizeof(chunk)), &read)) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
        if (!read) break;
        if (bytes.size()+read>1024*1024) throw winrt::hresult_error(E_OUTOFMEMORY);
        bytes.append(chunk,read);
    }
    return JsonObject::Parse(winrt::to_hstring(bytes));
}
std::wstring weatherName(int code) {
    if (code==0) return L"快晴";
    if (code==1) return L"晴れ";
    if (code==2) return L"晴れ時々くもり";
    if (code==3) return L"くもり";
    if (code<=48) return L"霧";
    if (code<=57) return L"霧雨";
    if (code<=67) return L"雨";
    if (code<=77) return L"雪";
    if (code<=82) return L"にわか雨";
    if (code<=86) return L"にわか雪";
    return L"雷雨";
}
std::optional<int> numberAt(const JsonArray& values,uint32_t index) {
    if(!values||index>=values.Size()||values.GetAt(index).ValueType()!=JsonValueType::Number)return {};
    return weatherNumber(values.GetNumberAt(index));
}
std::optional<int> numberAt(const JsonObject& values,const wchar_t* key) {
    const auto value=values.TryLookup(key);
    if(!value||value.ValueType()!=JsonValueType::Number)return {};
    return weatherNumber(value.GetNumber());
}
std::optional<bool> daylightAt(std::optional<int> value) {
    if(value==0)return false;
    if(value==1)return true;
    return {};
}
Forecast fetch(const std::wstring& city) {
    // Only the name of a place is sent.
    const auto place=weatherFindPlace(city,[](const std::wstring& name,unsigned count){
        return weatherPlaces(get(L"geocoding-api.open-meteo.com",
            L"/v1/search?language=ja&count="+std::to_wstring(count)+L"&format=json&name="+queryEncode(name)));
    });
    if(!place){Forecast none;none.notFound=true;return none;}
    auto location=place->name;
    if(!place->region.empty() && place->region!=location) location+=L" · "+place->region;
    const auto coordinates=weatherQuery(place->latitude,place->longitude);
    if(coordinates.empty())throw winrt::hresult_error(E_INVALIDARG);
    auto json=get(L"api.open-meteo.com",L"/v1/forecast?"+coordinates+
        L"&timezone=auto&current=temperature_2m,weather_code,is_day&hourly=temperature_2m,weather_code,is_day,precipitation_probability&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&forecast_days=7");
    auto now=json.GetNamedObject(L"current");
    Forecast result;
    result.place=std::move(location);
    const auto observed=std::wstring(now.GetNamedString(L"time"));
    auto& reading=result.observation;
    reading.temperature=numberAt(now,L"temperature_2m");
    reading.code=numberAt(now,L"weather_code");
    reading.daylight=daylightAt(numberAt(now,L"is_day"));
    if(weatherCondition(reading.code))result.condition=weatherName(*reading.code);
    result.current=result.condition;
    if(reading.temperature){
        if(!result.current.empty())result.current+=L" ";
        result.current+=std::to_wstring(*reading.temperature)+L"°";
    }
    result.updated=observed;
    if(result.updated.size()>10) result.updated[10]=L' ';
    if(const auto day=json.GetNamedObject(L"daily",nullptr)){
        const auto dates=day.GetNamedArray(L"time",nullptr), maximum=day.GetNamedArray(L"temperature_2m_max",nullptr),
            minimum=day.GetNamedArray(L"temperature_2m_min",nullptr),rain=day.GetNamedArray(L"precipitation_probability_max",nullptr),
            codes=day.GetNamedArray(L"weather_code",nullptr);
        for(uint32_t i=0;dates&&i<std::min(dates.Size(),7u);++i){
            if(dates.GetAt(i).ValueType()!=JsonValueType::String)continue;
            const auto date=std::wstring(dates.GetStringAt(i));
            if(date.size()==10)result.days.push_back({date,numberAt(maximum,i),numberAt(minimum,i),numberAt(codes,i),numberAt(rain,i)});
        }
    }
    if(const auto hour=json.GetNamedObject(L"hourly",nullptr)){
        const auto times=hour.GetNamedArray(L"time",nullptr),temperatures=hour.GetNamedArray(L"temperature_2m",nullptr),
            codes=hour.GetNamedArray(L"weather_code",nullptr),probabilities=hour.GetNamedArray(L"precipitation_probability",nullptr),
            daylight=hour.GetNamedArray(L"is_day",nullptr);
        for(uint32_t i=0;times&&i<times.Size()&&result.hours.size()<8;++i){
            if(times.GetAt(i).ValueType()!=JsonValueType::String)continue;
            const auto stamp=std::wstring(times.GetStringAt(i));
            if(stamp.size()<16)continue;
            if(observed.size()>=13&&stamp.compare(0,13,observed,0,13)==0)reading.rain=numberAt(probabilities,i);
            else if(stamp>observed)result.hours.push_back({stamp.substr(11,5),{numberAt(temperatures,i),numberAt(codes,i),
                numberAt(probabilities,i),daylightAt(numberAt(daylight,i))}});
        }
    }
    return result;
}
}
Weather::Weather(HWND owner):data_(std::make_shared<Data>()) { data_->owner=owner; }
Weather::~Weather() { std::lock_guard lock(data_->mutex);data_->owner=nullptr; }
Forecast Weather::values() const { std::lock_guard lock(data_->mutex);return data_->forecast; }
void Weather::update(const std::wstring& city,bool force) {
    ULONGLONG generation{};
    {
        std::lock_guard lock(data_->mutex);
        auto now=ticks();
        const bool changed=city!=data_->city;
        if(changed) {
            data_->city=city;data_->forecast={};data_->failures=0;
            ++data_->generation;data_->next=0;data_->requested=0;
        }
        if(city.empty()||city.size()>80||data_->forecast.busy||
            (now<data_->next&&(!force||now-data_->requested<60000))){
            if(changed&&data_->owner)PostMessageW(data_->owner,WM_SERVICE,4,0);
            return;
        }
        data_->forecast.busy=true;data_->next=now+weatherRenewal;data_->requested=now;
        generation=++data_->generation;
        if(data_->owner)PostMessageW(data_->owner,WM_SERVICE,4,0);
    }
    if(!runInBackground(L"weather",[data=data_,city,generation]{
        Forecast next;
        try {
            const WorkerApartment apartment;
            next=fetch(city);
        } catch (...) {}
        std::lock_guard lock(data->mutex);
        if(!data->owner||generation!=data->generation)return;
        if(next.current.empty()) {
            if(next.notFound)data->unknown();
            else data->failed();
            log(next.notFound?L"Weather provider knows no place of the name":L"Weather provider lookup or request failed");
        } else {
            data->forecast=std::move(next);data->failures=0;
            data->forecast.fetched=std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            log(L"Weather provider current and forecast available; days="+std::to_wstring(data->forecast.days.size())+
                L", future hours="+std::to_wstring(data->forecast.hours.size()));
        }
        PostMessageW(data->owner,WM_SERVICE,4,0);
    })){
        std::lock_guard lock(data_->mutex);
        data_->failed();
        log(L"Weather request could not start");
        if(data_->owner)PostMessageW(data_->owner,WM_SERVICE,4,0);
    }
}
}
