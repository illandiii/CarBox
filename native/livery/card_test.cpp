// The whole way of a livery into the graphics card, on Direct3D's software card: no game.
//   card_test.exe <folder with the real liveries of a car>
#include "card.hpp"
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <random>
#include <thread>
using Microsoft::WRL::ComPtr;

static int g_bad = 0, g_all = 0;
static void check(bool ok, const char* what) { ++g_all; if (!ok) ++g_bad; std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); }
static void must(HRESULT hr, const char* what)
{
    if (FAILED(hr)) { std::printf("cannot test, %s 0x%08lX\n", what, static_cast<unsigned long>(hr)); std::exit(2); }
}
using Bytes = std::vector<uint8_t>;
constexpr auto COMMON = D3D12_BARRIER_LAYOUT_COMMON, DEST = D3D12_BARRIER_LAYOUT_COPY_DEST, SOURCE = D3D12_BARRIER_LAYOUT_COPY_SOURCE, SHADER = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;

static ComPtr<ID3D12Device10> g_device;
static ComPtr<ID3D12InfoQueue> g_notes;

static D3D12_TEXTURE_BARRIER turn(ID3D12Resource* t, D3D12_BARRIER_LAYOUT a, D3D12_BARRIER_LAYOUT b)
{
    D3D12_TEXTURE_BARRIER x{};
    x.SyncBefore = x.SyncAfter = D3D12_BARRIER_SYNC_ALL; x.AccessBefore = x.AccessAfter = D3D12_BARRIER_ACCESS_COMMON;
    x.LayoutBefore = a; x.LayoutAfter = b; x.pResource = t; x.Subresources.IndexOrFirstMipLevel = 0xFFFFFFFF;
    return x;
}
static ComPtr<ID3D12Resource> memory(D3D12_HEAP_TYPE type, size_t size)
{
    D3D12_HEAP_PROPERTIES p{}; p.Type = type;
    D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> r;
    must(g_device->CreateCommittedResource(&p, D3D12_HEAP_FLAG_NONE, &d, type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r)), "buffer");
    return r;
}
static ComPtr<ID3D12Resource> texture(UINT side, UINT levels, DXGI_FORMAT f = DXGI_FORMAT_BC1_UNORM_SRGB, bool target = false)
{
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC1 d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = d.Height = side; d.DepthOrArraySize = 1; d.MipLevels = static_cast<UINT16>(levels);
    d.Format = f; d.SampleDesc.Count = 1; if (target) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> t;
    must(g_device->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &d, COMMON, nullptr, nullptr, 0, nullptr, IID_PPV_ARGS(&t)), "texture");
    return t;
}

