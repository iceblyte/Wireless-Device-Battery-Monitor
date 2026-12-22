#include "zip_archive.h"

#include <windows.h>

#include <cstring>
#include <mutex>

namespace ziparchive {
namespace {

std::uint16_t U16(const std::uint8_t* p) { return (std::uint16_t)(p[0] | (p[1] << 8)); }
std::uint32_t U32(const std::uint8_t* p) {
    return (std::uint32_t)p[0] | ((std::uint32_t)p[1] << 8) | ((std::uint32_t)p[2] << 16) | ((std::uint32_t)p[3] << 24);
}

bool ReadWholeFile(const std::wstring& path, std::vector<std::uint8_t>& data, std::string& error) {
    data.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "cannot open archive";
        return false;
    }
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || (std::uint64_t)size.QuadPart > 256ULL * 1024 * 1024) {
        CloseHandle(file);
        error = "archive size is invalid";
        return false;
    }
    data.resize((size_t)size.QuadPart);
    size_t offset = 0;
    while (offset < data.size()) {
        DWORD read = 0;
        if (!ReadFile(file, data.data() + offset, (DWORD)(data.size() - offset), &read, nullptr) || read == 0) {
            CloseHandle(file);
            data.clear();
            error = "cannot read archive";
            return false;
        }
        offset += read;
    }
    CloseHandle(file);
    return true;
}

bool ParseDirectory(const std::vector<std::uint8_t>& data, std::vector<Entry>& entries, std::string& error) {
    entries.clear();
    error.clear();
    if (data.size() < 22) {
        error = "file is too small to be a ZIP archive";
        return false;
    }
    size_t eocd = SIZE_MAX;
    const size_t minPos = data.size() > 22 + 65535 ? data.size() - 22 - 65535 : 0;
    for (size_t i = data.size() - 22 + 1; i-- > minPos;) {
        if (U32(&data[i]) == 0x06054b50 && i + 22 + U16(&data[i + 20]) == data.size()) {
            eocd = i;
            break;
        }
    }
    if (eocd == SIZE_MAX) {
        error = "ZIP end record not found";
        return false;
    }
    const std::uint16_t disk = U16(&data[eocd + 4]), cdDisk = U16(&data[eocd + 6]);
    const std::uint16_t onDisk = U16(&data[eocd + 8]), total = U16(&data[eocd + 10]);
    const std::uint32_t cdSize = U32(&data[eocd + 12]), cdOffset = U32(&data[eocd + 16]);
    if (disk != 0 || cdDisk != 0 || onDisk != total) {
        error = "multi-disk ZIP archives are not supported";
        return false;
    }
    if (total == 0xFFFF || cdSize == 0xFFFFFFFF || cdOffset == 0xFFFFFFFF) {
        error = "ZIP64 archives are not supported";
        return false;
    }
    if ((std::uint64_t)cdOffset + cdSize > eocd) {
        error = "ZIP central directory is out of range";
        return false;
    }
    size_t pos = cdOffset;
    std::uint64_t totalUncompressed = 0;
    for (unsigned i = 0; i < total; ++i) {
        if (pos + 46 > (size_t)cdOffset + cdSize || U32(&data[pos]) != 0x02014b50) {
            error = "invalid ZIP central directory";
            return false;
        }
        const std::uint8_t* p = &data[pos];
        const std::uint16_t flags = U16(p + 8), method = U16(p + 10);
        const std::uint32_t crc = U32(p + 16), compSize = U32(p + 20), uncompSize = U32(p + 24);
        const std::uint16_t nameLen = U16(p + 28), extraLen = U16(p + 30), commentLen = U16(p + 32);
        const std::uint32_t localOffset = U32(p + 42);
        if (pos + 46 + nameLen + extraLen + commentLen > (size_t)cdOffset + cdSize) {
            error = "invalid ZIP central directory entry";
            return false;
        }
        if (flags & 0x0001) {
            error = "encrypted ZIP entries are not supported";
            return false;
        }
        if (compSize == 0xFFFFFFFF || uncompSize == 0xFFFFFFFF || localOffset == 0xFFFFFFFF) {
            error = "ZIP64 entries are not supported";
            return false;
        }
        if (method != 0 && method != 8) {
            error = "unsupported ZIP compression method";
            return false;
        }
        if ((std::uint64_t)localOffset + 30 > cdOffset || U32(&data[localOffset]) != 0x04034b50) {
            error = "ZIP local header is out of range";
            return false;
        }
        const std::uint16_t localName = U16(&data[localOffset + 26]), localExtra = U16(&data[localOffset + 28]);
        const std::uint64_t dataOffset = (std::uint64_t)localOffset + 30 + localName + localExtra;
        if (dataOffset + compSize > cdOffset) {
            error = "ZIP entry data is out of range";
            return false;
        }
        if (method == 0 && compSize != uncompSize) {
            error = "stored ZIP entry has mismatched sizes";
            return false;
        }
        totalUncompressed += uncompSize;
        if (totalUncompressed > MaxTotalUncompressed) {
            error = "ZIP archive is too large";
            return false;
        }
        Entry e;
        e.name.assign(reinterpret_cast<const char*>(p + 46), nameLen);
        e.method = method;
        e.crc32 = crc;
        e.compressedSize = compSize;
        e.uncompressedSize = uncompSize;
        e.dataOffset = dataOffset;
        entries.push_back(std::move(e));
        pos += 46 + static_cast<size_t>(nameLen) + extraLen + commentLen;
    }
    return true;
}

