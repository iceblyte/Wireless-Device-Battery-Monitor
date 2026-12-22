#include "../src/update_core.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace updates;

// One entry of GitHub's GET /repos/<Repository>/releases list.
std::string Release(const std::string& tag = "batteryhub-v1.0.10", const std::string& assets = "[]",
                    const std::string& extra = "") {
    return "{\"tag_name\":\"" + tag + "\",\"draft\":false,\"prerelease\":false,\"html_url\":\"https://github.com/" +
        Repository + "/releases/tag/" + tag + "\",\"assets\":" + assets + extra + "}";
}

std::string Asset(const std::string& version = "1.0.10") {
    const std::string tag = std::string(TagPrefix) + version;
    const std::string zip = std::string(TagPrefix) + version + "-windows-x64.zip";
    return std::string("{\"name\":\"") + zip + "\",\"state\":\"uploaded\",\"size\":42," +
        "\"digest\":\"sha256:" + std::string(64, 'a') + "\",\"browser_download_url\":\"https://github.com/" + Repository +
        "/releases/download/" + tag + "/" + zip + "\"}";
}

// SHA256SUMS.txt of the same release; both the zip and the checksum list are required to install.
std::string SumsAsset(const std::string& version = "1.0.10") {
    const std::string tag = std::string(TagPrefix) + version;
    return std::string("{\"name\":\"SHA256SUMS.txt\",\"state\":\"uploaded\",\"size\":200,") +
           "\"browser_download_url\":\"https://github.com/" + Repository + "/releases/download/" + tag +
           "/SHA256SUMS.txt\"}";
}

std::string Replace(std::string value, const std::string& before, const std::string& after) {
    auto p = value.find(before);
    assert(p != std::string::npos);
    value.replace(p, before.size(), after);
    return value;
}

