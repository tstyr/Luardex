#pragma once
// What the weather panel keeps (panels/weather_ui.cpp).
#include "app/panels/weather_art.h"
#include "app/panels/weather_chart.h"
#include "core/common.h"
#include "services/weather.h"
#include <chrono>
#include <memory>
#include <optional>

namespace dx {

struct WeatherHourSlide {
    double from{},position{};
    std::chrono::steady_clock::time_point started;
};

struct WeatherUi {
    Forecast forecast;
    HFONT temperatureFont{};
    int hourOffset{},wheelRemainder{};
    std::optional<WeatherHourSlide> hourSlide;
    std::unique_ptr<WeatherArt> art;
    std::unique_ptr<WeatherChart> chart;
};

} // namespace dx
