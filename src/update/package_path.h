#pragma once
#include <string_view>

namespace dx::update {
// Whether a name from a manifest or a package may be created below a version directory. Only
// printable ASCII and '/', so that one spelling names one file on every NTFS volume.
bool safePackagePath(std::wstring_view path);
}
