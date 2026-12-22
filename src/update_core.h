#pragma once
#include <cstdint>
#include <string>

namespace updates {
constexpr std::uint64_t MaxDownloadBytes = 100ULL * 1024 * 1024;
constexpr std::uint64_t MaxReleaseListBytes = 4ULL * 1024 * 1024;
constexpr std::uint64_t MaxSumsBytes = 64ULL * 1024;
// All BatteryHub portable builds are published as assets of this repository:
//   release tag    batteryhub-v<MAJOR.MINOR.PATCH>
//   portable zip   batteryhub-v<MAJOR.MINOR.PATCH>-windows-x64.zip
//   checksums      SHA256SUMS.txt (sha256sum format)
constexpr const char* Repository = "iceblyte/portable-releases";
constexpr const char* TagPrefix = "batteryhub-v";

struct Version {
    unsigned major = 0, minor = 0, patch = 0;
};
bool ParseVersion(const std::string& text, Version& out);
bool Newer(const Version& candidate, const Version& current);
std::string VersionText(const Version& version);
std::string TagName(const Version& version);       // batteryhub-v<ver>
std::string PortableZipName(const Version& version);  // batteryhub-v<ver>-windows-x64.zip

struct ReleaseInfo {
    Version version;
    std::string tag, page, download, sha256;
    std::uint64_t size = 0;
    // SHA256SUMS.txt of the same release; both the zip and the checksum list are required to install.
    std::string sumsUrl;
    std::uint64_t sumsSize = 0;
    bool CanInstall() const {
        return !download.empty() && sha256.size() == 64 && size > 0 && size <= MaxDownloadBytes &&
               !sumsUrl.empty() && sumsSize > 0 && sumsSize <= MaxSumsBytes;
    }
};
enum class ReleaseResult { Invalid, NoUpdate, Available };
// Parses the GitHub releases list (GET /repos/<Repository>/releases) and picks the newest
// published, non-prerelease release whose tag is batteryhub-v<version> and newer than `current`.
// Releases of other apps in the shared repository are ignored.
ReleaseResult ParseReleases(const std::string& json, const Version& current, ReleaseInfo& out);
bool ValidDigest(const std::string& digest, std::string& hex);
bool AllowedDownloadUrl(const std::wstring& url);
// The lowercase hex SHA-256 listed for fileName in a sha256sum-style list ("<hex>  <name>" or
// "<hex> *<name>" per line). False unless exactly one well-formed line names it.
bool CheckSumFor(const std::string& sums, const std::string& fileName, std::string& hex);
// True when the executable runs from a Scoop app folder (...\scoop\apps\<app>\<version or current>\, or a custom
// Scoop root's ...\apps\batteryhub\...\). Scoop owns those files, so the app tells the user to run `scoop update`.
bool ScoopInstall(const std::wstring& executable);
struct CheckSchedule {
    std::uint64_t lastAttempt = 0, nextAutomatic = 0, retryAfter = 0;
    bool Due(std::uint64_t now) const;
    bool ManualAllowed(std::uint64_t now) const;
    void Finished(std::uint64_t now, bool success, std::uint64_t serverRetry = 0);
};
}