#include "../src/zip_archive.h"
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> FromHex(const std::string& hex) {
    std::vector<std::uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        auto nibble = [](char c) -> unsigned {
            return c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                                                                                     : (unsigned)(c - 'A' + 10);
        };
        out.push_back((std::uint8_t)((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    }
    return out;
}

void Put16(std::vector<std::uint8_t>& out, unsigned v) {
    out.push_back((std::uint8_t)(v & 0xFF));
    out.push_back((std::uint8_t)((v >> 8) & 0xFF));
}
void Put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back((std::uint8_t)(v & 0xFF));
    out.push_back((std::uint8_t)((v >> 8) & 0xFF));
    out.push_back((std::uint8_t)((v >> 16) & 0xFF));
    out.push_back((std::uint8_t)((v >> 24) & 0xFF));
}

struct BuildEntry {
    std::string name;
    std::uint16_t method = 0;
    std::vector<std::uint8_t> payload;  // stored bytes or already-deflated bytes
    std::uint32_t crc = 0;
    std::uint32_t uncompressedSize = 0;
    std::uint16_t flags = 0;
};

std::vector<std::uint8_t> BuildZip(const std::vector<BuildEntry>& entries) {
    std::vector<std::uint8_t> out;
    struct Record { BuildEntry entry; std::uint32_t offset; };
    std::vector<Record> records;
    for (const auto& e : entries) {
        Record r{ e, (std::uint32_t)out.size() };
        records.push_back(r);
        Put32(out, 0x04034b50);
        Put16(out, 20);
        Put16(out, e.flags);
        Put16(out, e.method);
        Put16(out, 0);
        Put16(out, 0);
        Put32(out, e.crc);
        Put32(out, (std::uint32_t)e.payload.size());
        Put32(out, e.uncompressedSize);
        Put16(out, (unsigned)e.name.size());
        Put16(out, 0);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.payload.begin(), e.payload.end());
    }
    const std::uint32_t cdOffset = (std::uint32_t)out.size();
    for (const auto& r : records) {
        Put32(out, 0x02014b50);
        Put16(out, 20);
        Put16(out, 20);
        Put16(out, r.entry.flags);
        Put16(out, r.entry.method);
        Put16(out, 0);
        Put16(out, 0);
        Put32(out, r.entry.crc);
        Put32(out, (std::uint32_t)r.entry.payload.size());
        Put32(out, r.entry.uncompressedSize);
        Put16(out, (unsigned)r.entry.name.size());
        Put16(out, 0);
        Put16(out, 0);
        Put16(out, 0);
        Put16(out, 0);
        Put32(out, 0);
        Put32(out, r.offset);
        out.insert(out.end(), r.entry.name.begin(), r.entry.name.end());
    }
    const std::uint32_t cdSize = (std::uint32_t)out.size() - cdOffset;
    Put32(out, 0x06054b50);
    Put16(out, 0);
    Put16(out, 0);
    Put16(out, (unsigned)entries.size());
    Put16(out, (unsigned)entries.size());
    Put32(out, cdSize);
    Put32(out, cdOffset);
    Put16(out, 0);
    return out;
}

std::wstring TempDir() {
    wchar_t base[MAX_PATH];
    assert(GetTempPathW(ARRAYSIZE(base), base));
    std::wstring parent = std::wstring(base) + L"batteryhub";
    CreateDirectoryW(parent.c_str(), nullptr);
    std::wstring target = parent + L"\\zip-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(target.c_str(), nullptr);
    return target;
}

