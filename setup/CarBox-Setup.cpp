// CarBox-Setup: local installer for CarBox and its vehicle pack (GTA VI 1.0.2.1).
// Builds the private catalog archives (packs.rpf, data.rpf), vehicle table (tables/23.bin),
// and per-car handling metadata (handling/*_handlinginfo.zmt) strictly from the user's own
// legitimate GTA VI installation and compact delta patches. Zero game files are distributed.
//
// Licence: GPL-3.0-or-later (uses zlib under the zlib licence and Zopfli under Apache-2.0).

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "zlib.h"
extern "C" {
#include "zopfli.h"
}

#include "setup_config.h"

#pragma comment(lib, "bcrypt.lib")

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

constexpr uint32_t kSecondEmerusKey = 0xD7DCD1A0u;

struct Hasher {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    Hasher() {
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
            BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) < 0) {
            throw std::runtime_error("Could not initialize Windows SHA-256 provider");
        }
    }
    ~Hasher() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    void update(const uint8_t* data, size_t len) {
        while (len > 0) {
            const auto n = static_cast<ULONG>(std::min<size_t>(len, 1u << 24));
            if (BCryptHashData(hash, const_cast<PUCHAR>(data), n, 0) < 0) {
                throw std::runtime_error("SHA-256 hash update failed");
            }
            data += n;
            len -= n;
        }
    }
    std::array<uint8_t, 32> finishBytes() {
        std::array<uint8_t, 32> out{};
        if (BCryptFinishHash(hash, out.data(), static_cast<ULONG>(out.size()), 0) < 0) {
            throw std::runtime_error("SHA-256 finish failed");
        }
        return out;
    }
    std::string finishHex() {
        const auto raw = finishBytes();
        static constexpr char kHex[] = "0123456789abcdef";
        std::string s;
        s.reserve(64);
        for (uint8_t b : raw) {
            s.push_back(kHex[b >> 4]);
            s.push_back(kHex[b & 15]);
        }
        return s;
    }
};

std::string sha256Bytes(const uint8_t* data, size_t len) {
    Hasher h;
    h.update(data, len);
    return h.finishHex();
}

std::string sha256Vec(const std::vector<uint8_t>& v) {
    return sha256Bytes(v.data(), v.size());
}

std::string sha256FileSpan(const fs::path& path, uint64_t offset, uint64_t len) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file: " + path.string());
    in.seekg(static_cast<std::streamoff>(offset));
    if (!in) throw std::runtime_error("Seek failed in: " + path.string());
    Hasher h;
    std::vector<uint8_t> buf(4 * 1024 * 1024);
    uint64_t rem = len;
    while (rem > 0) {
        const size_t n = static_cast<size_t>(std::min<uint64_t>(buf.size(), rem));
        if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(n))) {
            throw std::runtime_error("Unexpected EOF in: " + path.string());
        }
        h.update(buf.data(), n);
        rem -= n;
    }
    return h.finishHex();
}

std::vector<uint8_t> readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open file: " + path.string());
    const auto sz = in.tellg();
    if (sz < 0) throw std::runtime_error("Cannot measure file: " + path.string());
    std::vector<uint8_t> data(static_cast<size_t>(sz));
    in.seekg(0);
    if (sz > 0 && !in.read(reinterpret_cast<char*>(data.data()), sz)) {
        throw std::runtime_error("Read failed: " + path.string());
    }
    return data;
}

std::vector<uint8_t> readSpan(const fs::path& path, uint64_t offset, size_t len) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file: " + path.string());
    in.seekg(static_cast<std::streamoff>(offset));
    std::vector<uint8_t> data(len);
    if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(len))) {
        throw std::runtime_error("Read span failed: " + path.string());
    }
    return data;
}

void writeFileAtomic(const fs::path& path, const uint8_t* data, size_t len) {
    fs::create_directories(path.parent_path());
    fs::path tmp = path;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Cannot create file: " + tmp.string());
        if (len > 0 && !out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len))) {
            throw std::runtime_error("Write failed: " + tmp.string());
        }
        out.flush();
        if (!out) throw std::runtime_error("Flush failed: " + tmp.string());
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec;
        fs::remove(tmp, ec);
        throw std::runtime_error("Could not replace target file: " + path.string());
    }
}

uint16_t u16(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
uint32_t u32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
uint64_t u64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
void put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void put64(uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); }

bool verifyGameExe(const fs::path& exePath) {
    if (!fs::is_regular_file(exePath)) return false;
    std::ifstream in(exePath, std::ios::binary);
    std::array<uint8_t, 4096> head{};
    if (!in.read(reinterpret_cast<char*>(head.data()), head.size())) return false;
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    std::memcpy(&dos, head.data(), sizeof(dos));
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 ||
        static_cast<size_t>(dos.e_lfanew) + sizeof(nt) > head.size()) return false;
    std::memcpy(&nt, head.data() + dos.e_lfanew, sizeof(nt));
    return nt.Signature == IMAGE_NT_SIGNATURE &&
           nt.FileHeader.TimeDateStamp == kGameStamp &&
           nt.OptionalHeader.SizeOfImage == kGameImageSize;
}

