// Large Address Aware switch for MM6.exe.
// A 32-bit program without the flag only gets 2 GB of memory, even on 64-bit Windows. With it, it gets 4 GB.
// Only one bit in the PE header changes (IMAGE_FILE_LARGE_ADDRESS_AWARE); a copy of the untouched exe is
// kept as MM6.exe.noLAA.bak the first time.
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <string>
#include <vector>

// Standard PE checksum (same result as CheckSumMappedFile), only rewritten if the exe has one.
static inline uint32_t LAA_Checksum(const std::vector<uint8_t>& d, size_t csOff) {
    uint64_t sum = 0;
    for (size_t i = 0; i + 1 < d.size() + 1; i += 2) {
        if (i == csOff || i == csOff + 2) continue;
        uint32_t w = d[i] | (i + 1 < d.size() ? d[i + 1] << 8 : 0);
        sum += w; sum = (sum & 0xffff) + (sum >> 16);
    }
    sum = (sum & 0xffff) + (sum >> 16);
    return (uint32_t)sum + (uint32_t)d.size();
}

// 0 = done / nothing to do, 1 = no write access (needs admin), 2 = other error (msg in err)
static inline int LAA_Set(const std::string& exe, bool on, std::string& err) {
    FILE* f = fopen(exe.c_str(), "rb");
    if (!f) { err = "Could not read " + exe; return 2; }
    std::vector<uint8_t> d; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    d.resize(n > 0 ? n : 0); bool rd = n > 0 && fread(d.data(), 1, n, f) == (size_t)n; fclose(f);
    if (!rd || d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') { err = exe + " is not a Windows program."; return 2; }
    uint32_t pe; memcpy(&pe, &d[0x3C], 4);
    if (pe + 24 + 96 > d.size() || memcmp(&d[pe], "PE\0\0", 4)) { err = exe + " has no PE header."; return 2; }
    size_t chOff = pe + 4 + 18, csOff = pe + 24 + 64;
    uint16_t ch = d[chOff] | d[chOff + 1] << 8;
    if (!(ch & 0x0100)) return 0;                                       // not a 32-bit exe: leave it alone
    if (((ch & 0x20) != 0) == on) return 0;                             // already as wanted
    std::string bak = exe + ".noLAA.bak";
    if (FILE* b = fopen(bak.c_str(), "rb")) fclose(b);
    else {
        FILE* w = fopen(bak.c_str(), "wb");
        if (!w) return errno == EACCES ? 1 : (err = "Could not back up MM6.exe.", 2);
        bool ok = fwrite(d.data(), 1, d.size(), w) == d.size();
        if (fclose(w) != 0 || !ok) { remove(bak.c_str()); err = "Could not back up MM6.exe (disk full?)."; return 2; }
    }
    ch = on ? (ch | 0x20) : (ch & ~0x20);
    d[chOff] = (uint8_t)ch; d[chOff + 1] = (uint8_t)(ch >> 8);
    uint32_t cs; memcpy(&cs, &d[csOff], 4);
    if (cs) { cs = LAA_Checksum(d, csOff); memcpy(&d[csOff], &cs, 4); }
    // only the 2 header bytes (+ checksum) are written, in place
    FILE* w = fopen(exe.c_str(), "r+b");
    if (!w) {
        if (errno == EACCES) return 1;
        err = "MM6.exe is in use. Close Might and Magic VI and try again."; return 2;
    }
    bool ok = fseek(w, (long)chOff, SEEK_SET) == 0 && fwrite(&d[chOff], 1, 2, w) == 2
           && fseek(w, (long)csOff, SEEK_SET) == 0 && fwrite(&d[csOff], 1, 4, w) == 4;
    if (fclose(w) != 0 || !ok) { err = "Could not update MM6.exe."; return 2; }
    return 0;
}
// 1 = flag set, 0 = not set, -1 = unreadable
static inline int LAA_Get(const std::string& exe) {
    FILE* f = fopen(exe.c_str(), "rb"); if (!f) return -1;
    uint8_t h[0x40]; uint32_t pe = 0; uint8_t c[2] = {0, 0}; int r = -1;
    if (fread(h, 1, 0x40, f) == 0x40) {
        memcpy(&pe, &h[0x3C], 4);
        if (fseek(f, (long)pe + 22, SEEK_SET) == 0 && fread(c, 1, 2, f) == 2) r = (c[0] & 0x20) ? 1 : 0;
    }
    fclose(f); return r;
}
