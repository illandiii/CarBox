// The whole way of a page onto the glass, on Direct3D's software card: no game, no window.
#include "../src/screen.hpp"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
using Microsoft::WRL::ComPtr;

static int g_bad = 0, g_all = 0;
static void check(bool ok, const char* what)
{
    ++g_all;
    if (!ok) { ++g_bad; std::printf("FAIL %s\n", what); }
}
static void must(HRESULT hr, const char* what)
{
    if (FAILED(hr)) { std::printf("cannot test, %s 0x%08lX\n", what, static_cast<unsigned long>(hr)); std::exit(2); }
}

struct Card {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12InfoQueue> notes;
    UINT64 value = 0;
    void run(ID3D12CommandList* list)
    {
        queue->ExecuteCommandLists(1, &list);
        must(queue->Signal(fence.Get(), ++value), "signal");
        HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        must(fence->SetEventOnCompletion(value, e), "fence");
        WaitForSingleObject(e, 20000);
        CloseHandle(e);
    }
};

static ComPtr<ID3D12Resource> texture(Card& c, UINT w, UINT h, DXGI_FORMAT f)
{
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC1 d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.Format = f; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Device10> d10; must(c.device.As(&d10), "ID3D12Device10");
    ComPtr<ID3D12Resource> t;
    must(d10->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_BARRIER_LAYOUT_RENDER_TARGET, nullptr, nullptr, 0, nullptr, IID_PPV_ARGS(&t)), "texture");
    return t;
}

static void barrier(ID3D12GraphicsCommandList7* l, ID3D12Resource* t, D3D12_BARRIER_LAYOUT a, D3D12_BARRIER_LAYOUT b)
{
    D3D12_TEXTURE_BARRIER x{};
    x.SyncBefore = x.SyncAfter = D3D12_BARRIER_SYNC_ALL; x.AccessBefore = x.AccessAfter = D3D12_BARRIER_ACCESS_COMMON;
    x.LayoutBefore = a; x.LayoutAfter = b; x.pResource = t;
    D3D12_BARRIER_GROUP g{}; g.Type = D3D12_BARRIER_TYPE_TEXTURE; g.NumBarriers = 1; g.pTextureBarriers = &x;
    l->Barrier(1, &g);
}

