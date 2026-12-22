#pragma once
#include <filesystem>
#include <optional>
#include <string>

namespace dx::update {
// The whole of a small file. nullopt if it is missing, larger than the limit or cannot be read.
std::optional<std::string> readSmallFile(const std::filesystem::path& path, size_t limit);
bool fileExists(const std::filesystem::path& path);
}
