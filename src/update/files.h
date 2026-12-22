#pragma once
#include <filesystem>
#include <optional>
#include <string>

namespace dx::update {
// The whole of a small file. nullopt if it is missing, larger than the limit or cannot be read.
std::optional<std::string> readSmallFile(const std::filesystem::path& path, size_t limit);
bool fileExists(const std::filesystem::path& path);
bool isReparsePoint(const std::filesystem::path& path);
// Whether neither base nor anything from it down to path is a junction or another reparse point, so
// that a write below base stays below it. Parts that do not exist yet are fine. path must be below base.
bool noReparsePoints(const std::filesystem::path& base, const std::filesystem::path& path);
bool makeDirectories(const std::filesystem::path& path);
// Removes a tree without going into junctions or links: those are removed themselves.
// True when nothing is left.
bool removeTree(const std::filesystem::path& path);
// UTF-8 of UTF-16 and back. Empty for text that does not convert.
std::string utf8(const std::wstring& text);
std::wstring wide(const std::string& bytes);
}
