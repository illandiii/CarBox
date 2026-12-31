#include "../src/paint.hpp"
#include <cstdio>
static int bad = 0, all = 0;
#define CHECK(x) do { ++all; if (!(x)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main()
{
    std::string why;
    const std::filesystem::path root = L"C:\\packages";
    const auto op = [&](const char* s) { return page::parse_op(s, root, why); };
    CHECK(op("fill\tFF0000FF"));
    CHECK(op("rect\t1\t2\t3\t4\t5\t112233FF"));
    CHECK(op("rect\t-10\t2.5\t3\t4\t0\t11223344"));
    CHECK(!op("rect\t1\t2\t3\t4\t5"));
    CHECK(!op("rect\t1\t2\tnan\t4\t5\t112233FF"));
    CHECK(!op("rect\t1\t2\t99999\t4\t5\t112233FF"));
    CHECK(!op("rect\t1\t2\t3\t4\t5\tred"));
    CHECK(!op("rect\t1\t2\t3\t4\t5\t112233FF\textra"));
    CHECK(op("grad\t0\t0\t10\t10\t0\t000000FF\tFFFFFFFF"));
    CHECK(!op("explode\t1"));
    CHECK(!op(""));
    const auto t = op("text\t0\t0\t10\t10\t20\t600\tc\tFFFFFFFF\t2\tCi\xC3\xA0\tx");
    CHECK(t && t->text == L"Ci\u00E0\tx" && t->lines == 2 && t->align == 'c');
    CHECK(!op("text\t0\t0\t10\t10\t20\t600\tz\tFFFFFFFF\t2\tx"));
    CHECK(!op("text\t0\t0\t10\t10\t20\t600\tl\tFFFFFFFF\t2\t\xFF\xFE"));
    const auto i = op("image\t0\t0\t10\t10\t0\tcarbox/assets/cars/x.png");
    CHECK(i && i->file == root / L"carbox\\assets\\cars\\x.png");
    CHECK(i->opacity == 1.f && op("image\t0\t0\t10\t10\t0\ta/x.png\t0.25")->opacity == .25f);
    CHECK(!op("image\t0\t0\t10\t10\t0\ta/x.png\t1.5") && !op("image\t0\t0\t10\t10\t0\ta/x.png\t1\t1"));
    for (const char* s : {"../x.png", "/x.png", "a/../../x.png", "C:/x.png", "a//x.png", "a\\x.png", "x.exe", "", "a b.png"})
        CHECK(!op((std::string("image\t0\t0\t10\t10\t0\t") + s).c_str()));

    CHECK(json::parse(R"({"a":[1,-2.5e1,true,null,"\u00e8\ud83d\ude00\n"]})"));
    CHECK(json::parse(R"({"a":[1,-2.5e1,true,null,"\u00e8\ud83d\ude00\n"]})")->find("a")->list[4].text == "\xC3\xA8\xF0\x9F\x98\x80\n");
    for (const char* s : {"", "{", "[1,]", "{\"a\"}", "\"\\ud800\"", "\"\\x\"", "[[[[[[[[[[1]]]]]]]]]]", "{} x", "tru"})
        CHECK(!json::parse(s));

    const auto pg = [&](const char* s) { const auto j = json::parse(s); return j ? page::parse(*j, root, why) : std::nullopt; };
    const auto good = pg(R"({"app":"a","page":3,"parts":["fill\tFF0000FF\nrect\t0\t0\t256\t1024\t0\t00FF00FF","\nrect\t0\t0\t10\t10\t0\t0000FFFF"]})");
    CHECK(good && good->ops.size() == 3 && good->number == 3);
    CHECK(!pg(R"({"app":"a","page":0,"parts":["fill\tFF0000FF"]})"));
    CHECK(!pg(R"({"app":"a","page":1,"parts":[]})"));
    CHECK(!pg(R"({"app":"a","page":1,"parts":[5]})"));
    CHECK(!pg(R"({"page":1,"parts":["fill\tFF0000FF"]})"));
    std::string many; for (int k = 0; k < 401; ++k) many += "fill\\tFF0000FF\\n";
    CHECK(!pg((R"({"app":"a","page":1,"parts":[")" + many + "\"]}").c_str()));

    if (good) {
        paint::Painter p; std::vector<uint8_t> px;
        CHECK(p.draw(*good, px, why));
        const auto at = [&](int x, int y) { const auto* q = &px[(size_t(y) * 512 + x) * 4]; return uint32_t(q[0]) << 24 | q[1] << 16 | q[2] << 8 | q[3]; };
        CHECK(px.size() == 512u * 1024 * 4 && at(5, 5) == 0x0000FFFF && at(100, 500) == 0x00FF00FF && at(400, 900) == 0xFF0000FF);
        auto missing = *good; missing.ops.push_back(*op("image\t0\t0\t10\t10\t0\tnone/x.png"));
        CHECK(p.draw(missing, px, why));
        CHECK(p.draw(*good, px, why) && at(5, 5) == 0x0000FFFF);
    }
    std::printf("%d of %d passed\n", all - bad, all);
    return bad ? 1 : 0;
}
