#pragma once
#include "update/manifest.h"
#include <filesystem>
#include <functional>

namespace dx::update {
// Named points of the engine. Tests throw or damage files there; programs pass none.
using Fault = std::function<void(const char* point)>;
inline void reach(const Fault& fault, const char* point) { if (fault) fault(point); }

// The package is a ZIP whose entries are stored, not compressed: what is read is what is written, so
// a small download cannot unpack into a large one, and there is no decompressor to attack.
struct PackSource {
    std::wstring name;
    std::filesystem::path file;
};
bool writePackage(const std::filesystem::path& archive, const std::vector<PackSource>& sources, std::wstring& error);
// The entries of an archive with their sizes and hashes, for extractPackage when no signed manifest
// lists them. It shows only what the bytes are, never who made them. Names must be safe and differ by
// more than case, and the entries together stay within unpackedBytesLimit.
std::optional<std::vector<PackageFile>> listPackage(const std::filesystem::path& archive, std::wstring& error);
// Writes exactly the listed files into a directory that does not exist yet. Anything missing, extra,
// renamed, compressed, encrypted, of another size or hash fails the whole extraction.
bool extractPackage(const std::filesystem::path& archive, const std::vector<PackageFile>& files,
    const std::filesystem::path& destination, std::wstring& error, const Fault& fault = {});
// The listed files, with their sizes and hashes, are in the directory. Other files are not looked at.
bool verifyFiles(const std::filesystem::path& directory, const std::vector<PackageFile>& files, std::wstring& error);
// files.list of a version directory, so that it can be checked again before a rollback.
bool writeFileList(const std::filesystem::path& directory, const std::vector<PackageFile>& files);
std::optional<std::vector<PackageFile>> readFileList(const std::filesystem::path& directory);
// Size and hash of a file, for a manifest or a list.
std::optional<PackageFile> describeFile(const std::wstring& name, const std::filesystem::path& file);
}
