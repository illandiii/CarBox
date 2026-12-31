#include "page.hpp"
#include <windows.h>
#include <charconv>
#include <cmath>

namespace page {
namespace {

std::vector<std::string_view> split(std::string_view s, char by, size_t most)
{
    std::vector<std::string_view> out;
    while (out.size() + 1 < most) {
        const auto at = s.find(by);
        if (at == std::string_view::npos)
            break;
        out.push_back(s.substr(0, at));
        s.remove_prefix(at + 1);
    }
    out.push_back(s);
    return out;
}

bool number(std::string_view s, float low, float high, float& out)
{
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() && std::isfinite(out) && out >= low && out <= high;
}

bool color(std::string_view s, uint32_t& out)
{
    if (s.size() != 8)
        return false;
    const auto r = std::from_chars(s.data(), s.data() + 8, out, 16);
    return r.ec == std::errc() && r.ptr == s.data() + 8;
}

std::optional<std::wstring> wide(std::string_view s)
{
    if (s.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
        return std::nullopt;
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// "carbox/assets/cars/x.png": letters, digits, - _ . and /, no step upwards, a picture.
bool picture(std::string_view s)
{
    if (s.empty() || s.size() > 200 || s.front() == '/' || s.find("..") != std::string_view::npos ||
        s.find("//") != std::string_view::npos)
        return false;
    for (const char c : s)
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '-' && c != '_' &&
            c != '.' && c != '/')
            return false;
    return s.ends_with(".png") || s.ends_with(".jpg");
}

} // namespace

std::optional<Op> parse_op(std::string_view line, const std::filesystem::path& packages, std::string& why)
{
    const auto fail = [&](const char* text) {
        why = std::string(text) + ": " + std::string(line.substr(0, 80));
        return std::optional<Op>();
    };
    const auto kind = line.substr(0, line.find('\t'));
    Op op;
    if (kind == "fill") {
        const auto f = split(line, '\t', 8);
        if (f.size() != 2 || !color(f[1], op.color))
            return fail("fill needs a colour");
        op.kind = Op::Kind::fill;
        return op;
    }
    const bool rect = kind == "rect", grad = kind == "grad", text = kind == "text", image = kind == "image";
    if (!rect && !grad && !text && !image)
        return fail("unknown instruction");
    const auto f = split(line, '\t', text ? 11 : 12);
    if (f.size() < 5 || !number(f[1], -2048, 2048, op.x) || !number(f[2], -2048, 2048, op.y) ||
        !number(f[3], 0, 2048, op.w) || !number(f[4], 0, 2048, op.h))
        return fail("bad place");
    if (rect) {
        op.kind = Op::Kind::rect;
        if (f.size() != 7 || !number(f[5], 0, 512, op.radius) || !color(f[6], op.color))
            return fail("bad rectangle");
    } else if (grad) {
        op.kind = Op::Kind::grad;
        if (f.size() != 8 || !number(f[5], 0, 512, op.radius) || !color(f[6], op.color) || !color(f[7], op.color2))
            return fail("bad gradient");
    } else if (image) {
        op.kind = Op::Kind::image;
        if ((f.size() != 7 && f.size() != 8) || !number(f[5], 0, 512, op.radius) || !picture(f[6]) ||
            (f.size() == 8 && !number(f[7], 0, 1, op.opacity)))
            return fail("bad picture");
        op.file = packages / std::filesystem::path(f[6]).make_preferred();
    } else {
        op.kind = Op::Kind::text;
        float weight = 0, lines = 0;
        if (f.size() != 11 || !number(f[5], 6, 200, op.size) || !number(f[6], 100, 900, weight) || f[7].size() != 1 ||
            (f[7][0] != 'l' && f[7][0] != 'c' && f[7][0] != 'r') || !color(f[8], op.color) ||
            !number(f[9], 1, 20, lines))
            return fail("bad text");
        auto words = wide(f[10]);
        if (!words)
            return fail("text is not UTF-8");
        op.weight = static_cast<int>(weight);
        op.align = f[7][0];
        op.lines = static_cast<int>(lines);
        op.text = std::move(*words);
    }
    return op;
}

std::optional<Page> parse(const json::Value& message, const std::filesystem::path& packages, std::string& why)
{
    Page out;
    out.app = message.str("app");
    const double n = message.num("page", -1);
    const auto* parts = message.find("parts");
    if (out.app.empty() || out.app.size() > 64 || n < 1 || n > 9e15 || !parts ||
        parts->type != json::Value::Type::list) {
        why = "a page needs app, page and parts";
        return std::nullopt;
    }
    out.number = static_cast<uint64_t>(n);
    for (const auto& part : parts->list) {
        if (part.type != json::Value::Type::text) {
            why = "parts holds something that is not text";
            return std::nullopt;
        }
        for (const auto line : split(part.text, '\n', SIZE_MAX)) {
            if (line.empty())
                continue;
            if (out.ops.size() == kMaxOps) {
                why = "more than 400 instructions";
                return std::nullopt;
            }
            auto op = parse_op(line, packages, why);
            if (!op)
                return std::nullopt;
            out.ops.push_back(std::move(*op));
        }
    }
    if (out.ops.empty()) {
        why = "an empty page";
        return std::nullopt;
    }
    return out;
}

} // namespace page
