#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Minimal, self-contained ZIP reader for the portable update archive: stored (0) and
// raw DEFLATE (8) entries, CRC-32 and size verification, no encryption, no ZIP64.
// Keeping this in-tree avoids a zlib dependency on every MinGW toolchain used to build.
namespace ziparchive {

struct Entry {
    std::string name;  // forward slashes, as stored in the archive
    std::uint32_t method = 0;
    std::uint32_t crc32 = 0;
    std::uint64_t compressedSize = 0;
    std::uint64_t uncompressedSize = 0;
    std::uint64_t dataOffset = 0;  // absolute offset of the entry payload in the file

    bool IsDirectory() const { return !name.empty() && name.back() == '/'; }
};

constexpr std::uint64_t MaxTotalUncompressed = 512ULL * 1024 * 1024;

// Reads and validates the central directory of zipPath.
bool List(const std::wstring& zipPath, std::vector<Entry>& entries, std::string& error);

// Extracts every entry below destDir. Entry names must be relative, Windows-safe paths
// (no drive letter, no leading slash, no ".." component); the archive must not be
// encrypted or ZIP64; each file's inflated size and CRC-32 are verified.
bool ExtractAll(const std::wstring& zipPath, const std::wstring& destDir, std::string& error);

// Inflates a raw DEFLATE stream (RFC 1951). Fails on malformed input or when the
// result would exceed maxBytes. `out` receives the inflated bytes.
bool InflateRaw(const std::uint8_t* in, size_t inSize, std::vector<std::uint8_t>& out, size_t maxBytes);

std::uint32_t Crc32(const std::uint8_t* data, size_t size);

}  // namespace ziparchive