int main() {
    Version current, candidate;
    assert(ParseVersion("1.0.9", current));
    assert(ParseVersion("v1.0.10", candidate) && Newer(candidate, current));
    assert(VersionText(candidate) == "1.0.10");
    assert(TagName(candidate) == std::string(TagPrefix) + "1.0.10");
    assert(PortableZipName(candidate) == std::string(TagPrefix) + "1.0.10-windows-x64.zip");
    assert(!Newer(current, candidate) && !Newer(current, current));
    for (const auto& invalid : { "", "v", "1", "1.2", "1.2.3.4", "1.2.3-beta", "1.2.3+build", "01.2.3",
                                "1.-2.3", "1.2.65536", "999999999999999.2.3", " 1.2.3", "1.2.3\n", "vv1.2.3" })
        assert(!ParseVersion(invalid, candidate));
    assert(ParseVersion("65535.65535.65535", candidate));
    std::string hex;
    assert(ValidDigest("sha256:" + std::string(64, 'A'), hex) && hex == std::string(64, 'a'));
    assert(!ValidDigest("sha256:" + std::string(64, 'g'), hex));
    assert(!ValidDigest(std::string(64, 'a'), hex));

    // sha256sum-style checksum list parsing ("<hex>  <name>" and "<hex> *<name>", CRLF tolerant).
    const std::string name = PortableZipName(candidate);
    assert(CheckSumFor(std::string(64, 'b') + "  " + name + "\n", name, hex) && hex == std::string(64, 'b'));
    assert(CheckSumFor(std::string(64, 'C') + " *" + name + "\r\n", name, hex) && hex == std::string(64, 'c'));
    assert(!CheckSumFor(std::string(64, 'b') + "  other.zip\n", name, hex));
    assert(!CheckSumFor(std::string(64, 'b') + "  " + name + "\n" + std::string(64, 'b') + "  " + name + "\n", name, hex));
    assert(!CheckSumFor(std::string(64, 'g') + "  " + name + "\n", name, hex));
    assert(!CheckSumFor("", name, hex));

    ReleaseInfo result;
    const auto validAssets = "[" + Asset() + "," + SumsAsset() + "]";
    const std::string valid = "[" + Release("batteryhub-v1.0.10", validAssets) + "]";
    assert(ParseReleases(valid, current, result) == ReleaseResult::Available && result.CanInstall());
    assert(result.version.patch == 10 && result.tag == "batteryhub-v1.0.10");
    assert(result.sha256 == std::string(64, 'a') && result.size == 42);
    assert(result.sumsSize == 200);
    assert(result.page == std::string("https://github.com/") + Repository + "/releases/tag/batteryhub-v1.0.10");
    assert(result.download == std::string("https://github.com/") + Repository +
        "/releases/download/batteryhub-v1.0.10/batteryhub-v1.0.10-windows-x64.zip");
    assert(result.sumsUrl == std::string("https://github.com/") + Repository +
        "/releases/download/batteryhub-v1.0.10/SHA256SUMS.txt");

    // Without the checksum list or the zip asset the update is shown but not installable.
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[" + Asset() + "]") + "]", current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[" + SumsAsset() + "]") + "]", current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases(Replace("[" + Release("batteryhub-v1.0.10", validAssets) + "]",
                                 "\"name\":\"SHA256SUMS.txt\",", "\"name\":\"SUMS.txt\","), current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases(Replace("[" + Release("batteryhub-v1.0.10", validAssets) + "]",
                                 "batteryhub-v1.0.10-windows-x64.zip", "BatteryHub-1.0.10-portable.zip"), current, result) ==
           ReleaseResult::Available && !result.CanInstall());

    // Wrong URL, too big, listed twice.
    assert(ParseReleases(Replace(valid, "/batteryhub-v1.0.10/SHA256SUMS.txt", "/batteryhub-v1.0.9/SHA256SUMS.txt"),
                         current, result) == ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases(Replace(valid, "\"size\":200", "\"size\":65537"), current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases(Replace(valid, "\"size\":42", "\"size\":0"), current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases(Replace(valid, "\"size\":42", "\"size\":104857601"), current, result) ==
           ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[" + Asset() + "," + SumsAsset() + "," + SumsAsset() + "]") + "]",
                         current, result) == ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[" + Asset() + "," + Asset() + "," + SumsAsset() + "]") + "]",
                         current, result) == ReleaseResult::Available && !result.CanInstall());

    // Releases of other applications in the shared repository are ignored.
    assert(ParseReleases("[" + Release("argus-v9.0.0", "[" + Asset() + "," + SumsAsset() + "]") + "]", current, result) ==
           ReleaseResult::NoUpdate);
    // Picks the newest batteryhub release, skipping drafts, prereleases and old versions.
    const std::string mixed = "[" +
        Release("argus-v9.0.0", "[]") + "," +
        Release("batteryhub-v1.0.8", validAssets) + "," +
        Release("batteryhub-v1.0.12", validAssets) + "," +
        Replace(Release("batteryhub-v1.0.13", validAssets), "\"draft\":false", "\"draft\":true") + "," +
        Replace(Release("batteryhub-v1.0.14", validAssets), "\"prerelease\":false", "\"prerelease\":true") + "," +
        Release("batteryhub-v1.0.11", validAssets) + "]";
    assert(ParseReleases(mixed, current, result) == ReleaseResult::Available && result.version.patch == 12);
    assert(ParseReleases("[" + Release("batteryhub-v1.0.9", validAssets) + "]", current, result) == ReleaseResult::NoUpdate);
    assert(ParseReleases("[" + Release("v1.0.10", validAssets) + "]", current, result) == ReleaseResult::NoUpdate);
    assert(ParseReleases(Replace(valid, "\"draft\":false", "\"draft\":true"), current, result) == ReleaseResult::NoUpdate);
    assert(ParseReleases(Replace(valid, "\"prerelease\":false", "\"prerelease\":true"), current, result) ==
           ReleaseResult::NoUpdate);
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10") + "]", current, result) == ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases("[]", current, result) == ReleaseResult::NoUpdate);

    // Strict JSON and strict metadata validation.
    assert(ParseReleases(Replace(valid, "\"draft\":false", "\"draft\":\"false\""), current, result) == ReleaseResult::Invalid);
    assert(ParseReleases(Replace(valid, "\"draft\":false", "\"draft\":false,\"draft\":false"), current, result) ==
           ReleaseResult::Invalid);
    assert(ParseReleases(Replace(valid, "https://github.com/", "https://github.com.evil/"), current, result) ==
           ReleaseResult::Invalid);
    assert(ParseReleases(valid + " x", current, result) == ReleaseResult::Invalid);
    assert(ParseReleases("{}", current, result) == ReleaseResult::Invalid);
    assert(ParseReleases(Release("batteryhub-v1.0.10", validAssets).substr(0, 20), current, result) ==
           ReleaseResult::Invalid);
    for (size_t cut = 0; cut < valid.size(); ++cut)
        assert(ParseReleases(valid.substr(0, cut), current, result) == ReleaseResult::Invalid);
    for (auto bad : { Replace(Asset(), "42", "42.0"), Replace(Asset(), "42", "-42"), Replace(Asset(), "42", "4.2e1"),
                      Replace(Asset(), "uploaded", "new"), Replace(Asset(), "sha256:", "md5:"),
                      Replace(Asset(), "https://github.com/", "http://github.com/") }) {
        assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[" + bad + "," + SumsAsset() + "]") + "]",
                             current, result) == ReleaseResult::Available && !result.CanInstall());
    }
    assert(ParseReleases(Replace(valid, "\"digest\":\"sha256:" + std::string(64, 'a') + "\"", "\"digest\":null"),
                         current, result) == ReleaseResult::Available && !result.CanInstall());
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]", ",\"note\":\"\\uD83D\\uDE00 \\u00e9\\n\"") + "]",
                         current, result) == ReleaseResult::Available);
    for (const auto& badString : { "\\uD800", "\\uDC00", "\\uD800\\u1234", "\\x", "\\uZZZZ" })
        assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]", std::string(",\"note\":\"") + badString + "\"") + "]",
                             current, result) == ReleaseResult::Invalid);
    for (const auto& badLiteral : { "tru", "falsee", "nil", "01", "-", "1.", "1e", "1e+", "+1" })
        assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]", std::string(",\"note\":") + badLiteral) + "]",
                             current, result) == ReleaseResult::Invalid);
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]", ",\"nested\":{\"array\":[null,true,false,1.2e+3]}") + "]",
                         current, result) == ReleaseResult::Available);
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]",
        ",\"deep\":" + std::string(33, '[') + "0" + std::string(33, ']')) + "]", current, result) == ReleaseResult::Invalid);
    assert(ParseReleases(std::string(MaxReleaseListBytes + 1, ' '), current, result) == ReleaseResult::Invalid);
    assert(ParseReleases("[" + Release("batteryhub-v1.0.10", "[]", ",\"note\":\"" + std::string("\xC0\x80", 2) + "\"") + "]",
                         current, result) == ReleaseResult::Invalid);

    assert(AllowedDownloadUrl(L"https://github.com/a"));
    assert(AllowedDownloadUrl(L"https://release-assets.githubusercontent.com/a?signature=x"));
    assert(AllowedDownloadUrl(L"https://objects.githubusercontent.com/a"));
    for (const auto* url : { L"http://github.com/a", L"https://github.com.evil/a", L"https://user@github.com/a",
                             L"https://github.com:443/a", L"https://github.com/a#x", L"https://github.com/a\r\nx" })
        assert(!AllowedDownloadUrl(url));
    assert(ScoopInstall(L"C:\\Users\\a\\scoop\\apps\\batteryhub\\current\\BatteryHub.exe"));
    assert(ScoopInstall(L"C:\\Users\\a\\SCOOP\\Apps\\BatteryHub\\1.1.2\\BatteryHub.exe"));
    assert(ScoopInstall(L"C:\\ProgramData\\scoop\\apps\\other-name\\current\\BatteryHub.exe"));
    assert(ScoopInstall(L"D:\\tools\\apps\\batteryhub\\current\\BatteryHub.exe"));  // custom SCOOP root
    assert(ScoopInstall(L"C:/Users/a/scoop/apps/batteryhub/current/BatteryHub.exe"));
    for (const auto* path : { L"C:\\Program Files\\BatteryHub\\BatteryHub.exe", L"C:\\Users\\a\\Downloads\\BatteryHub\\BatteryHub.exe",
                              L"D:\\tools\\apps\\other\\current\\BatteryHub.exe", L"C:\\scoop\\apps\\batteryhub\\BatteryHub.exe",
                              L"C:\\scoop\\apps\\batteryhub\\current\\sub\\BatteryHub.exe", L"" })
        assert(!ScoopInstall(path));
    std::puts("Update core tests passed (versions, strict JSON, release list, checksums and asset validation).");
}