#pragma once
#include <windows.h>
#include <string>

namespace dx {
HRESULT defaultVolume(float& volume, bool& muted, const float* setVolume = nullptr, const bool* setMute = nullptr);
}