std::vector<uint8_t> inflateExact(const uint8_t* src, size_t srcLen, size_t expectedOut, size_t* consumedOut = nullptr) {
    z_stream strm{};
    if (inflateInit(&strm) != Z_OK) throw std::runtime_error("inflateInit failed");
    struct Guard { z_stream* s; ~Guard() { inflateEnd(s); } } guard{&strm};

    std::vector<uint8_t> out;
    out.resize(expectedOut > 0 ? expectedOut : 65536);
    strm.next_in = const_cast<Bytef*>(src);
    strm.avail_in = static_cast<uInt>(srcLen);

    size_t total = 0;
    while (true) {
        if (total == out.size()) out.resize(out.size() * 2);
        strm.next_out = out.data() + total;
        strm.avail_out = static_cast<uInt>(std::min<size_t>(out.size() - total, 1u << 30));
        const int ret = inflate(&strm, Z_NO_FLUSH);
        total = strm.total_out;
        if (ret == Z_STREAM_END) break;
        if (ret != Z_OK) throw std::runtime_error("zlib inflate failed with code " + std::to_string(ret));
        if (strm.avail_in == 0 && strm.avail_out > 0) throw std::runtime_error("Truncated zlib stream");
    }
    out.resize(total);
    if (consumedOut) *consumedOut = strm.total_in;
    if (expectedOut > 0 && out.size() != expectedOut) {
        throw std::runtime_error("Decompressed size mismatch");
    }
    return out;
}

bool canPadDeflate(size_t rawLen, size_t targetLen) {
    if (rawLen == targetLen) return true;
    if (rawLen > targetLen || rawLen < 6) return false;
    const size_t gap = targetLen - rawLen;
    for (size_t six = 0; six < 5; ++six) {
        if (gap >= 6 * six && (gap - 6 * six) % 5 == 0) return true;
    }
    return false;
}

std::vector<uint8_t> padDeflate(const std::vector<uint8_t>& stream, size_t targetLen) {
    if (stream.size() == targetLen) return stream;
    if (stream.size() > targetLen || stream.size() < 6) {
        throw std::runtime_error("Encoded stream does not fit target size");
    }
    const size_t gap = targetLen - stream.size();
    for (size_t six = 0; six < 5; ++six) {
        if (gap >= 6 * six && (gap - 6 * six) % 5 == 0) {
            const size_t five = (gap - 6 * six) / 5;
            std::vector<uint8_t> out;
            out.reserve(targetLen);
            out.insert(out.end(), stream.begin(), stream.begin() + 2);
            static constexpr uint8_t k5[5] = {0x00, 0x00, 0x00, 0xFF, 0xFF};
            static constexpr uint8_t k6[6] = {0x02, 0x00, 0x00, 0x00, 0xFF, 0xFF};
            for (size_t i = 0; i < five; ++i) out.insert(out.end(), k5, k5 + 5);
            for (size_t i = 0; i < six; ++i) out.insert(out.end(), k6, k6 + 6);
            out.insert(out.end(), stream.begin() + 2, stream.end());
            return out;
        }
    }
    throw std::runtime_error("Cannot pad deflate stream to exact length");
}

std::vector<uint8_t> zopfliZlib(const uint8_t* data, size_t len, int iterations, int maxSplit) {
    ZopfliOptions opt;
    ZopfliInitOptions(&opt);
    opt.numiterations = iterations;
    opt.blocksplitting = 1;
    opt.blocksplittingmax = maxSplit;
    unsigned char* raw = nullptr;
    size_t rawLen = 0;
    ZopfliCompress(&opt, ZOPFLI_FORMAT_ZLIB, data, len, &raw, &rawLen);
    if (!raw || rawLen == 0) throw std::runtime_error("Zopfli compression failed");
    std::vector<uint8_t> out(raw, raw + rawLen);
    std::free(raw);
    return out;
}