std::wstring WideUtf8(const std::string& text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int)text.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int)text.size(), out.data(), n);
    return out;
}

// Converts an archive name to a safe relative Windows path, or returns empty when the
// name could escape the destination, collide with a drive or use characters Windows rejects.
std::wstring SafeRelativePath(const std::string& name) {
    if (name.empty() || name.front() == '/' || name.find('\\') != std::string::npos) return {};
    std::wstring wide = WideUtf8(name);
    if (wide.empty()) return {};
    std::wstring out;
    size_t start = 0;
    while (start <= wide.size()) {
        size_t slash = wide.find(L'/', start);
        if (slash == std::wstring::npos) slash = wide.size();
        std::wstring part = wide.substr(start, slash - start);
        const bool last = slash == wide.size();
        if (part.empty()) {
            if (!last) return {};  // "//" or a leading slash already rejected above
            if (out.empty()) return {};  // name is just "/"
            out += L'\\';  // trailing slash of a directory entry
            break;
        }
        if (part == L"." || part == L".." || part.back() == L'.' || part.back() == L' ') return {};
        for (wchar_t c : part) {
            if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'|' || c == L'?' || c == L'*') return {};
        }
        if (!out.empty()) out += L'\\';
        out += part;
        if (last) break;
        start = slash + 1;
    }
    return out;
}

bool EnsureDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos && slash > 0) {
        if (!EnsureDirectory(path.substr(0, slash))) return false;
    }
    return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

// RFC 1951 bit reader: bits are consumed least-significant first.
struct BitReader {
    const std::uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    std::uint32_t bitbuf = 0;
    int bitcnt = 0;

    bool Bits(int need, std::uint32_t& out) {
        while (bitcnt < need) {
            if (pos >= size) return false;
            bitbuf |= (std::uint32_t)data[pos++] << bitcnt;
            bitcnt += 8;
        }
        out = need == 0 ? 0 : bitbuf & ((1u << need) - 1);
        bitbuf >>= need;
        bitcnt -= need;
        return true;
    }
    void AlignByte() {
        bitbuf = 0;
        bitcnt = 0;
    }
};

struct Huffman {
    int counts[16] = {};
    std::vector<int> symbols;

    bool Build(const int* lengths, int n) {
        std::memset(counts, 0, sizeof(counts));
        symbols.clear();
        for (int i = 0; i < n; ++i) {
            if (lengths[i] < 0 || lengths[i] > 15) return false;
            counts[lengths[i]]++;
        }
        counts[0] = 0;
        int left = 1;  // over-subscribed check
        for (int len = 1; len <= 15; ++len) {
            left <<= 1;
            left -= counts[len];
            if (left < 0) return false;
        }
        int offsets[16] = {};
        int total = 0;
        for (int len = 1; len <= 15; ++len) {
            offsets[len] = total;
            total += counts[len];
        }
        symbols.assign((size_t)total, 0);
        for (int i = 0; i < n; ++i) {
            if (lengths[i]) symbols[(size_t)offsets[lengths[i]]++] = i;
        }
        return true;
    }

