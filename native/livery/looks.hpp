// The liveries of a car, as files and as Direct3D wants them.
//
//   looks/<model>/<look>.pack              the paint: one BC1 texture
//   looks/<model>/<part>.bc3/<look>.pack   what else the livery changes, such as the glass or
//   looks/<model>/<part>.bc5/<look>.pack   the finish. other.pack is for all liveries without
//                                          a file of their own there.
//
// A file is a square texture with all its smaller levels, exactly as they lie in the car's
// model; its length tells the size. It is packed with Windows' own Compression API (XPRESS
// with Huffman), because VISE takes no package above 32 MB. The game keeps the blocks of a texture in tiles of 4 KB:
// 32 x 16 blocks of 8 bytes (BC1) or 16 x 16 of 16 bytes (BC3, BC5). The levels follow each
// other from small to large, and the smallest share the first tile. Direct3D takes plain rows.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <compressapi.h>

namespace looks {

enum Kind : int { kBC1, kBC3, kBC5, kKinds };
constexpr uint32_t unit(Kind k) { return k == kBC1 ? 8 : 16; } // bytes per block

// One small level tells one picture from another. In every format it is the one whose rows
// have 256 bytes, which is what Direct3D asks of a row.
constexpr size_t kPrintPitch = 256, kPrintMost = 8192;
constexpr uint32_t print_blocks(Kind k) { return static_cast<uint32_t>(kPrintPitch) / unit(k); }
constexpr size_t print_size(Kind k) { return kPrintPitch * print_blocks(k); }

struct Level {
    uint32_t blocks; // per side
    uint32_t pitch;  // bytes per row, as Direct3D wants it
    size_t at;       // where it starts in an upload
    uint32_t tile;   // its first tile in the file, 0 if it is among the smallest
    int tail;        // which of the smallest it is, or -1
};

struct Shape {
    Kind kind = kBC1;
    uint32_t side = 0;
    int levels = 0, print = 0;
    size_t file = 0, upload = 0; // bytes
    std::array<Level, 14> level{};

    constexpr Shape() = default;
    constexpr Shape(Kind k, uint32_t pixels) : kind(k), side(pixels)
    {
        const uint32_t per_tile = 4096 / unit(k);
        while (side >> levels)
            ++levels;
        size_t at = 0;
        int first = -1;
        for (int i = 0; i < levels; ++i) {
            auto& l = level[i];
            l.blocks = std::max(1u, (side >> i) / 4);
            l.pitch = (l.blocks * unit(k) + 255) & ~255u;
            l.at = at;
            at += (size_t(l.pitch) * l.blocks + 511) & ~size_t{511};
            if (l.blocks == print_blocks(k))
                print = i;
            if (l.blocks * l.blocks < per_tile && first < 0)
                first = i;
            l.tail = first < 0 ? -1 : i - first;
        }
        upload = at;
        uint32_t tile = 1;
        for (int i = first - 1; i >= 0; --i) {
            level[i].tile = tile;
            tile += level[i].blocks * level[i].blocks / per_tile;
        }
        file = size_t((tile + 15) / 16) * 65536;
    }

    // Which block of the file holds block x, y of a level.
    constexpr size_t place(int i, uint32_t x, uint32_t y) const
    {
        constexpr uint32_t narrow[][2] = {{16, 0}, {8, 8}, {0, 12}, {0, 8}, {8, 4}, {8, 0}, {0, 4}};
        constexpr uint32_t wide[][2] = {{8, 0}, {4, 8}, {0, 12}, {0, 8}, {4, 4}, {4, 0}};
        const auto& l = level[i];
        const uint32_t across = 256 / unit(kind);
        uint32_t tile = l.tile;
        if (l.tail < 0)
            tile += y / 16 * (l.blocks / across) + x / across;
        else {
            x += kind == kBC1 ? narrow[l.tail][0] : wide[l.tail][0];
            y += kind == kBC1 ? narrow[l.tail][1] : wide[l.tail][1];
        }
        const auto bit = [](uint32_t v, int n, int to) { return ((v >> n) & 1) << to; };
        if (kind == kBC1)
            return size_t(tile) * 512 + (bit(x, 0, 0) | bit(y, 0, 1) | bit(y, 1, 2) | bit(x, 1, 3) | bit(x, 2, 4) | bit(y, 2, 5) | bit(x, 3, 6) | bit(y, 3, 7) | bit(x, 4, 8));
        return size_t(tile) * 256 + (bit(y, 0, 0) | bit(y, 1, 1) | bit(x, 0, 2) | bit(x, 1, 3) | bit(y, 2, 4) | bit(x, 2, 5) | bit(y, 3, 6) | bit(x, 3, 7));
    }