// What a frame of the game does with the phone: draw on it, then hand it to the shaders.
struct Phone {
    Card& c;
    ComPtr<ID3D12Resource> glass, back;
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT w, h;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12GraphicsCommandList7> list7;
    Phone(Card& card, UINT ww, UINT hh, DXGI_FORMAT f) : c(card), w(ww), h(hh)
    {
        glass = texture(c, w, h, f);
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        must(c.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "heap");
        c.device->CreateRenderTargetView(glass.Get(), nullptr, heap->GetCPUDescriptorHandleForHeapStart());
        D3D12_HEAP_PROPERTIES p{}; p.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = UINT64(w) * 4 * h; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        must(c.device->CreateCommittedResource(&p, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back)), "readback");
        must(c.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
        must(c.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
        must(list.As(&list7), "list7");
        must(list->Close(), "close");
    }
    std::vector<uint8_t> frame(bool by_copy = false)
    {
        must(allocator->Reset(), "allocator reset");
        must(list->Reset(allocator.Get(), nullptr), "list reset");
        const float gray[]{.2f, .4f, .6f, 1.f};
        list->ClearRenderTargetView(heap->GetCPUDescriptorHandleForHeapStart(), gray, 0, nullptr);
        if (by_copy) {
            // The game can also refresh parts of the screen with copies of its own.
            barrier(list7.Get(), glass.Get(), D3D12_BARRIER_LAYOUT_RENDER_TARGET, D3D12_BARRIER_LAYOUT_COPY_DEST);
            barrier(list7.Get(), glass.Get(), D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_SOURCE);
        } else {
            barrier(list7.Get(), glass.Get(), D3D12_BARRIER_LAYOUT_RENDER_TARGET, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE);
            barrier(list7.Get(), glass.Get(), D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_COPY_SOURCE);
        }
        D3D12_TEXTURE_COPY_LOCATION to{}, from{};
        to.pResource = back.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Footprint = {glass->GetDesc().Format, w, h, 1, w * 4};
        from.pResource = glass.Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        barrier(list7.Get(), glass.Get(), D3D12_BARRIER_LAYOUT_COPY_SOURCE, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
        must(list->Close(), "close");
        c.run(list.Get());
        std::vector<uint8_t> out(size_t(w) * h * 4);
        void* p = nullptr; must(back->Map(0, nullptr, &p), "map");
        std::memcpy(out.data(), p, out.size()); back->Unmap(0, nullptr);
        return out;
    }
};

static std::shared_ptr<screen::Frame> picture(uint64_t serial, uint8_t seed)
{
    auto f = std::make_shared<screen::Frame>(); f->serial = serial; f->rgba.resize(512 * 1024 * 4);
    for (size_t i = 0; i < f->rgba.size(); ++i) f->rgba[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>(i * 31 + i / 2048 * 7 + seed);
    return f;
}

int main()
{
    Card c;
    ComPtr<ID3D12Debug> debug;
    const bool strict = SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    if (strict) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory; must(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "factory");
    ComPtr<IDXGIAdapter> warp; must(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "software card");
    must(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&c.device)), "device");
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 o{}; c.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &o, sizeof o);
    if (!o.EnhancedBarriersSupported) { std::puts("cannot test, no enhanced barriers"); return 2; }
    c.device.As(&c.notes);
    D3D12_COMMAND_QUEUE_DESC q{}; must(c.device->CreateCommandQueue(&q, IID_PPV_ARGS(&c.queue)), "queue");
    must(c.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&c.fence)), "fence");

    Phone early(c, 512, 1024, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB); // made before the hook, like the game's
    const auto plain = early.frame();
    std::string why;
    check(screen::install(why), ("install: " + why).c_str());
    check(screen::install(why), "a second install is harmless");
    check(early.frame() == plain, "without a page the game's picture is untouched");

    const auto one = picture(1, 0), two = picture(2, 90);
    screen::show(one);
    check(early.frame() == one->rgba, "first page, list made before the hook");
    check(screen::copied() == 1, "reported as shown");
    screen::show(two);
    check(early.frame() == two->rgba, "second page");
    check(early.frame(true) == two->rgba, "screen refreshed by the game's own copies");
    Phone late(c, 512, 1024, DXGI_FORMAT_R8G8B8A8_UNORM);
    check(late.frame() == two->rgba, "a screen made afterwards, other format");
    Phone other(c, 512, 512, DXGI_FORMAT_R8G8B8A8_UNORM), swapped(c, 1024, 512, DXGI_FORMAT_R8G8B8A8_UNORM);
    screen::show(nullptr); const auto a = other.frame(), b = swapped.frame(); screen::show(two);
    check(other.frame() == a && swapped.frame() == b, "textures of another size are left alone");
    for (uint64_t i = 3; i < 40; ++i) { const auto f = picture(i, uint8_t(i)); screen::show(f); if (late.frame() != f->rgba) { check(false, "many pages in a row"); break; } }
    check(screen::copied() == 39, "all of them were recorded");
    screen::show(nullptr);
    check(early.frame() == plain, "the screen goes back to the game");
    auto broken = std::make_shared<screen::Frame>(); broken->serial = 99; broken->rgba.resize(10);
    screen::show(broken);
    check(early.frame() == plain, "a picture of the wrong size is ignored");
    screen::show(nullptr);

    UINT64 errors = 0;
    if (c.notes) for (UINT64 i = 0; i < c.notes->GetNumStoredMessages(); ++i) {
        SIZE_T n = 0; c.notes->GetMessage(i, nullptr, &n); std::vector<char> m(n);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(m.data()); c.notes->GetMessage(i, msg, &n);
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) { ++errors; std::printf("D3D12: %s\n", msg->pDescription); }
    }
    check(errors == 0, "Direct3D's own checker has no complaints");
    std::printf("%d of %d passed, Direct3D checker %s; %s\n", g_all - g_bad, g_all, c.notes ? "on" : "not installed", screen::seen().c_str());
    return g_bad ? 1 : 0;
}