// A queue with one list, used again and again, as in a game.
struct Line {
    D3D12_COMMAND_LIST_TYPE type;
    ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12Fence> fence; ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list; ComPtr<ID3D12GraphicsCommandList7> list7; UINT64 value = 0;
    ComPtr<ID3D12Resource> canvas;
    std::vector<ComPtr<ID3D12Resource>> keep;
    explicit Line(D3D12_COMMAND_LIST_TYPE t) : type(t)
    {
        D3D12_COMMAND_QUEUE_DESC q{}; q.Type = t;
        must(g_device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "queue"); must(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
        must(g_device->CreateCommandAllocator(t, IID_PPV_ARGS(&allocator)), "allocator"); must(g_device->CreateCommandList(0, t, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
        must(list.As(&list7), "list7"); must(list->Close(), "close");
        if (t == D3D12_COMMAND_LIST_TYPE_DIRECT) canvas = texture(64, 1, DXGI_FORMAT_R8G8B8A8_UNORM, true);
    }
    void begin() { must(allocator->Reset(), "allocator reset"); must(list->Reset(allocator.Get(), nullptr), "list reset"); }
    void end()
    {
        must(list->Close(), "close");
        ID3D12CommandList* l = list.Get(); queue->ExecuteCommandLists(1, &l); must(queue->Signal(fence.Get(), ++value), "signal");
        HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr); must(fence->SetEventOnCompletion(value, e), "wait"); WaitForSingleObject(e, 30000); CloseHandle(e);
        keep.clear();
    }
    void barrier(ID3D12Resource* t, D3D12_BARRIER_LAYOUT a, D3D12_BARRIER_LAYOUT b)
    {
        const auto x = turn(t, a, b); D3D12_BARRIER_GROUP g{}; g.Type = D3D12_BARRIER_TYPE_TEXTURE; g.NumBarriers = 1; g.pTextureBarriers = &x; list7->Barrier(1, &g);
    }
    // A frame that has nothing to do with any car.
    void frame() { begin(); barrier(canvas.Get(), COMMON, D3D12_BARRIER_LAYOUT_RENDER_TARGET); barrier(canvas.Get(), D3D12_BARRIER_LAYOUT_RENDER_TARGET, COMMON); end(); }
};

// All levels in rows, one after the other, as in an upload.
static Bytes linear(const looks::Shape& s, const looks::Look& l)
{
    Bytes b(s.upload);
    for (int i = 0; i < s.levels; ++i) s.rows(l.file.data(), i, b.data() + s.level[i].at);
    return b;
}
static D3D12_TEXTURE_COPY_LOCATION part(ID3D12Resource* t, UINT i) { D3D12_TEXTURE_COPY_LOCATION l{}; l.pResource = t; l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; l.SubresourceIndex = i; return l; }
static constexpr looks::Shape kPaint(looks::kBC1, 2048);
static D3D12_TEXTURE_COPY_LOCATION spot(ID3D12Resource* b, int level, const looks::Shape& shape = kPaint)
{
    const DXGI_FORMAT f = shape.kind == looks::kBC1 ? DXGI_FORMAT_BC1_UNORM_SRGB : shape.kind == looks::kBC3 ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC5_UNORM;
    const auto& l = shape.level[level]; D3D12_TEXTURE_COPY_LOCATION s{}; s.pResource = b; s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    s.PlacedFootprint.Offset = l.at; s.PlacedFootprint.Footprint = {f, l.blocks * 4, l.blocks * 4, 1, l.pitch}; return s;
}
static ComPtr<ID3D12Resource> staged(const Bytes& data)
{
    auto b = memory(D3D12_HEAP_TYPE_UPLOAD, data.size()); void* p = nullptr; must(b->Map(0, nullptr, &p), "map"); std::memcpy(p, data.data(), data.size()); b->Unmap(0, nullptr); return b;
}
struct Car {
    ComPtr<ID3D12Resource> t; int skip = 0; UINT count = 12; D3D12_BARRIER_LAYOUT rest = COMMON; const looks::Shape* shape = &kPaint;
};
enum class Way { copy_queue, barriers, quarters };
static void fill(Line& line, Car& c, const Bytes& data, Way way, int only = -1)
{
    auto from = staged(data); line.begin(); line.keep.push_back(from);
    if (way != Way::copy_queue) line.barrier(c.t.Get(), c.rest, DEST);
    for (UINT i = 0; i < c.count; ++i) {
        if (only >= 0 && static_cast<UINT>(only) != i) continue;
        const auto to = part(c.t.Get(), i), src = spot(from.Get(), static_cast<int>(i) + c.skip, *c.shape);
        const UINT side = c.shape->level[i + c.skip].blocks * 4;
        if (way == Way::quarters && side >= 16)
            for (UINT q = 0; q < 4; ++q) {
                const UINT x = q % 2 * side / 2, y = q / 2 * side / 2; const D3D12_BOX box{x, y, 0, x + side / 2, y + side / 2, 1};
                line.list->CopyTextureRegion(&to, x, y, 0, &src, &box);
            }
        else line.list->CopyTextureRegion(&to, 0, 0, 0, &src, nullptr);
    }
    if (way != Way::copy_queue) { line.barrier(c.t.Get(), DEST, SHADER); c.rest = SHADER; }
    line.end();
}
static Bytes read(Line& line, const Car& c)
{
    auto back = memory(D3D12_HEAP_TYPE_READBACK, c.shape->upload); line.begin();
    line.barrier(c.t.Get(), c.rest, SOURCE);
    for (UINT i = 0; i < c.count; ++i) { const auto to = spot(back.Get(), static_cast<int>(i) + c.skip, *c.shape), from = part(c.t.Get(), i); line.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr); }
    line.barrier(c.t.Get(), SOURCE, c.rest); line.end();
    Bytes out(c.shape->upload); void* p = nullptr; must(back->Map(0, nullptr, &p), "map"); std::memcpy(out.data(), p, out.size()); back->Unmap(0, nullptr); return out;
}
static bool shows(const Bytes& got, const Bytes& want, const Car& c)
{
    for (UINT i = 0; i < c.count; ++i) {
        const auto& l = c.shape->level[i + c.skip];
        for (UINT y = 0; y < l.blocks; ++y) if (std::memcmp(got.data() + l.at + size_t(y) * l.pitch, want.data() + l.at + size_t(y) * l.pitch, l.blocks * looks::unit(c.shape->kind))) return false;
    }
    return true;
}
// Frames of the game until every texture of the car is right. How many, or -1.
static int settle(Line& line, int textures, int most = 400, int model = 0)
{
    for (int i = 0; i < most; ++i) {
        card::step(); line.frame(); Sleep(5);
        const auto s = card::state(model); if (s.textures == textures && s.right == textures) return i;
    }
    const auto s = card::state(model); std::printf("  %d textures, %d right, %d written, %d failed; %s\n", s.textures, s.right, s.written, s.failed, card::seen().c_str()); return -1;
}
static std::array<float, 3> average(const uint8_t* b)
{
    uint16_t c[2]; std::memcpy(c, b, 4); uint32_t idx; std::memcpy(&idx, b + 4, 4); float p[4][3];
    for (int i = 0; i < 2; ++i) { p[i][0] = (c[i] >> 11) / 31.f; p[i][1] = ((c[i] >> 5) & 63) / 63.f; p[i][2] = (c[i] & 31) / 31.f; }
    for (int k = 0; k < 3; ++k) { p[2][k] = c[0] > c[1] ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2; p[3][k] = c[0] > c[1] ? (p[0][k] + 2 * p[1][k]) / 3 : 0; }
    std::array<float, 3> s{}; for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) s[k] += p[(idx >> (2 * i)) & 3][k] / 16; return s;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
    looks::Model model, glass, finish; std::string why; const std::filesystem::path folder = argv[1];
    check(looks::load(folder, looks::kBC1, model, why), ("liveries read " + why).c_str());
    check(looks::load(folder / "glass.bc3", looks::kBC3, glass, why) && looks::load(folder / "finish.bc5", looks::kBC5, finish, why), ("glass and finish read " + why).c_str());
    if (model.looks.size() < 3 || glass.looks.size() < 2 || finish.looks.size() < 2) return 1;
    // Each level must be the smaller picture of the one before. A block in the wrong place would show.
    float worst = 0;
    for (const auto& l : model.looks) {
        const auto b = linear(kPaint, l);
        for (int i = 1; i < 10; ++i) {
            const auto &big = kPaint.level[i - 1], &little = kPaint.level[i]; double off = 0;
            for (UINT y = 0; y < little.blocks; ++y) for (UINT x = 0; x < little.blocks; ++x) {
                const auto s = average(b.data() + little.at + size_t(y) * little.pitch + x * 8); std::array<float, 3> m{};
                for (UINT q = 0; q < 4; ++q) { const auto v = average(b.data() + big.at + size_t(y * 2 + q / 2) * big.pitch + (x * 2 + q % 2) * 8); for (int k = 0; k < 3; ++k) m[k] += v[k] / 4; }
                for (int k = 0; k < 3; ++k) off += std::abs(m[k] - s[k]) / 3;
            }
            worst = std::max(worst, static_cast<float>(off / (little.blocks * little.blocks)));
        }
    }
    std::printf("largest mean step between two levels %.3f\n", worst);
    check(worst < .06f, "every level is the smaller picture of the one before");

