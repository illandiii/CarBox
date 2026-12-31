// Loads livery-swap.asi from <temp>/packages/carbox/plugins with a stand-in for VISE and plays
// the script and the game: a window, a graphics card and the texture of a car. The plugin of
// the phone is loaded as well, because both listen at the same places of Direct3D.
//   livery_test.exe <livery-swap.asi> <phone-canvas.asi> <folder with real liveries>
#include "looks.hpp"
#include <vise.hpp>
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
using Microsoft::WRL::ComPtr;
static std::mutex g_lock;
static std::map<std::string, std::pair<vise_event_fn, void*>> g_on;
static std::vector<std::string> g_out, g_log;
static int bad = 0, all = 0;
static void check(bool ok, const char* what) { ++all; if (!ok) ++bad; std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); }
static void must(HRESULT hr) { if (FAILED(hr)) { std::printf("cannot test 0x%08lX\n", static_cast<unsigned long>(hr)); std::exit(2); } }
static std::string text(vise_str_view_t s) { return {s.data, static_cast<size_t>(s.len)}; }
static void VISE_CALL on_log(void*, vise_log_level_t, vise_str_view_t m) { std::lock_guard h(g_lock); g_log.push_back(text(m)); }
static vise_status_t VISE_CALL on_query(void*, vise_str_view_t, int32_t* out) { *out = 1; return VISE_OK; }
static vise_status_t VISE_CALL on_subscribe(void*, vise_str_view_t n, vise_event_fn f, void* u, vise_handle_t* out)
{
    g_on[text(n)] = {f, u}; *out = {}; out->id = static_cast<decltype(out->id)>(g_on.size()); return VISE_OK;
}
static vise_status_t VISE_CALL on_unsubscribe(void*, vise_handle_t) { return VISE_OK; }
static vise_status_t VISE_CALL on_emit(void*, vise_str_view_t, vise_str_view_t p, uint32_t) { std::lock_guard h(g_lock); g_out.push_back(text(p)); return VISE_OK; }
static void send(const char* n, const std::string& p) { const auto& f = g_on.at(n); f.first(f.second, {n, std::strlen(n)}, {p.data(), p.size()}); }
static void want(const std::string& look, const std::string& folder = "carbox/assets/looks/cadvsr23") { send("livery_swap:want", "{\"model\":\"cadvsr23\",\"look\":\"" + look + "\",\"folder\":\"" + folder + "\"}"); }
static bool among(const std::vector<std::string>& v, const char* part) { std::lock_guard h(g_lock); for (const auto& s : v) if (s.find(part) != s.npos) return true; return false; }