std::vector<uint8_t> applyCbxp(const std::vector<uint8_t>& src, const std::vector<uint8_t>& patch) {
    if (patch.size() < 84 || std::memcmp(patch.data(), "CBXP1\0\0\0", 8) != 0) {
        throw std::runtime_error("Invalid CBXP1 patch header");
    }
    const uint32_t nSrc = u32(patch.data() + 8);
    const uint32_t nDst = u32(patch.data() + 12);
    const uint32_t opsLen = u32(patch.data() + 80);
    if (src.size() != nSrc) throw std::runtime_error("Source size mismatch for CBXP1 patch");

    Hasher srcHash;
    srcHash.update(src.data(), src.size());
    const auto gotSrc = srcHash.finishBytes();
    if (std::memcmp(gotSrc.data(), patch.data() + 16, 32) != 0) {
        throw std::runtime_error("Source SHA-256 mismatch for CBXP1 patch (wrong game version?)");
    }

    const auto ops = inflateExact(patch.data() + 84, patch.size() - 84, opsLen);
    std::vector<uint8_t> dst;
    dst.reserve(nDst);
    size_t p = 0;
    while (p < ops.size()) {
        const uint8_t op = ops[p++];
        if (op == 0) {
            if (p + 4 > ops.size()) throw std::runtime_error("Truncated LITERAL op");
            const uint32_t ln = u32(ops.data() + p);
            p += 4;
            if (p + ln > ops.size()) throw std::runtime_error("Truncated LITERAL payload");
            dst.insert(dst.end(), ops.data() + p, ops.data() + p + ln);
            p += ln;
        } else if (op == 1) {
            if (p + 8 > ops.size()) throw std::runtime_error("Truncated COPY op");
            const uint32_t off = u32(ops.data() + p);
            const uint32_t ln = u32(ops.data() + p + 4);
            p += 8;
            if (static_cast<uint64_t>(off) + ln > src.size()) throw std::runtime_error("COPY out of range");
            dst.insert(dst.end(), src.data() + off, src.data() + off + ln);
        } else {
            throw std::runtime_error("Unknown CBXP1 opcode");
        }
    }
    if (dst.size() != nDst) throw std::runtime_error("Patched output length mismatch");
    Hasher dstHash;
    dstHash.update(dst.data(), dst.size());
    const auto gotDst = dstHash.finishBytes();
    if (std::memcmp(gotDst.data(), patch.data() + 48, 32) != 0) {
        throw std::runtime_error("Patched output SHA-256 mismatch");
    }
    return dst;
}

// Generate <model>_handlinginfo.zmt from a stock parent resource extracted from packs.rpf.
std::vector<uint8_t> buildHandlingZmt(const std::vector<uint8_t>& parentRaw,
                                      uint64_t oldModelHash, uint64_t newModelHash,
                                      uint32_t oldJoaat, uint32_t newJoaat) {
    std::vector<uint8_t> data = parentRaw;
    // 1. belong(): replace the single 8-byte aligned occurrence of oldModelHash with newModelHash.
    uint8_t oldKey[8], newKey[8];
    put64(oldKey, oldModelHash);
    put64(newKey, newModelHash);
    size_t foundAt = std::string::npos;
    int count = 0;
    for (size_t off = 0; off + 8 <= data.size(); ++off) {
        if (std::memcmp(data.data() + off, oldKey, 8) == 0) {
            if (off % 8 != 0) throw std::runtime_error("Unaligned handling owner key");
            foundAt = off;
            ++count;
        }
        if (std::memcmp(data.data() + off, newKey, 8) == 0) {
            throw std::runtime_error("Target model key already present in handling resource");
        }
    }
    if (count != 1 || foundAt == std::string::npos) {
        throw std::runtime_error("Unexpected handling owner key count");
    }
    std::memcpy(data.data() + foundAt, newKey, 8);

    // 2. entries() & rekey(): find key table (0x101, 1056) and move oldJoaat -> newJoaat.
    size_t tableDesc = std::string::npos;
    int tableMatches = 0;
    for (size_t off = 0; off + 16 <= data.size(); off += 8) {
        if (u32(data.data() + off) == 0x101u && u32(data.data() + off + 4) == 1056u) {
            tableDesc = off;
            ++tableMatches;
        }
    }
    if (tableMatches != 1) throw std::runtime_error("Unexpected handling key table descriptor");
    const uint64_t ptrVal = u64(data.data() + tableDesc + 8);
    if (ptrVal < 0x50000000ULL) throw std::runtime_error("Bad handling key table pointer");
    const size_t start = static_cast<size_t>(ptrVal - 0x50000000ULL);

    size_t oldMark = std::string::npos, oldSlot = std::string::npos;
    for (size_t group = 0; group < 2; ++group) {
        const size_t base = start + 528 * group;
        for (size_t i = 0; i < 16; ++i) {
            const size_t slot = base + 16 + 32 * i;
            const uint8_t ctrl = data[base + i];
            if (ctrl == 128) continue;
            const uint32_t k = u32(data.data() + slot);
            if (ctrl != (k & 127u) || ((k >> 7) & 1u) != group) {
                throw std::runtime_error("Corrupt handling key table");
            }
            if (k == newJoaat) throw std::runtime_error("New handling key already exists");
            if (k == oldJoaat) {
                oldMark = base + i;
                oldSlot = slot;
            } else if (k != kSecondEmerusKey) {
                throw std::runtime_error("Unexpected key in handling table");
            }
        }
    }
    if (oldMark == std::string::npos) throw std::runtime_error("Old handling key not found");

    std::array<uint8_t, 32> entry{};
    std::memcpy(entry.data(), data.data() + oldSlot, 32);
    data[oldMark] = 128;
    std::memset(data.data() + oldSlot, 0, 32);

    const size_t dstBase = start + 528 * ((newJoaat >> 7) & 1u);
    size_t freeIdx = std::string::npos;
    for (size_t i = 0; i < 16; ++i) {
        if (data[dstBase + i] == 128) { freeIdx = i; break; }
    }
    if (freeIdx == std::string::npos) throw std::runtime_error("No free slot in handling key table");
    data[dstBase + freeIdx] = static_cast<uint8_t>(newJoaat & 127u);
    put32(entry.data(), newJoaat);
    std::memcpy(data.data() + dstBase + 16 + 32 * freeIdx, entry.data(), 32);

    // 3. Prepend 16-byte RSC8 header.
    std::vector<uint8_t> out(16 + data.size());
    std::memcpy(out.data(), "RSC8", 4);
    out[4] = 3;
    out[5] = 31;
    out[6] = 0;
    out[7] = 0;
    put32(out.data() + 8, static_cast<uint32_t>(data.size()));
    put32(out.data() + 12, 3u);
    std::memcpy(out.data() + 16, data.data(), data.size());
    return out;
}

