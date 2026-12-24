// What the weather service sends is turned into a query and numbers; none of it may end the program.
#include "services/weather.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}
}

int main() {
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