static constexpr looks::Shape kPaint(looks::kBC1, 2048);
static DXGI_FORMAT format(looks::Kind k) { return k == looks::kBC1 ? DXGI_FORMAT_BC1_UNORM_SRGB : k == looks::kBC3 ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC5_UNORM; }
struct Game {
    ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12Fence> fence; ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list; ComPtr<ID3D12GraphicsCommandList7> list7;
    ComPtr<ID3D12Resource> up, back, car, canvas, glass, finish; UINT64 value = 0;
    ComPtr<ID3D12Resource> buffer(D3D12_HEAP_TYPE type)
    {
        D3D12_HEAP_PROPERTIES p{}; p.Type = type; D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = looks::Shape(looks::kBC3, 2048).upload; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r; must(device->CreateCommittedResource(&p, D3D12_HEAP_FLAG_NONE, &d, type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r))); return r;
    }
    ComPtr<ID3D12Resource> picture(UINT side, UINT16 levels, DXGI_FORMAT f)
    {
        ComPtr<ID3D12Device10> d10; must(device.As(&d10)); D3D12_HEAP_PROPERTIES p{}; p.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC1 d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = d.Height = side; d.DepthOrArraySize = 1; d.MipLevels = levels; d.Format = f; d.SampleDesc.Count = 1;
        ComPtr<ID3D12Resource> t; must(d10->CreateCommittedResource3(&p, D3D12_HEAP_FLAG_NONE, &d, D3D12_BARRIER_LAYOUT_COMMON, nullptr, nullptr, 0, nullptr, IID_PPV_ARGS(&t))); return t;
    }
    Game()
    {
        ComPtr<IDXGIFactory4> f; must(CreateDXGIFactory2(0, IID_PPV_ARGS(&f))); ComPtr<IDXGIAdapter> warp; must(f->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        must(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))); D3D12_COMMAND_QUEUE_DESC q{}; must(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))); must(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        must(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))); must(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))); must(list.As(&list7)); must(list->Close());
        up = buffer(D3D12_HEAP_TYPE_UPLOAD); back = buffer(D3D12_HEAP_TYPE_READBACK); canvas = picture(64, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    void begin() { must(allocator->Reset()); must(list->Reset(allocator.Get(), nullptr)); }
    void end() { must(list->Close()); ID3D12CommandList* l = list.Get(); queue->ExecuteCommandLists(1, &l); must(queue->Signal(fence.Get(), ++value)); while (fence->GetCompletedValue() < value) Sleep(1); }
    void barrier(ID3D12Resource* t, D3D12_BARRIER_LAYOUT a, D3D12_BARRIER_LAYOUT b)
    {
        D3D12_TEXTURE_BARRIER x{}; x.SyncBefore = x.SyncAfter = D3D12_BARRIER_SYNC_ALL; x.AccessBefore = x.AccessAfter = D3D12_BARRIER_ACCESS_COMMON; x.LayoutBefore = a; x.LayoutAfter = b; x.pResource = t; x.Subresources.IndexOrFirstMipLevel = 0xFFFFFFFF;
        D3D12_BARRIER_GROUP g{}; g.Type = D3D12_BARRIER_TYPE_TEXTURE; g.NumBarriers = 1; g.pTextureBarriers = &x; list7->Barrier(1, &g);
    }
    void frame() { begin(); barrier(canvas.Get(), D3D12_BARRIER_LAYOUT_COMMON, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE); barrier(canvas.Get(), D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_COMMON); end(); }
    static D3D12_TEXTURE_COPY_LOCATION spot(ID3D12Resource* b, UINT i, const looks::Shape& sh) { const auto& l = sh.level[i]; D3D12_TEXTURE_COPY_LOCATION s{}; s.pResource = b; s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; s.PlacedFootprint.Offset = l.at; s.PlacedFootprint.Footprint = {format(sh.kind), l.blocks * 4, l.blocks * 4, 1, l.pitch}; return s; }
    static D3D12_TEXTURE_COPY_LOCATION part(ID3D12Resource* t, UINT i) { D3D12_TEXTURE_COPY_LOCATION s{}; s.pResource = t; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; s.SubresourceIndex = i; return s; }
    void load(const looks::Look& l) { load(car, kPaint, l); }
    void load(ComPtr<ID3D12Resource>& tex, const looks::Shape& sh, const looks::Look& l)
    {
        uint8_t* p = nullptr; must(up->Map(0, nullptr, reinterpret_cast<void**>(&p))); for (int i = 0; i < sh.levels; ++i) sh.rows(l.file.data(), i, p + sh.level[i].at); up->Unmap(0, nullptr);
        tex = picture(sh.side, static_cast<UINT16>(sh.levels), format(sh.kind)); begin(); barrier(tex.Get(), D3D12_BARRIER_LAYOUT_COMMON, D3D12_BARRIER_LAYOUT_COPY_DEST);
        for (UINT i = 0; i < static_cast<UINT>(sh.levels); ++i) { const auto a = part(tex.Get(), i), b = spot(up.Get(), i, sh); list->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); }
        barrier(tex.Get(), D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE); end();
    }
    // Which livery the largest level shows, or -1.
    int shows(const looks::Model& m) { return shows(m, car); }
    int shows(const looks::Model& m, const ComPtr<ID3D12Resource>& tex)
    {
        begin(); barrier(tex.Get(), D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_COPY_SOURCE); const auto a = spot(back.Get(), 0, m.shape), b = part(tex.Get(), 0); list->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); barrier(tex.Get(), D3D12_BARRIER_LAYOUT_COPY_SOURCE, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE); end();
        void* p = nullptr; must(back->Map(0, nullptr, &p)); static std::vector<uint8_t> rows(looks::Shape(looks::kBC3, 2048).upload); int found = -1;
        for (size_t i = 0; i < m.looks.size() && found < 0; ++i) { m.shape.rows(m.looks[i].file.data(), 0, rows.data()); if (!std::memcmp(p, rows.data(), size_t(m.shape.level[0].pitch) * m.shape.level[0].blocks)) found = static_cast<int>(i); }
        back->Unmap(0, nullptr); return found;
    }
    // Asks once a second, as the script does. Milliseconds, or -1.
    int until(const looks::Model& m, int look, int ms = 6000)
    {
        const auto t0 = GetTickCount64(); ULONGLONG asked = 0;
        for (;;) {
            const auto t = GetTickCount64(); if (t - asked > 1000) { want(m.looks[look].name); asked = t; }
            for (int i = 0; i < 5; ++i) { frame(); Sleep(8); }
            if (shows(m) == look) return static_cast<int>(GetTickCount64() - t0);
            if (GetTickCount64() - t0 > static_cast<ULONGLONG>(ms)) return -1;
        }
    }
};
struct Plugin {
    vise_plugin_entry_fn init = nullptr; vise_plugin_shutdown_fn stop = nullptr;
    explicit Plugin(const std::filesystem::path& p)
    {
        const HMODULE m = LoadLibraryW(p.c_str()); if (!m) { std::printf("cannot load, error %lu\n", GetLastError()); std::exit(2); }
        init = reinterpret_cast<vise_plugin_entry_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_init"))); stop = reinterpret_cast<vise_plugin_shutdown_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_shutdown")));
    }
};
int wmain(int argc, wchar_t** argv)
{
    if (argc != 4) return 2;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("livery-test-" + std::to_string(GetCurrentProcessId())); const auto packages = root / "packages", folder = packages / "carbox/assets/looks/cadvsr23";
    fs::create_directories(folder); fs::create_directories(packages / "carbox/plugins"); fs::create_directories(packages / "carbox/assets/looks/odd"); fs::create_directories(packages / "empty");
    fs::copy_file(argv[1], packages / "carbox/plugins/livery-swap.asi"); fs::copy_file(argv[2], packages / "carbox/plugins/phone-canvas.asi");
    for (const auto& e : fs::directory_iterator(argv[3])) if (e.path().extension() == L".pack") fs::copy_file(e.path(), folder / e.path().filename());
    for (const char* part : {"glass.bc3", "finish.bc5"}) fs::copy(fs::path(argv[3]) / part, folder / part);
    { std::ofstream(packages / "carbox/assets/looks/odd/a.pack") << "short"; }
    looks::Model m, glass, finish; std::string why; check(looks::load(folder, looks::kBC1, m, why) && looks::load(folder / "glass.bc3", looks::kBC3, glass, why) && looks::load(folder / "finish.bc5", looks::kBC5, finish, why), "liveries read"); if (m.looks.size() < 3) return 1;
    vise_host_api_v1 host{}; host.size = sizeof host; host.abi_major = VISE_ABI_MAJOR; host.abi_minor = VISE_ABI_MINOR;
    host.log = on_log; host.query_capability = on_query; host.subscribe_event = on_subscribe; host.unsubscribe_event = on_unsubscribe; host.emit_event = on_emit;
    vise_plugin_info_v1 info{}; info.size = sizeof info;
    const Plugin livery(packages / "carbox/plugins/livery-swap.asi"), phone(packages / "carbox/plugins/phone-canvas.asi");
    check(livery.init && livery.stop && phone.init && phone.stop, "exports");
    check(livery.init(&host, &info) == VISE_OK && g_on.size() == 1, "starts"); check(phone.init(&host, &info) == VISE_OK, "the phone's plugin too");
    Sleep(1200); check(!among(g_log, "watching"), "does nothing before the game has a window");
    Game game; const HWND w = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"livery test", WS_POPUP | WS_VISIBLE, 0, 0, 640, 360, nullptr, nullptr, nullptr, nullptr);
    for (int i = 0; i < 900 && !among(g_log, "watching"); ++i) { MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); Sleep(10); }
    check(among(g_log, "watching") && !among(g_log, "late"), "watches once the window has been there for a while"); DestroyWindow(w);
    game.load(m.looks[0]); for (int i = 0; i < 40; ++i) { game.frame(); Sleep(10); } check(game.shows(m) == 0, "nobody asked: the car keeps what it has");
    int t = game.until(m, 1); std::printf("  first change after %d ms\n", t); check(t >= 0 && t < 2500, "the wanted livery");
    int slow = 0; bool each = true; for (int i = 0; i < static_cast<int>(m.looks.size()); ++i) { t = game.until(m, i); each &= t >= 0; slow = std::max(slow, t); } std::printf("  slowest change %d ms\n", slow); check(each && slow < 1500, "every livery, quickly");
    // What goes with each livery: its own picture, or the one for all others.
    game.load(game.glass, glass.shape, glass.looks[0]); game.load(game.finish, finish.shape, finish.looks[0]);
    each = true; const auto parts = [&](int i) { const auto own = [&](const looks::Model& p) { const int o = p.find(m.looks[i].name); return o >= 0 ? o : p.find("other"); }; return game.shows(glass, game.glass) == own(glass) && game.shows(finish, game.finish) == own(finish); };
    for (int i = 0; i < static_cast<int>(m.looks.size()); ++i) { each &= game.until(m, i) >= 0; bool fits = false; for (int k = 0; k < 80 && !(fits = parts(i)); ++k) { if (k % 20 == 0) want(m.looks[i].name); game.frame(); Sleep(10); } each &= fits; }
    check(each, "the glass and the finish of every livery");
    // The phone comes out: its plugin now builds on what is there.
    send("phone_canvas:show", R"({"app":"a","page":7,"parts":["fill\tFF0000FF","text\t0\t0\t400\t60\t30\t700\tl\tFFFFFFFF\t1\tCiao"]})"); for (int i = 0; i < 40; ++i) { send("phone_canvas:hold", R"({"app":"a","page":7})"); game.frame(); Sleep(20); }
    each = true; for (int i = 0; i < 3; ++i) each &= game.until(m, i) >= 0; check(each, "with the phone in hand");
    send("phone_canvas:hide", R"({"app":"a"})"); game.load(m.looks[2]); t = game.until(m, 1); check(t >= 0, "the car is loaded again, with the phone away");
    std::string kept; for (int i = 0; i < 5; ++i) { want(m.looks[1].name); game.frame(); Sleep(600); } { std::ifstream in(root / "livery-swap.txt"); std::getline(in, kept); } check(kept == "cadvsr23 " + m.looks[1].name, "written down for the next start");
    want("nothing"); Sleep(400); want(m.looks[1].name, "../secret"); want(m.looks[1].name, "carbox/assets/looks/odd"); Sleep(400);
    check(among(g_out, "no such livery") && among(g_out, "no liveries for this car") && among(g_log, "not a packed picture"), "bad names and bad files are said and ignored");
    check(game.until(m, 0) >= 0, "and it goes on");
    const auto t0 = GetTickCount64(); livery.stop(&host); phone.stop(&host); check(GetTickCount64() - t0 < 1500, "stops at once");
    game.load(m.looks[2]); for (int i = 0; i < 40; ++i) { game.frame(); Sleep(5); } check(game.shows(m) == 2, "after that nothing is touched");
    { std::lock_guard h(g_lock); for (size_t i = 0; i < g_log.size() && i < 24; ++i) std::printf("  %s\n", g_log[i].c_str()); }
    std::error_code ec; fs::remove_all(root, ec);
    std::printf("%d of %d passed\n", all - bad, all);
    return bad ? 1 : 0;
}