void copyWithSplice(const fs::path& src, const fs::path& dst, uint64_t spliceOff,
                    const std::vector<uint8_t>& spliceData, const char* label, bool quiet) {
    const uint64_t totalSize = fs::file_size(src);
    if (spliceOff + spliceData.size() > totalSize) {
        throw std::runtime_error("Splice exceeds archive size");
    }
    fs::create_directories(dst.parent_path());
    fs::path tmp = dst;
    tmp += L".tmp";

    std::ifstream in(src, std::ios::binary);
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!in || !out) throw std::runtime_error("Cannot open files for archive copy");

    std::vector<uint8_t> buf(8 * 1024 * 1024);
    uint64_t pos = 0;
    int lastPct = -1;
    auto copyRange = [&](uint64_t end) {
        while (pos < end) {
            const size_t n = static_cast<size_t>(std::min<uint64_t>(buf.size(), end - pos));
            if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(n))) {
                throw std::runtime_error("Read error during archive copy");
            }
            if (!out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(n))) {
                throw std::runtime_error("Write error during archive copy (disk full?)");
            }
            pos += n;
            if (!quiet) {
                const int pct = static_cast<int>((pos * 100) / totalSize);
                if (pct / 10 != lastPct / 10) {
                    lastPct = pct;
                    std::cout << "\r  " << label << ": " << pct << "%" << std::flush;
                }
            }
        }
    };

    copyRange(spliceOff);
    in.seekg(static_cast<std::streamoff>(spliceOff + spliceData.size()));
    if (!out.write(reinterpret_cast<const char*>(spliceData.data()),
                   static_cast<std::streamsize>(spliceData.size()))) {
        throw std::runtime_error("Write error during splice");
    }
    pos += spliceData.size();
    copyRange(totalSize);
    out.flush();
    if (!out) throw std::runtime_error("Flush error during archive copy");
    out.close();
    in.close();
    if (!quiet) std::cout << "\r  " << label << ": 100%\n";

    if (!MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec;
        fs::remove(tmp, ec);
        throw std::runtime_error("Could not finalize archive: " + dst.string());
    }
}

struct ChunkInfo {
    uint64_t relPos;
    size_t used;
    std::vector<uint8_t> stockData;
    std::vector<uint8_t> stockRaw;
};

std::vector<ChunkInfo> readHandlingChunks(const fs::path& dataRpf) {
    const auto span = readSpan(dataRpf, kHandlingOffset, static_cast<size_t>(kHandlingLength));
    if (sha256Vec(span) != kOriginalHandlingHash) {
        throw std::runtime_error("Original data.rpf handling section does not match GTA VI 1.0.2.1");
    }
    std::vector<ChunkInfo> out;
    out.reserve(kHandlingChunks);
    size_t pos = 0;
    for (int i = 0; i < kHandlingChunks; ++i) {
        size_t consumed = 0;
        const size_t avail = std::min<size_t>(65536 + 4096, span.size() - pos);
        auto rawOut = inflateExact(span.data() + pos, avail, 0, &consumed);
        if (rawOut.size() > 65536) throw std::runtime_error("Unexpected handling chunk size");
        ChunkInfo info;
        info.relPos = pos;
        info.used = consumed;
        info.stockData = std::move(rawOut);
        info.stockRaw.assign(span.begin() + pos, span.begin() + pos + consumed);
        out.push_back(std::move(info));
        pos = (pos + consumed + 15) & ~static_cast<size_t>(15);
    }
    if (pos != kHandlingLength) throw std::runtime_error("Unexpected handling chunk layout");
    return out;
}