    int Decode(BitReader& r) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            std::uint32_t bit = 0;
            if (!r.Bits(1, bit)) return -1;
            code |= (int)bit;
            const int count = counts[len];
            if (code < first + count) {
                const int at = code - first;
                if (at < 0 || index + at >= (int)symbols.size()) return -1;
                return symbols[(size_t)(index + at)];
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

}  // namespace

std::uint32_t Crc32(const std::uint8_t* data, size_t size) {
    static std::uint32_t table[256];
    static std::once_flag once;
    std::call_once(once, [] {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : (c >> 1);
            table[i] = c;
        }
    });
    std::uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

bool InflateRaw(const std::uint8_t* in, size_t inSize, std::vector<std::uint8_t>& out, size_t maxBytes) {
    out.clear();
    BitReader r;
    r.data = in;
    r.size = inSize;
    bool last = false;
    while (!last) {
        std::uint32_t b = 0, type = 0;
        if (!r.Bits(1, b)) return false;
        last = b != 0;
        if (!r.Bits(2, type)) return false;
        if (type == 0) {
            r.AlignByte();
            if (r.pos + 4 > r.size) return false;
            const std::uint16_t len = U16(in + r.pos), nlen = U16(in + r.pos + 2);
            r.pos += 4;
            if ((std::uint16_t)(len ^ 0xFFFFu) != nlen) return false;
            if (r.pos + len > r.size) return false;
            if (out.size() + len > maxBytes) return false;
            out.insert(out.end(), in + r.pos, in + r.pos + len);
            r.pos += len;
            continue;
        }
        if (type != 1 && type != 2) return false;  // 3 is reserved
        int litLengths[288] = {};
        int distLengths[32] = {};
        int nlit = 0, ndist = 0;
        if (type == 1) {
            nlit = 288;
            ndist = 32;
            for (int i = 0; i < 144; ++i) litLengths[i] = 8;
            for (int i = 144; i < 256; ++i) litLengths[i] = 9;
            for (int i = 256; i < 280; ++i) litLengths[i] = 7;
            for (int i = 280; i < 288; ++i) litLengths[i] = 8;
            for (int i = 0; i < 32; ++i) distLengths[i] = 5;
        } else {
            std::uint32_t hlit = 0, hdist = 0, hclen = 0;
            if (!r.Bits(5, hlit) || !r.Bits(5, hdist) || !r.Bits(4, hclen)) return false;
            nlit = (int)hlit + 257;
            ndist = (int)hdist + 1;
            const int nclen = (int)hclen + 4;
            if (nlit > 286 || ndist > 30) return false;
            static const int order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            int codeLengths[19] = {};
            for (int i = 0; i < nclen; ++i) {
                std::uint32_t v = 0;
                if (!r.Bits(3, v)) return false;
                codeLengths[order[i]] = (int)v;
            }
            Huffman codeTree;
            if (!codeTree.Build(codeLengths, 19)) return false;
            int lengths[288 + 32] = {};
            const int total = nlit + ndist;
            int i = 0;
            while (i < total) {
                const int sym = codeTree.Decode(r);
                if (sym < 0) return false;
                if (sym < 16) {
                    lengths[i++] = sym;
                } else if (sym == 16) {
                    std::uint32_t rep = 0;
                    if (i == 0 || !r.Bits(2, rep)) return false;
                    const int n = 3 + (int)rep;
                    if (i + n > total) return false;
                    const int prev = lengths[i - 1];
                    for (int k = 0; k < n; ++k) lengths[i++] = prev;
                } else if (sym == 17) {
                    std::uint32_t rep = 0;
                    if (!r.Bits(3, rep)) return false;
                    const int n = 3 + (int)rep;
                    if (i + n > total) return false;
                    for (int k = 0; k < n; ++k) lengths[i++] = 0;
                } else if (sym == 18) {
                    std::uint32_t rep = 0;
                    if (!r.Bits(7, rep)) return false;
                    const int n = 11 + (int)rep;
                    if (i + n > total) return false;
                    for (int k = 0; k < n; ++k) lengths[i++] = 0;
                } else {
                    return false;
                }
            }
            if (lengths[256] == 0) return false;  // every block needs an end-of-block code
            for (int k = 0; k < nlit; ++k) litLengths[k] = lengths[k];
            for (int k = 0; k < ndist; ++k) distLengths[k] = lengths[nlit + k];
        }
        Huffman litTree, distTree;
        if (!litTree.Build(litLengths, nlit) || !distTree.Build(distLengths, ndist)) return false;
        static const int lengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static const int lengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static const int distBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static const int distExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
        for (;;) {
            const int sym = litTree.Decode(r);
            if (sym < 0) return false;
            if (sym < 256) {
                if (out.size() + 1 > maxBytes) return false;
                out.push_back((std::uint8_t)sym);
                continue;
            }
            if (sym == 256) break;
            const int li = sym - 257;
            if (li < 0 || li >= 29) return false;
            std::uint32_t extra = 0;
            if (lengthExtra[li] && !r.Bits(lengthExtra[li], extra)) return false;
            const size_t length = (size_t)lengthBase[li] + extra;
            const int dsym = distTree.Decode(r);
            if (dsym < 0 || dsym >= 30) return false;
            std::uint32_t dextra = 0;
            if (distExtra[dsym] && !r.Bits(distExtra[dsym], dextra)) return false;
            const size_t distance = (size_t)distBase[dsym] + dextra;
            if (distance == 0 || distance > out.size()) return false;
            if (out.size() + length > maxBytes) return false;
            for (size_t k = 0; k < length; ++k) out.push_back(out[out.size() - distance]);
        }
    }
    return true;
}

bool List(const std::wstring& zipPath, std::vector<Entry>& entries, std::string& error) {
    std::vector<std::uint8_t> data;
    if (!ReadWholeFile(zipPath, data, error)) return false;
    return ParseDirectory(data, entries, error);
}

bool ExtractAll(const std::wstring& zipPath, const std::wstring& destDir, std::string& error) {
    std::vector<std::uint8_t> data;
    if (!ReadWholeFile(zipPath, data, error)) return false;
    std::vector<Entry> entries;
    if (!ParseDirectory(data, entries, error)) return false;
    if (!EnsureDirectory(destDir)) {
        error = "cannot create extraction folder";
        return false;
    }
    for (const Entry& e : entries) {
        const std::wstring relative = SafeRelativePath(e.name);
        if (relative.empty()) {
            error = "unsafe ZIP entry name";
            return false;
        }
        const std::wstring target = destDir + L"\\" + relative;
        if (e.IsDirectory()) {
            if (!EnsureDirectory(target)) {
                error = "cannot create extracted folder";
                return false;
            }
            continue;
        }
        const size_t slash = target.find_last_of(L'\\');
        if (slash == std::wstring::npos || !EnsureDirectory(target.substr(0, slash))) {
            error = "cannot create extracted folder";
            return false;
        }
        if (e.uncompressedSize > MaxTotalUncompressed) {
            error = "ZIP entry is too large";
            return false;
        }
        const std::uint8_t* src = data.data() + e.dataOffset;
        const size_t srcSize = (size_t)e.compressedSize;
        std::vector<std::uint8_t> inflated;
        const std::uint8_t* payload = src;
        size_t payloadSize = srcSize;
        if (e.method == 8) {
            if (!InflateRaw(src, srcSize, inflated, (size_t)e.uncompressedSize)) {
                error = "corrupt DEFLATE stream in ZIP entry";
                return false;
            }
            payload = inflated.data();
            payloadSize = inflated.size();
        }
        if (payloadSize != (size_t)e.uncompressedSize) {
            error = "ZIP entry size mismatch";
            return false;
        }
        if (Crc32(payload, payloadSize) != e.crc32) {
            error = "ZIP entry checksum mismatch";
            return false;
        }
        HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            error = "cannot create extracted file";
            return false;
        }
        bool ok = true;
        size_t writtenTotal = 0;
        while (ok && writtenTotal < payloadSize) {
            DWORD written = 0;
            const DWORD chunk = (DWORD)(payloadSize - writtenTotal);
            ok = WriteFile(file, payload + writtenTotal, chunk, &written, nullptr) != FALSE && written > 0;
            writtenTotal += written;
        }
        CloseHandle(file);
        if (!ok) {
            DeleteFileW(target.c_str());
            error = "cannot write extracted file";
            return false;
        }
    }
    return true;
}

}  // namespace ziparchive