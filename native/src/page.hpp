// One page of a phone app: a list of things to draw, sent by a script as text.
#pragma once
#include "json.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace page {

// The handset's own screen in GTA VI 1.0.2.1.
constexpr int kWidth = 512;
constexpr int kHeight = 1024;
constexpr size_t kMaxOps = 400;

struct Op {
    enum class Kind { fill, rect, grad, text, image } kind = Kind::fill;
    float x = 0, y = 0, w = 0, h = 0, radius = 0;
    float opacity = 1; // of a picture
    uint32_t color = 0, color2 = 0; // 0xRRGGBBAA
    float size = 0;
    int weight = 400;
    char align = 'l';
    int lines = 1;
    std::wstring text;
    std::filesystem::path file;
};

struct Page {
    std::string app;
    uint64_t number = 0;
    std::vector<Op> ops;
};

// `packages` is the folder that holds the mods. Pictures come from there only.
std::optional<Page> parse(const json::Value& message, const std::filesystem::path& packages, std::string& why);
// One line of the list, for the tests.
std::optional<Op> parse_op(std::string_view line, const std::filesystem::path& packages, std::string& why);

} // namespace page
