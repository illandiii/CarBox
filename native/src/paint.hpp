// Draws a page into plain pixels with Direct2D and DirectWrite. No game, no graphics card.
#pragma once
#include "page.hpp"
#include <memory>
#include <string>
#include <vector>

namespace paint {

class Painter {
public:
    Painter();
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // 512 x 1024, four bytes a pixel: red, green, blue, 255. Call from one thread only.
    bool draw(const page::Page& page, std::vector<uint8_t>& rgba, std::string& why);

private:
    struct Tools;
    std::unique_ptr<Tools> tools_;
};

// For the previews and the tests.
bool save_png(const wchar_t* path, const std::vector<uint8_t>& rgba, std::string& why);

} // namespace paint
