#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace dx {
// Manifests and registry metadata accept leading zeroes, including in minHostVersion.
// Dot-separated numbers of up to six digits. A missing fourth number counts as zero.
inline std::optional<std::array<unsigned,4>> pluginVersionParts(std::wstring_view version,bool allowFourth=false) {
    std::array<unsigned,4> numbers{};
    int parts=1,digits=0;
    for(const wchar_t c:version){
        if(c>=L'0'&&c<=L'9'){
            if(++digits>6)return std::nullopt;
            auto& number=numbers[static_cast<std::size_t>(parts-1)];
            number=number*10+static_cast<unsigned>(c-L'0');
        }else if(c==L'.'&&digits&&parts<(allowFourth?4:3)){++parts;digits=0;}
        else return std::nullopt;
    }
    if(parts<3||!digits)return std::nullopt;
    return numbers;
}
}
