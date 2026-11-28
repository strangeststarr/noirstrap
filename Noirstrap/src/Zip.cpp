#include "Zip.h"
#include "Util.h"
#include <zlib.h>
#include <cstring>

namespace zip {

static uint16_t U16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t U32(const unsigned char* p) { return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24)); }

static bool Inflate(const unsigned char* src, size_t srcLen, std::string& out, size_t expected) {
    out.resize(expected);
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;
    zs.next_in = (Bytef*)src;
    zs.avail_in = (uInt)srcLen;
    zs.next_out = (Bytef*)out.data();
    zs.avail_out = (uInt)expected;
    int r = inflate(&zs, Z_FINISH);
    size_t produced = zs.total_out;
    inflateEnd(&zs);
    return (r == Z_STREAM_END || r == Z_OK) && produced == expected;
}

bool ExtractAll(const std::string& data, const fs::path& dest, std::string& err) {
    const unsigned char* d = (const unsigned char*)data.data();
    size_t n = data.size();
    if (n < 22) { err = "zip too small"; return false; }

    // Find End Of Central Directory record
    size_t eocd = std::string::npos;
    size_t stop = n > 22 + 65535 ? n - 22 - 65535 : 0;
    for (size_t i = n - 22 + 1; i-- > stop;) {
        if (U32(d + i) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd == std::string::npos) { err = "no EOCD"; return false; }

    uint16_t count = U16(d + eocd + 10);
    uint32_t cdOff = U32(d + eocd + 16);
    size_t p = cdOff;
    std::error_code ec;

    for (uint16_t i = 0; i < count; ++i) {
        if (p + 46 > n || U32(d + p) != 0x02014b50) { err = "bad central dir"; return false; }
        uint16_t method = U16(d + p + 10);
        uint32_t csize = U32(d + p + 20);
        uint32_t usize = U32(d + p + 24);
        uint16_t nameLen = U16(d + p + 28);
        uint16_t extraLen = U16(d + p + 30);
        uint16_t commLen = U16(d + p + 32);
        uint32_t lho = U32(d + p + 42);
        std::string name((const char*)d + p + 46, nameLen);
        p += 46 + nameLen + extraLen + commLen;

        for (char& c : name) if (c == '\\') c = '/';
        if (name.find("..") != std::string::npos) continue; // never escape dest
        fs::path out = util::LongPath(dest / fs::path(util::Widen(name)).relative_path());

        if (!name.empty() && name.back() == '/') { util::MakeDirs(out); continue; }

        if (lho + 30 > n || U32(d + lho) != 0x04034b50) { err = "bad local header: " + name; return false; }
        size_t dataOff = lho + 30 + U16(d + lho + 26) + U16(d + lho + 28);
        if (dataOff + csize > n) { err = "truncated entry: " + name; return false; }

        std::string content;
        if (method == 0) content.assign((const char*)d + dataOff, csize);
        else if (method == 8) {
            if (!Inflate(d + dataOff, csize, content, usize)) { err = "inflate failed: " + name; return false; }
        } else { err = "unsupported method in " + name; return false; }

        util::MakeDirs(out.parent_path());
        FILE* f = _wfopen(out.c_str(), L"wb");
        if (!f) { err = "cannot write " + name; return false; }
        fwrite(content.data(), 1, content.size(), f);
        fclose(f);
    }
    return true;
}

} // namespace zip
