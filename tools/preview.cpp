// preview <packages folder> <out folder> < pages.jsonl
// Draws the pages a script sent (one JSON message a line, with an extra "name") to PNG files.
#include "../native/src/paint.hpp"
#include <cstdio>
#include <iostream>
int wmain(int argc, wchar_t** argv)
{
    if (argc != 3) return 2;
    paint::Painter p; std::string line, why; int n = 0;
    while (std::getline(std::cin, line)) {
        const auto j = json::parse(line);
        const auto pg = j ? page::parse(*j, argv[1], why) : std::nullopt;
        std::vector<uint8_t> px;
        const std::string name(j ? j->str("name") : std::string_view());
        if (!pg || name.empty() || !p.draw(*pg, px, why)) { std::printf("page %d: %s\n", n + 1, why.c_str()); return 1; }
        const auto path = std::filesystem::path(argv[2]) / (name + ".png");
        if (!paint::save_png(path.c_str(), px, why)) { std::printf("%s\n", why.c_str()); return 1; }
        ++n;
    }
    std::printf("%d pages drawn\n", n);
}