    // Rows of one level, `pitch` bytes apart.
    void rows(const uint8_t* data, int i, uint8_t* to) const
    {
        const auto& l = level[i];
        const uint32_t n = unit(kind);
        for (uint32_t y = 0; y < l.blocks; ++y)
            for (uint32_t x = 0; x < l.blocks; ++x)
                std::memcpy(to + size_t(y) * l.pitch + size_t(x) * n, data + place(i, x, y) * n, n);
    }
};
static_assert(Shape(kBC1, 2048).file == 2818048 && Shape(kBC3, 2048).file == 5636096 && Shape(kBC5, 1024).file == 1441792);

// The shape of a file of that length, or one without levels.
constexpr Shape shape_of(Kind k, uint64_t bytes)
{
    for (const uint32_t side : {512u, 1024u, 2048u})
        if (const Shape s(k, side); s.file == bytes)
            return s;
    return {};
}

struct Look {
    std::string name;
    std::vector<uint8_t> file;
    std::array<uint8_t, kPrintMost> print{}; // the level Shape::print in rows
};
struct Model {
    std::string name;
    Shape shape;
    std::vector<Look> looks;
    int find(std::string_view look) const
    {
        for (size_t i = 0; i < looks.size(); ++i)
            if (looks[i].name == look)
                return static_cast<int>(i);
        return -1;
    }
};

// Nothing if it is not a packed file or longer than any picture can be.
inline std::vector<uint8_t> unpack(const std::vector<char>& packed)
{
    std::vector<uint8_t> out;
    DECOMPRESSOR_HANDLE tool{};
    SIZE_T size = 0;
    if (packed.empty() || !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &tool))
        return out;
    if (!Decompress(tool, packed.data(), packed.size(), nullptr, 0, &size) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && size <= Shape(kBC3, 2048).file) {
        out.resize(size);
        if (!Decompress(tool, packed.data(), packed.size(), out.data(), out.size(), &size) || size != out.size())
            out.clear();
    }
    CloseDecompressor(tool);
    return out;
}

// All pictures in one folder, all of one shape.
inline bool load(const std::filesystem::path& folder, Kind kind, Model& m, std::string& why)
{
    m = {folder.filename().string(), {}, {}};
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
        if (e.path().extension() != L".pack")
            continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::vector<char> packed(static_cast<size_t>(std::min<uintmax_t>(e.file_size(ec), 16u << 20)));
        if (ec || !in.read(packed.data(), static_cast<std::streamsize>(packed.size()))) {
            why = e.path().filename().string() + " cannot be read";
            return false;
        }
        Look l{e.path().stem().string(), unpack(packed), {}};
        if (!m.shape.levels)
            m.shape = shape_of(kind, l.file.size());
        if (!m.shape.levels || l.file.size() != m.shape.file) {
            why = e.path().filename().string() + (l.file.empty() ? " is not a packed picture" : " has the wrong size");
            return false;
        }
        m.shape.rows(l.file.data(), m.shape.print, l.print.data());
        m.looks.push_back(std::move(l));
        if (m.looks.size() > 64) {
            why = "too many liveries";
            return false;
        }
    }
    std::sort(m.looks.begin(), m.looks.end(), [](const Look& a, const Look& b) { return a.name < b.name; });
    for (size_t i = 0; i < m.looks.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            if (m.looks[i].print == m.looks[j].print) {
                why = m.looks[i].name + " and " + m.looks[j].name + " are the same picture";
                return false;
            }
    if (m.looks.size() < 2) {
        why = "fewer than two liveries";
        return false;
    }
    return true;
}

// "glass.bc3" -> "glass" and BC3. False for a folder that is not a part.
inline bool part(const std::filesystem::path& folder, std::string& name, Kind& kind)
{
    const auto e = folder.extension().string();
    name = folder.stem().string();
    kind = e == ".bc3" ? kBC3 : e == ".bc5" ? kBC5 : kBC1;
    return !name.empty() && (kind != kBC1 || e == ".bc1");
}

} // namespace looks