    ComPtr<ID3D12Debug> debug; const bool strict = SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))); if (strict) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory; must(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "factory"); ComPtr<IDXGIAdapter> warp; must(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "software card");
    must(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_device)), "device"); g_device.As(&g_notes);
    if (g_notes) g_notes->SetMessageCountLimit(~0ull);
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 o{}; g_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &o, sizeof o);
    if (!o.EnhancedBarriersSupported) { std::puts("cannot test, no enhanced barriers"); return 2; }
    Line draw(D3D12_COMMAND_LIST_TYPE_DIRECT), load(D3D12_COMMAND_LIST_TYPE_COPY);
    std::vector<Bytes> look; for (const auto& l : model.looks) look.push_back(linear(kPaint, l));
    const int n = static_cast<int>(look.size());
    std::mt19937 dice(7); const auto noise = [&] { Bytes b(kPaint.upload); for (size_t i = 0; i + 4 <= b.size(); i += 4) { const auto v = dice(); std::memcpy(&b[i], &v, 4); } return b; };

    Car early{texture(2048, 12)}; fill(load, early, look[0], Way::copy_queue);
    check(card::install(why), ("install " + why).c_str()); check(card::install(why), "a second install is harmless");
    card::teach({model, glass, finish});
    card::wear(0, 1);
    for (int i = 0; i < 5; ++i) { card::step(); draw.frame(); }
    check(shows(read(draw, early), look[0], early) && card::state(0).textures == 0, "loaded before we looked: left as it was");

    // The three sizes of a car, each loaded another way, among other textures of the same kind.
    Car near_{texture(2048, 12)}, mid{texture(2048, 12, DXGI_FORMAT_BC1_UNORM)}, far_{texture(2048, 12, DXGI_FORMAT_BC1_TYPELESS)}, less{texture(1024, 11), 1, 11};
    std::vector<Car> others; std::vector<Bytes> theirs;
    for (int i = 0; i < 6; ++i) { others.push_back({texture(i % 2 ? 1024 : 2048, i % 2 ? 11 : 12), i % 2, i % 2 ? 11u : 12u}); theirs.push_back(noise()); fill(i % 3 ? draw : load, others[i], theirs[i], i % 3 ? Way::barriers : Way::copy_queue); }
    fill(load, near_, look[0], Way::copy_queue); fill(draw, mid, look[0], Way::barriers); fill(draw, far_, look[0], Way::quarters); fill(draw, less, look[0], Way::barriers);
    int f = settle(draw, 4); std::printf("  after %d frames\n", f);
    const auto all = [&](int l) { return shows(read(draw, near_), look[l], near_) && shows(read(draw, mid), look[l], mid) && shows(read(draw, far_), look[l], far_) && shows(read(draw, less), look[l], less); };
    check(f >= 0 && all(1), "all sizes of the car, all their levels, show the wanted livery");
    const auto same = [&] { for (size_t i = 0; i < others.size(); ++i) if (!shows(read(draw, others[i]), theirs[i], others[i])) return false; return true; };
    check(same(), "other textures of the same kind are untouched");
    bool each = true; for (int l = 0; l < n; ++l) { card::wear(0, l); f = settle(draw, 4); each &= f >= 0 && all(l); if (f > 60) std::printf("  %d frames for %s\n", f, model.looks[l].name.c_str()); }
    check(each, "every livery, one after the other");
    const int before = card::state(0).written; for (int i = 0; i < 20; ++i) { card::wear(0, n - 1); card::step(); draw.frame(); }
    check(card::state(0).written == before, "nothing is written twice");
    check(card::state(0).failed == 0, "each writing was read back right");

    // The game loads the car again, or a part of it.
    card::wear(0, 2); settle(draw, 4); fill(draw, mid, look[0], Way::barriers); f = settle(draw, 4); check(f >= 0 && all(2), "loaded again from the file: changed again");
    fill(draw, mid, look[0], Way::barriers, 0); Sleep(300); f = settle(draw, 4); check(f >= 0 && all(2), "only the largest level loaded again: changed again");
    // The texture moves, as when a runner tidies up its memory.
    Car moved{texture(2048, 12)}; draw.begin(); draw.barrier(mid.t.Get(), SHADER, SOURCE); draw.barrier(moved.t.Get(), COMMON, DEST);
    for (UINT i = 0; i < 12; ++i) { const auto a = part(moved.t.Get(), i), b = part(mid.t.Get(), i); draw.list->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); }
    draw.barrier(moved.t.Get(), DEST, SHADER); moved.rest = SHADER; draw.barrier(mid.t.Get(), SOURCE, SHADER); draw.end();
    f = settle(draw, 5); check(f >= 0, "a copy of the texture is found too");
    mid.t.Reset(); mid = moved; moved.t.Reset(); f = settle(draw, 4); check(f >= 0, "the old one is given back");
    Car whole{texture(2048, 12, DXGI_FORMAT_BC1_TYPELESS)}; draw.begin(); draw.barrier(far_.t.Get(), SHADER, SOURCE); draw.barrier(whole.t.Get(), COMMON, DEST); draw.list->CopyResource(whole.t.Get(), far_.t.Get());
    draw.barrier(whole.t.Get(), DEST, SHADER); whole.rest = SHADER; draw.barrier(far_.t.Get(), SOURCE, SHADER); draw.end(); far_.t.Reset(); far_ = whole; whole.t.Reset();
    f = settle(draw, 4); card::wear(0, 0); f = settle(draw, 4); check(f >= 0 && all(0), "copied as a whole, then changed");
    // The same texture object gets another picture. It is no longer ours.
    const auto other = noise(); card::wear(0, 1); settle(draw, 4); fill(draw, less, other, Way::barriers); card::wear(0, 2); f = settle(draw, 3);
    check(f >= 0 && shows(read(draw, less), other, less), "used again for another picture: left alone");
    // Other sizes, formats, counts.
    { Car odd{texture(2048, 1), 0, 1}; fill(draw, odd, look[0], Way::barriers); Car big{texture(512, 4), 2, 4}; fill(draw, big, look[0], Way::barriers); f = settle(draw, 4); check(f >= 0 && shows(read(draw, odd), look[0], odd) && shows(read(draw, big), look[2], big), "too few levels to be sure: left alone; a small one: changed"); }
    f = settle(draw, 3); check(f >= 0, "textures the game drops are dropped");
    // The glass and the finish, beside the paint: other formats, other sizes, other tiles.
    std::vector<Car> parts;
    for (int k = 1; k < 3; ++k) {
        const auto& m = k == 1 ? glass : finish; const auto& sh = m.shape; const UINT side = sh.side, levels = static_cast<UINT>(sh.levels);
        const DXGI_FORMAT flat = k == 1 ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC5_UNORM, open = k == 1 ? DXGI_FORMAT_BC3_TYPELESS : DXGI_FORMAT_BC5_TYPELESS;
        std::vector<Bytes> want; for (const auto& l : m.looks) want.push_back(linear(sh, l));
        Car a{texture(side, levels, flat), 0, levels, COMMON, &sh}, b{texture(side, levels, open), 0, levels, COMMON, &sh}, c{texture(side / 2, levels - 1, flat), 1, levels - 1, COMMON, &sh}, no{texture(side, levels, flat), 0, levels, COMMON, &sh};
        Bytes junk(sh.upload); for (size_t i = 0; i + 4 <= junk.size(); i += 4) { const auto v = dice(); std::memcpy(&junk[i], &v, 4); }
        fill(load, a, want[0], Way::copy_queue); fill(draw, b, want[0], Way::quarters); fill(draw, c, want[1], Way::barriers); fill(draw, no, junk, Way::barriers);
        bool good = true;
        for (const int l : {1, 0, 1}) {
            card::wear(k, l); f = settle(draw, 3, 400, k); good &= f >= 0;
            for (const Car* t : {&a, &b, &c}) good &= shows(read(draw, *t), want[l], *t);
        }
        check(good, k == 1 ? "the glass, all levels, there and back" : "the finish, all levels, there and back");
        check(shows(read(draw, no), junk, no) && card::state(k).failed == 0, "and nothing else of that kind");
        parts.push_back(a);
    }
    check(card::state(0).textures == 3 && shows(read(draw, near_), look[2], near_), "the paint did not notice");
    // A list that is recorded and then thrown away.
    card::wear(0, 1); for (int i = 0; i < 60 && !card::step(); ++i) Sleep(2);
    for (int i = 0; i < 3; ++i) { card::step(); Sleep(5); draw.begin(); draw.barrier(draw.canvas.Get(), COMMON, D3D12_BARRIER_LAYOUT_RENDER_TARGET); draw.barrier(draw.canvas.Get(), D3D12_BARRIER_LAYOUT_RENDER_TARGET, COMMON); must(draw.list->Close(), "close"); }
    f = settle(draw, 3, 1400); std::printf("  after %d frames\n", f); check(f >= 0 && shows(read(draw, near_), look[1], near_) && shows(read(draw, mid), look[1], mid), "a list that never ran: done again");

    // Many threads at once: some load, some draw, somebody changes the paint.
    std::atomic<bool> end = false; std::atomic<int> loads = 0; std::vector<std::thread> threads;
    for (int k = 0; k < 3; ++k) threads.emplace_back([&, k] {
        Line mine(k == 0 ? D3D12_COMMAND_LIST_TYPE_COPY : D3D12_COMMAND_LIST_TYPE_DIRECT); std::mt19937 r(k); Bytes junk(kPaint.upload, static_cast<uint8_t>(17 * k + 1));
        while (!end) { Car c{texture(2048, 12)}; const bool ours = r() % 2; fill(mine, c, ours ? look[r() % n] : junk, k ? Way::barriers : Way::copy_queue); if (k) for (int i = 0; i < 6; ++i) mine.frame(); ++loads; }
    });
    { const auto t0 = GetTickCount64(); while (GetTickCount64() - t0 < 6000) { card::wear(0, static_cast<int>(dice() % n)); for (int i = 0; i < 10; ++i) { card::step(); draw.frame(); Sleep(4); } } }
    end = true; for (auto& t : threads) t.join();
    card::wear(0, 0); f = settle(draw, 3, 1500); std::printf("  %d loads; %s\n", loads.load(), card::seen().c_str());
    check(f >= 0 && shows(read(draw, near_), look[0], near_) && shows(read(draw, mid), look[0], mid) && shows(read(draw, far_), look[0], far_), "after a rough time everything is right");
    check(same(), "and the others are still untouched");
    card::stop(); card::wear(0, 1); for (int i = 0; i < 40; ++i) { card::step(); draw.frame(); Sleep(5); } check(shows(read(draw, near_), look[0], near_), "stopped: nothing is touched any more");

    UINT64 errors = 0;
    if (g_notes) for (UINT64 i = 0; i < g_notes->GetNumStoredMessages(); ++i) {
        SIZE_T size = 0; g_notes->GetMessage(i, nullptr, &size); std::vector<char> m(size); auto* msg = reinterpret_cast<D3D12_MESSAGE*>(m.data()); g_notes->GetMessage(i, msg, &size);
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && ++errors <= 6) std::printf("D3D12: %.600s\n", msg->pDescription);
    }
    check(errors == 0, "Direct3D's own checker has no complaints");
    std::printf("%d of %d passed, Direct3D checker %s\n", g_all - g_bad, g_all, g_notes ? "on" : "not installed");
    return g_bad ? 1 : 0;
}