fs::path exeDirectory() {
    wchar_t buf[4096]{};
    const auto n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return fs::path(std::wstring(buf, n)).parent_path();
}

std::optional<fs::path> detectModsDir(const fs::path& start) {
    const fs::path candidates[] = {
        start,
        start / L"mods",
        start.parent_path(),
        start.parent_path().parent_path(),
    };
    for (const auto& c : candidates) {
        if (fs::is_directory(c / L"VehicleAddons") &&
            fs::is_regular_file(c / L"VehicleAddons" / L"vise_core.dll")) {
            return c;
        }
    }
    return std::nullopt;
}

std::optional<fs::path> detectGameDir(const fs::path& modsDir) {
    // Standard Vodka layout: <GTA6>/Vodka/app/mods -> <GTA6>/build
    // NightLab layout:       <root>/NightLab/app/mods -> <GTA6>/build (or ../../../build)
    std::vector<fs::path> probes;
    fs::path cur = modsDir;
    for (int i = 0; i < 6; ++i) {
        probes.push_back(cur / L"build");
        probes.push_back(cur);
        if (!cur.has_parent_path() || cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    for (const auto& p : probes) {
        if (verifyGameExe(p / L"game_scarlett_master.exe") &&
            fs::is_regular_file(p / L"packs.rpf") &&
            fs::is_regular_file(p / L"data.rpf")) {
            return p;
        }
    }
    return std::nullopt;
}

std::string trimQuotes(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '"' || s.front() == '\r' || s.front() == '\n')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '"' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    bool quiet = false;
    bool interactive = (argc == 1);
    fs::path gameDir, modsDir, patchesDir, dumpJson;

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--game" && i + 1 < argc) gameDir = argv[++i];
        else if (arg == L"--mods" && i + 1 < argc) modsDir = argv[++i];
        else if (arg == L"--patches" && i + 1 < argc) patchesDir = argv[++i];
        else if (arg == L"--dump-hashes" && i + 1 < argc) dumpJson = argv[++i];
        else if (arg == L"--quiet") quiet = true;
        else if (arg == L"--help" || arg == L"-h") {
            std::cout << "Usage: CarBox-Setup.exe [--game <GTA6\\build>] [--mods <Vodka\\app\\mods>] [--patches <dir>] [--quiet]\n";
            return 0;
        }
    }

    auto pauseIfInteractive = [&]() {
        if (interactive) {
            std::cout << "\nPress Enter to close...";
            std::string dummy;
            std::getline(std::cin, dummy);
        }
    };

    try {
        const auto t0 = Clock::now();
        std::cout << "====================================================\n"
                  << "  CarBox 3.3.1 - Local Game Asset Setup (1.0.2.1)\n"
                  << "====================================================\n"
                  << "Builds local private catalog & handling files from\n"
                  << "your own GTA VI installation. Original game files\n"
                  << "are NEVER modified.\n\n";

        const fs::path here = exeDirectory();
        if (modsDir.empty()) {
            if (auto found = detectModsDir(here)) modsDir = *found;
        }
        if (modsDir.empty()) {
            if (!interactive) throw std::runtime_error("Could not find mods\\VehicleAddons. Pass --mods <path>.");
            std::cout << "Enter the path to Vodka's mods folder (containing VehicleAddons): ";
            std::string line;
            std::getline(std::cin, line);
            modsDir = fs::path(trimQuotes(line));
        }
        const fs::path baseDir = modsDir / L"VehicleAddons";
        if (!fs::is_directory(baseDir)) {
            throw std::runtime_error("Missing folder: " + baseDir.string() +
                                     "\nExtract CarBox-Base-3.3.1.zip into Vodka's mods folder first.");
        }

        if (patchesDir.empty()) {
            if (fs::is_regular_file(baseDir / L"setup" / L"table.cbxp")) patchesDir = baseDir / L"setup";
            else if (fs::is_regular_file(here / L"setup" / L"table.cbxp")) patchesDir = here / L"setup";
            else if (fs::is_regular_file(here / L"table.cbxp")) patchesDir = here;
        }
        if (patchesDir.empty() || !fs::is_regular_file(patchesDir / L"table.cbxp") ||
            !fs::is_regular_file(patchesDir / L"handling.cbxp")) {
            throw std::runtime_error("Missing setup patches (table.cbxp / handling.cbxp).");
        }

        if (gameDir.empty()) {
            if (auto found = detectGameDir(modsDir)) gameDir = *found;
        }
        if (gameDir.empty()) {
            if (!interactive) throw std::runtime_error("Could not find GTA VI 1.0.2.1 build folder. Pass --game <path>.");
            std::cout << "Enter the path to your GTA VI 'build' folder (containing game_scarlett_master.exe): ";
            std::string line;
            std::getline(std::cin, line);
            gameDir = fs::path(trimQuotes(line));
        }

        const fs::path gameExe = gameDir / L"game_scarlett_master.exe";
        const fs::path gamePacks = gameDir / L"packs.rpf";
        const fs::path gameData = gameDir / L"data.rpf";

        std::cout << "[1/5] Verifying GTA VI 1.0.2.1 installation...\n";
        std::cout << "  Game : " << gameDir.string() << "\n";
        std::cout << "  Mods : " << modsDir.string() << "\n";
        if (!verifyGameExe(gameExe)) {
            throw std::runtime_error("Unsupported or missing game_scarlett_master.exe (GTA VI build 1.0.2.1 required).");
        }
        if (!fs::is_regular_file(gamePacks) || fs::file_size(gamePacks) != kOriginalPacksSize) {
            throw std::runtime_error("packs.rpf missing or unexpected size for build 1.0.2.1.");
        }
        if (!fs::is_regular_file(gameData) || fs::file_size(gameData) != kOriginalDataSize) {
            throw std::runtime_error("data.rpf missing or unexpected size for build 1.0.2.1.");
        }
        if (sha256FileSpan(gamePacks, kTableOffset, kTableLength) != kOriginalTableHash) {
            throw std::runtime_error("packs.rpf vehicle catalog does not match stock GTA VI 1.0.2.1.");
        }
        if (sha256FileSpan(gameData, kHandlingOffset, kHandlingLength) != kOriginalHandlingHash) {
            throw std::runtime_error("data.rpf handling data does not match stock GTA VI 1.0.2.1.");
        }

        const auto tablePatch = readFile(patchesDir / L"table.cbxp");
        const auto handlingPatch = readFile(patchesDir / L"handling.cbxp");
        if (sha256Vec(tablePatch) != kTablePatchHash || sha256Vec(handlingPatch) != kHandlingPatchHash) {
            throw std::runtime_error("Patch file checksum mismatch (corrupted download).");
        }
        std::cout << "  OK: stock 1.0.2.1 game files and patches verified.\n\n";

        // Step 2: Generate all 23 handlinginfo.zmt files from user's packs.rpf
        std::cout << "[2/5] Generating per-car handling metadata (23 models)...\n";
        const fs::path handlingDir = baseDir / L"handling";
        fs::create_directories(handlingDir);
        bool allZmtsReady = true;
        for (const auto& car : kCarHandlingSpecs) {
            const fs::path outPath = handlingDir / (std::string(car.model) + "_handlinginfo.zmt");
            if (!fs::is_regular_file(outPath) || fs::file_size(outPath) != car.size ||
                sha256FileSpan(outPath, 0, car.size) != car.sha) {
                allZmtsReady = false;
                break;
            }
        }
        if (allZmtsReady) {
            std::cout << "  Already up to date (23/23 verified).\n\n";
        } else {
            std::vector<std::vector<uint8_t>> parentRaws(std::size(kParentSpecs));
            for (size_t i = 0; i < std::size(kParentSpecs); ++i) {
                const auto& ps = kParentSpecs[i];
                const auto packed = readSpan(gamePacks, ps.offset, ps.packedSize);
                parentRaws[i] = inflateExact(packed.data(), packed.size(), ps.rawSize);
                if (sha256Vec(parentRaws[i]) != ps.rawSha) {
                    throw std::runtime_error(std::string("Stock handling resource mismatch for ") + ps.name);
                }
            }
            for (const auto& car : kCarHandlingSpecs) {
                const auto& ps = kParentSpecs[car.parentIndex];
                const auto zmt = buildHandlingZmt(parentRaws[car.parentIndex], ps.modelHash, car.modelHash, ps.joaat, car.joaat);
                if (zmt.size() != car.size || sha256Vec(zmt) != car.sha) {
                    throw std::runtime_error(std::string("Generated handlinginfo.zmt hash mismatch for ") + car.model);
                }
                writeFileAtomic(handlingDir / (std::string(car.model) + "_handlinginfo.zmt"), zmt.data(), zmt.size());
            }
            std::cout << "  OK: generated and verified 23 handlinginfo.zmt files.\n\n";
        }

        // Step 3: Build data.rpf handling span & copy data.rpf
        std::cout << "[3/5] Building private handling archive (data.rpf)...\n";
        const fs::path outData = baseDir / L"catalog" / L"rpf" / L"data.rpf";
        std::string handlingSpanSha;
        std::vector<std::pair<int, int>> usedHints(kHandlingChunks, {0, 0});
        const bool dataReady =
            kExpectedHandlingSpanHash[0] != '\0' &&
            fs::is_regular_file(outData) && fs::file_size(outData) == kOriginalDataSize &&
            sha256FileSpan(outData, kHandlingOffset, kHandlingLength) == kExpectedHandlingSpanHash;
        if (dataReady && dumpJson.empty()) {
            handlingSpanSha = kExpectedHandlingSpanHash;
            std::cout << "  Already up to date (verified).\n\n";
        } else {
            const auto chunks = readHandlingChunks(gameData);
            std::vector<uint8_t> stockH;
            stockH.reserve(3811200);
            for (const auto& c : chunks) stockH.insert(stockH.end(), c.stockData.begin(), c.stockData.end());
            const auto modH = applyCbxp(stockH, handlingPatch);

            std::vector<std::vector<uint8_t>> packedChunks(kHandlingChunks);
            std::vector<int> changedIdx;
            size_t offset = 0;
            std::vector<std::pair<size_t, size_t>> ranges(kHandlingChunks);
            for (int i = 0; i < kHandlingChunks; ++i) {
                const size_t len = chunks[i].stockData.size();
                ranges[i] = {offset, len};
                if (std::memcmp(modH.data() + offset, chunks[i].stockData.data(), len) == 0) {
                    packedChunks[i] = chunks[i].stockRaw;
                } else {
                    changedIdx.push_back(i);
                }
                offset += len;
            }

            std::vector<std::pair<int, int>> schedule = {{5, 15}, {15, 15}, {40, 15}, {60, 15}};
            for (int iter : {1, 2, 3, 4, 7, 10, 20, 25, 30, 90}) {
                for (int split : {15, 4, 2}) schedule.push_back({iter, split});
            }

            std::atomic<size_t> next{0};
            std::atomic<size_t> done{0};
            std::mutex errMu;
            std::string firstErr;
            const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
            auto worker = [&]() {
                while (true) {
                    const size_t k = next.fetch_add(1);
                    if (k >= changedIdx.size()) break;
                    const int i = changedIdx[k];
                    const auto [off, len] = ranges[i];
                    const size_t budget = chunks[i].used;
                    try {
                        std::vector<uint8_t> packed;
                        auto tryOne = [&](int iter, int split) -> bool {
                            auto raw = zopfliZlib(modH.data() + off, len, iter, split);
                            if (canPadDeflate(raw.size(), budget)) {
                                packed = padDeflate(raw, budget);
                                usedHints[i] = {iter, split};
                                return true;
                            }
                            return false;
                        };
                        bool ok = false;
                        if (kChunkHints[i].iter > 0) {
                            ok = tryOne(kChunkHints[i].iter, kChunkHints[i].maxSplit);
                        }
                        if (!ok) {
                            for (const auto& [iter, split] : schedule) {
                                if (tryOne(iter, split)) { ok = true; break; }
                            }
                        }
                        if (!ok) throw std::runtime_error("Could not pack handling chunk " + std::to_string(i));
                        // Verify round-trip
                        const auto check = inflateExact(packed.data(), packed.size(), len);
                        if (std::memcmp(check.data(), modH.data() + off, len) != 0) {
                            throw std::runtime_error("Handling chunk readback failed");
                        }
                        packedChunks[i] = std::move(packed);
                        const size_t d = done.fetch_add(1) + 1;
                        if (!quiet && (d % 8 == 0 || d == changedIdx.size())) {
                            std::lock_guard<std::mutex> lk(errMu);
                            std::cout << "\r  Packing handling chunks: " << d << "/" << changedIdx.size() << std::flush;
                        }
                    } catch (const std::exception& e) {
                        std::lock_guard<std::mutex> lk(errMu);
                        if (firstErr.empty()) firstErr = e.what();
                    }
                }
            };
            {
                std::vector<std::jthread> pool;
                for (unsigned t = 1; t < threads; ++t) pool.emplace_back(worker);
                worker();
            }
            if (!quiet) std::cout << "\n";
            if (!firstErr.empty()) throw std::runtime_error(firstErr);

            std::vector<uint8_t> newSpan(static_cast<size_t>(kHandlingLength), 0);
            for (int i = 0; i < kHandlingChunks; ++i) {
                std::memcpy(newSpan.data() + chunks[i].relPos, packedChunks[i].data(), packedChunks[i].size());
            }
            handlingSpanSha = sha256Vec(newSpan);
            if (kExpectedHandlingSpanHash[0] != '\0' && handlingSpanSha != kExpectedHandlingSpanHash) {
                throw std::runtime_error("Built handling span SHA-256 mismatch: " + handlingSpanSha);
            }
            copyWithSplice(gameData, outData, kHandlingOffset, newSpan, "Copying data.rpf", quiet);
            std::cout << "  OK: data.rpf ready.\n\n";
        }

        // Step 4: Build tables/23.bin
        std::cout << "[4/5] Building vehicle catalog table (tables/23.bin)...\n";
        const fs::path outTable = baseDir / L"tables" / L"23.bin";
        std::vector<uint8_t> table23;
        std::string table23Sha;
        int tableIterUsed = kTableZopfliIter;
        const bool tableReady =
            kExpectedTable23Hash[0] != '\0' &&
            fs::is_regular_file(outTable) && fs::file_size(outTable) == kTableLength &&
            sha256FileSpan(outTable, 0, kTableLength) == kExpectedTable23Hash;
        if (tableReady && dumpJson.empty()) {
            table23 = readFile(outTable);
            table23Sha = kExpectedTable23Hash;
            std::cout << "  Already up to date (verified).\n\n";
        } else {
            const auto stockPacked = readSpan(gamePacks, kTableOffset, static_cast<size_t>(kTableLength));
            const auto stockBody = inflateExact(stockPacked.data(), stockPacked.size(), 0);
            const auto modBody = applyCbxp(stockBody, tablePatch);
            std::cout << "  Compressing 26 MB catalog (Zopfli, ~1-2 minutes)...\n" << std::flush;
            std::vector<int> iters = {kTableZopfliIter, 2, 5, 12};
            bool ok = false;
            for (int iter : iters) {
                auto raw = zopfliZlib(modBody.data(), modBody.size(), iter, 15);
                if (canPadDeflate(raw.size(), static_cast<size_t>(kTableLength))) {
                    table23 = padDeflate(raw, static_cast<size_t>(kTableLength));
                    tableIterUsed = iter;
                    ok = true;
                    break;
                }
            }
            if (!ok) throw std::runtime_error("Could not pack vehicle table into archive slot");
            const auto roundTrip = inflateExact(table23.data(), table23.size(), modBody.size());
            if (roundTrip != modBody) throw std::runtime_error("Vehicle table round-trip verification failed");
            table23Sha = sha256Vec(table23);
            if (kExpectedTable23Hash[0] != '\0' && table23Sha != kExpectedTable23Hash) {
                throw std::runtime_error("Built tables/23.bin SHA-256 mismatch: " + table23Sha);
            }
            writeFileAtomic(outTable, table23.data(), table23.size());
            std::cout << "  OK: tables/23.bin ready.\n\n";
        }

        // Step 5: Copy packs.rpf with tables/23.bin spliced at kTableOffset
        std::cout << "[5/5] Building private vehicle catalog archive (packs.rpf, ~4.8 GB)...\n";
        const fs::path outPacks = baseDir / L"catalog" / L"rpf" / L"packs.rpf";
        const bool packsReady =
            kExpectedTable23Hash[0] != '\0' &&
            fs::is_regular_file(outPacks) && fs::file_size(outPacks) == kOriginalPacksSize &&
            sha256FileSpan(outPacks, kTableOffset, kTableLength) == table23Sha;
        if (packsReady && dumpJson.empty()) {
            std::cout << "  Already up to date (verified).\n\n";
        } else {
            // Check free disk space (~5.2 GB margin)
            const auto space = fs::space(baseDir);
            if (space.available < kOriginalPacksSize + (512ULL << 20)) {
                throw std::runtime_error("Not enough free disk space (need at least 5.5 GB free on this drive).");
            }
            copyWithSplice(gamePacks, outPacks, kTableOffset, table23, "Copying packs.rpf", quiet);
            std::cout << "  OK: packs.rpf ready.\n\n";
        }

        if (!dumpJson.empty()) {
            std::ofstream jout(dumpJson, std::ios::binary | std::ios::trunc);
            jout << "{\n"
                 << "  \"table23Sha\": \"" << table23Sha << "\",\n"
                 << "  \"handlingSpanSha\": \"" << handlingSpanSha << "\",\n"
                 << "  \"tableIter\": " << tableIterUsed << ",\n"
                 << "  \"chunkHints\": {\n";
            bool first = true;
            for (int i = 0; i < kHandlingChunks; ++i) {
                if (usedHints[i].first > 0) {
                    if (!first) jout << ",\n";
                    jout << "    \"" << i << "\": [" << usedHints[i].first << ", " << usedHints[i].second << "]";
                    first = false;
                }
            }
            jout << "\n  }\n}\n";
            std::cout << "Wrote pinned hashes to " << dumpJson.string() << "\n";
        }

        const auto secs = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - t0).count();
        std::cout << "====================================================\n"
                  << "  Setup completed successfully in " << secs << " s!\n"
                  << "  You can now extract any CarBox car zip into\n"
                  << "  Vodka's mods folder and enable them in Vodka.\n"
                  << "====================================================\n";
        pauseIfInteractive();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "\nERROR: " << e.what() << "\n";
        pauseIfInteractive();
        return 1;
    }
}