void RemoveTree(const std::wstring& path) {
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) {
                std::wstring child = path + L"\\" + fd.cFileName;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(child);
                else DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

bool WriteBytes(const std::wstring& path, const std::vector<std::uint8_t>& bytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size();
    CloseHandle(h);
    return ok != FALSE;
}

std::string ReadText(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(h != INVALID_HANDLE_VALUE);
    LARGE_INTEGER size{};
    assert(GetFileSizeEx(h, &size) && size.QuadPart <= 1024 * 1024);
    std::string out((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    if (size.QuadPart) assert(ReadFile(h, out.data(), (DWORD)out.size(), &read, nullptr) && read == out.size());
    CloseHandle(h);
    return out;
}

BuildEntry StoredEntry(const std::string& name, const std::string& content) {
    BuildEntry e;
    e.name = name;
    e.method = 0;
    e.payload.assign(content.begin(), content.end());
    e.crc = ziparchive::Crc32(e.payload.data(), e.payload.size());
    e.uncompressedSize = (std::uint32_t)e.payload.size();
    return e;
}

}  // namespace

int main() {
    // CRC-32 standard check value.
    const char check[] = "123456789";
    assert(ziparchive::Crc32((const std::uint8_t*)check, 9) == 0xCBF43926u);

    // RFC 1951 fixed-Huffman block for "hello".
    std::vector<std::uint8_t> inflated;
    const auto helloDeflate = FromHex("cb48cdc9c90700");
    assert(ziparchive::InflateRaw(helloDeflate.data(), helloDeflate.size(), inflated, 64));
    assert(std::string(inflated.begin(), inflated.end()) == "hello");
    assert(!ziparchive::InflateRaw(helloDeflate.data(), helloDeflate.size(), inflated, 4));  // maxBytes limit
    assert(!ziparchive::InflateRaw(helloDeflate.data(), helloDeflate.size() - 1, inflated, 64));
    const std::uint8_t reservedBlock[] = { 0x07 };  // BFINAL=1, BTYPE=3 (reserved)
    assert(!ziparchive::InflateRaw(reservedBlock, 1, inflated, 64));

    // Dynamic-Huffman raw DEFLATE stream (RFC 1951 BTYPE=2), generated with zlib for the text below.
    std::string expected;
    for (int i = 0; i < 120; ++i) {
        char line[128];
        std::snprintf(line, sizeof(line), "line %03d: The quick brown fox jumps over the lazy dog %d\n", i, (i * 7) % 97);
        expected += line;
    }
    assert(expected.size() == 6826);
    const auto dynamicDeflate = FromHex(
        "9dd8497253411006e1bd4ff18ea0eaeaea8173700106010663818d994e0f1190dea7d68a7ff745eb55deddde9f8fd3e9f4e278"
        "f9e17c7c7dba7df3e978fd70f9717fbcbbfc3c3e3e7dfef2785cbe9f1f8e6f7f7fbe7bf5fbd7f1f6f2fe38dddcfddb85db4d76"
        "cdeda2334c376cc1b0cbe162586e98c570b8616f0ca71c6e86cb0d6b30dc6e38f2ff30a49b099cb070901352ce424e48391b392"
        "1e53cef241cc0857413800be9a6012ea49b06b8906e12704dbae9806bd24d01ae493705b826dd0cc035e96602a7493813394dc"
        "a59c86952ce464eb372d84938804be9260097d24d035c4a3709b8946e127029dd74c0a57453804be9a60097d2cd005c4a37133"
        "829e14ce474296721a74b391b39ddca6127e104e2bafda3425c97701ae2ba849388eb124e22ae4b381d715dc229c4958453882"
        "b096720ae249c899c927216724aca59c829296723a7ecc7313b09271057124e20ae249c86b821e124e2868493881b124e47dc9"
        "0700a7143c219881b12ce40dc907026728694b39033a49c859c613f729033ed93c34ec209c44d7b8e236eda731c7153c249c44"
        "d09a7236eda17077153c229c44d0967206eda731c71cb9ee3c85952ce42ceb2e73872963dc791b3ec93c34ec209c42d09a7216"
        "ed97b1c714bc249c42d09a7236edb7b1c71dbdee388db12ce40dcb6f738e2b6bdc791b36dc841ce96723672f6bc2ec7ee755d8"
        "eddfbba1c1bb61b9363c38663726cd8724c8e0d5b8ec9b161cb3139366c3926c7862dc7e4d8b0e5981c1bb61c9363c39663726"
        "cd8724c8e0d5b8e9f77edaa1c1bb61b9363c37663726cd8704c8e0d5b8ec9b161cb3139366c3926c7862dc7356ffe00");
    assert(ziparchive::InflateRaw(dynamicDeflate.data(), dynamicDeflate.size(), inflated, expected.size()));
    assert(inflated.size() == expected.size() && memcmp(inflated.data(), expected.data(), expected.size()) == 0);
    assert(ziparchive::Crc32(inflated.data(), inflated.size()) == 0x7e52483fu);
    assert(!ziparchive::InflateRaw(dynamicDeflate.data(), dynamicDeflate.size(), inflated, expected.size() - 1));

    const std::wstring root = TempDir();
    const std::wstring zip = root + L"\\sample.zip";
    const std::wstring dest = root + L"\\out";

    // Stored + deflated entries, nested folders.
    const std::string top = "batteryhub-v1.1.5-windows-x64/";
    BuildEntry dirEntry;
    dirEntry.name = top;
    BuildEntry nestedDir;
    nestedDir.name = top + "nested/";
    BuildEntry deflated;
    deflated.name = top + "BatteryHub.exe";
    deflated.method = 8;
    deflated.payload = dynamicDeflate;
    deflated.crc = 0x7e52483fu;
    deflated.uncompressedSize = (std::uint32_t)expected.size();
    const std::string storedText = "portable data fixture\nline two\n";
    const auto archive = BuildZip({
        dirEntry,
        nestedDir,
        StoredEntry(top + "LICENSE.txt", storedText),
        deflated,
        StoredEntry(top + "nested/notes.txt", "nested"),
    });
    assert(WriteBytes(zip, archive));

    std::vector<ziparchive::Entry> entries;
    std::string error;
    assert(ziparchive::List(zip, entries, error));
    assert(entries.size() == 5);
    assert(entries[0].IsDirectory() && entries[0].name == top);
    assert(entries[2].name == top + "LICENSE.txt" && entries[2].method == 0 && entries[2].uncompressedSize == storedText.size());
    assert(entries[3].method == 8 && entries[3].uncompressedSize == expected.size());
    assert(ziparchive::ExtractAll(zip, dest, error));
    assert(ReadText(dest + L"\\batteryhub-v1.1.5-windows-x64\\LICENSE.txt") == storedText);
    assert(ReadText(dest + L"\\batteryhub-v1.1.5-windows-x64\\nested\\notes.txt") == "nested");
    {
        std::string exeText = ReadText(dest + L"\\batteryhub-v1.1.5-windows-x64\\BatteryHub.exe");
        assert(exeText == expected);
    }

    // Corrupt CRC in both headers is detected before the file is written.
    auto badCrc = BuildZip({ StoredEntry(top + "a.txt", "abc") });
    for (size_t i = 0; i + 4 <= badCrc.size(); ++i) {
        if (badCrc[i] == 0x50 && badCrc[i + 1] == 0x4b && badCrc[i + 2] == 0x01 && badCrc[i + 3] == 0x02) {
            badCrc[i + 16] ^= 0xFF;
        }
        if (badCrc[i] == 0x50 && badCrc[i + 1] == 0x4b && badCrc[i + 2] == 0x03 && badCrc[i + 3] == 0x04) {
            badCrc[i + 14] ^= 0xFF;
        }
    }
    assert(WriteBytes(zip, badCrc));
    const std::wstring badDest = root + L"\\badout";
    assert(!ziparchive::ExtractAll(zip, badDest, error));
    assert(error == "ZIP entry checksum mismatch");

    // Path traversal and absolute names are refused.
    for (const std::string unsafe : { "../evil.txt", "a/../../evil.txt", "/abs.txt", "C:/evil.txt", "a\\b.txt",
                                       "dir./file.txt", "trailing /file.txt", "bad|name.txt", "bad:name.txt" }) {
        assert(WriteBytes(zip, BuildZip({ StoredEntry(unsafe, "x") })));
        std::vector<ziparchive::Entry> listed;
        assert(ziparchive::List(zip, listed, error));
        assert(!ziparchive::ExtractAll(zip, dest, error));
        assert(error == "unsafe ZIP entry name");
        assert(GetFileAttributesW((root + L"\\evil.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    }

    // Encryption flag, unsupported method, ZIP64 marker, truncated archive, missing file.
    auto encrypted = BuildZip({ StoredEntry(top + "a.txt", "abc") });
    for (size_t i = 0; i + 4 <= encrypted.size(); ++i) {
        if (encrypted[i] == 0x50 && encrypted[i + 1] == 0x4b && encrypted[i + 2] == 0x03 && encrypted[i + 3] == 0x04)
            encrypted[i + 6] |= 0x01;
        if (encrypted[i] == 0x50 && encrypted[i + 1] == 0x4b && encrypted[i + 2] == 0x01 && encrypted[i + 3] == 0x02)
            encrypted[i + 8] |= 0x01;
    }
    assert(WriteBytes(zip, encrypted));
    assert(!ziparchive::List(zip, entries, error) && error == "encrypted ZIP entries are not supported");

    auto unsupported = BuildZip({ StoredEntry(top + "a.txt", "abc") });
    for (size_t i = 0; i + 4 <= unsupported.size(); ++i) {
        if (unsupported[i] == 0x50 && unsupported[i + 1] == 0x4b && unsupported[i + 2] == 0x03 && unsupported[i + 3] == 0x04) {
            unsupported[i + 8] = 12;  // local method field
        }
        if (unsupported[i] == 0x50 && unsupported[i + 1] == 0x4b && unsupported[i + 2] == 0x01 && unsupported[i + 3] == 0x02) {
            unsupported[i + 10] = 12;  // central method field
        }
    }
    assert(WriteBytes(zip, unsupported));
    assert(!ziparchive::List(zip, entries, error) && error == "unsupported ZIP compression method");

    auto notZip = std::vector<std::uint8_t>(100, 0x41);
    assert(WriteBytes(zip, notZip));
    assert(!ziparchive::List(zip, entries, error));
    assert(!ziparchive::ExtractAll(zip, dest, error));
    assert(!ziparchive::List(zip + L".missing", entries, error));

    RemoveTree(root);
    std::puts("ZIP archive tests passed (stored/DEFLATE extraction, CRC, traversal and format validation).");
}