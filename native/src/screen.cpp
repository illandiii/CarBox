#include "screen.hpp"
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

using Microsoft::WRL::ComPtr;

extern const size_t kBarrierSlot, kResetSlot, kExecuteSlot;

namespace screen {
namespace {

constexpr UINT W = 512, H = 1024, PITCH = W * 4;
// An upload may still be read by the graphics card a few frames after it was recorded.
constexpr size_t kRing = 12;
constexpr size_t kTables = 8;

using Barrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT32, const D3D12_BARRIER_GROUP*);
using Reset = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

std::atomic<bool> g_wanted{false};
std::atomic<uint64_t> g_copied{0}, g_calls{0}, g_leaving{0}, g_copies{0};
std::mutex g_frame_lock;
std::shared_ptr<const Frame> g_frame;

// The runtime can keep more than one method table for its lists: one for closed lists, one
// for open ones, private copies. Each wrapped table has its own callback, so a call always
// goes on to the method that table had.
std::array<std::atomic<void*>, kTables> g_table{}, g_barrier{}, g_reset{};
std::atomic<Execute> g_execute{nullptr};
std::mutex g_wrap_lock;

void** table_of(void* object) { return *static_cast<void***>(object); }

bool swap_slot(void** slot, void* mine, void** before)
{
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old))
        return false;
    void* was = InterlockedExchangePointer(slot, mine);
    DWORD ignore = 0;
    VirtualProtect(slot, sizeof(void*), old, &ignore);
    if (before)
        *before = was;
    return true;
}

bool phone_screen(const D3D12_RESOURCE_DESC& d)
{
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Width == W && d.Height == H &&
           d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1 &&
           (d.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || d.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
            d.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS);
}

struct Ring {
    ComPtr<ID3D12Device> device;
    std::array<ComPtr<ID3D12Resource>, kRing> buffer;
    std::array<uint8_t*, kRing> memory{};
    size_t active = kRing - 1;
    uint64_t serial = 0;

    bool open(ID3D12GraphicsCommandList7* list)
    {
        ComPtr<ID3D12Device> now;
        if (FAILED(list->GetDevice(IID_PPV_ARGS(&now))))
            return false;
        if (device == now)
            return true;
        Ring fresh;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = UINT64(PITCH) * H;
        d.Height = 1;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (size_t i = 0; i < kRing; ++i) {
            void* p = nullptr;
            if (FAILED(now->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                    nullptr, IID_PPV_ARGS(&fresh.buffer[i]))) ||
                FAILED(fresh.buffer[i]->Map(0, nullptr, &p)))
                return false;
            fresh.memory[i] = static_cast<uint8_t*>(p);
        }
        fresh.device = now;
        *this = std::move(fresh);
        return true;
    }
};
std::mutex g_ring_lock;
Ring g_ring;

D3D12_TEXTURE_BARRIER step(ID3D12Resource* texture, D3D12_BARRIER_SYNC sync0, D3D12_BARRIER_SYNC sync1,
                           D3D12_BARRIER_ACCESS access0, D3D12_BARRIER_ACCESS access1, D3D12_BARRIER_LAYOUT layout0,
                           D3D12_BARRIER_LAYOUT layout1)
{
    D3D12_TEXTURE_BARRIER b{};
    b.SyncBefore = sync0;
    b.SyncAfter = sync1;
    b.AccessBefore = access0;
    b.AccessAfter = access1;
    b.LayoutBefore = layout0;
    b.LayoutAfter = layout1;
    b.pResource = texture;
    return b;
}

void copy_page(ID3D12GraphicsCommandList7* list, ID3D12Resource* texture, const D3D12_RESOURCE_DESC& desc,
               D3D12_BARRIER_LAYOUT layout, Barrier original)
{
    std::shared_ptr<const Frame> frame;
    {
        std::lock_guard hold(g_frame_lock);
        frame = g_frame;
    }
    if (!frame || frame->rgba.size() != size_t(PITCH) * H)
        return;
    std::lock_guard hold(g_ring_lock);
    if (!g_ring.open(list))
        return;
    if (g_ring.serial != frame->serial) {
        g_ring.active = (g_ring.active + 1) % kRing;
        std::memcpy(g_ring.memory[g_ring.active], frame->rgba.data(), frame->rgba.size());
        g_ring.serial = frame->serial;
    }
    const bool drawn = layout == D3D12_BARRIER_LAYOUT_RENDER_TARGET;
    const auto put = [&](const D3D12_TEXTURE_BARRIER& b) {
        D3D12_BARRIER_GROUP g{};
        g.Type = D3D12_BARRIER_TYPE_TEXTURE;
        g.NumBarriers = 1;
        g.pTextureBarriers = &b;
        original(list, 1, &g);
    };
    if (drawn)
        put(step(texture, D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COMMON,
                 D3D12_BARRIER_ACCESS_COPY_DEST, D3D12_BARRIER_LAYOUT_RENDER_TARGET, D3D12_BARRIER_LAYOUT_COPY_DEST));
    else
        put(step(texture, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST,
                 D3D12_BARRIER_ACCESS_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_DEST));
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = texture;
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.pResource = g_ring.buffer[g_ring.active].Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint = {desc.Format, W, H, 1, PITCH};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    if (drawn)
        put(step(texture, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_ACCESS_COPY_DEST,
                 D3D12_BARRIER_ACCESS_COMMON, D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_RENDER_TARGET));
    g_copied.store(frame->serial, std::memory_order_release);
    g_copies.fetch_add(1, std::memory_order_relaxed);
}

template <size_t I>
void STDMETHODCALLTYPE on_barrier(ID3D12GraphicsCommandList7* list, UINT32 count, const D3D12_BARRIER_GROUP* groups)
{
    const auto original = reinterpret_cast<Barrier>(g_barrier[I].load(std::memory_order_acquire));
    if (g_wanted.load(std::memory_order_acquire) && groups) {
        g_calls.fetch_add(1, std::memory_order_relaxed);
        for (UINT32 i = 0; i < count; ++i) {
            const auto& g = groups[i];
            if (g.Type != D3D12_BARRIER_TYPE_TEXTURE || !g.pTextureBarriers)
                continue;
            for (UINT32 j = 0; j < g.NumBarriers; ++j) {
                const auto& b = g.pTextureBarriers[j];
                const auto from = b.LayoutBefore;
                if (!b.pResource || b.LayoutAfter == from ||
                    (from != D3D12_BARRIER_LAYOUT_RENDER_TARGET && from != D3D12_BARRIER_LAYOUT_COPY_DEST))
                    continue;
                const auto desc = b.pResource->GetDesc();
                if (!phone_screen(desc))
                    continue;
                g_leaving.fetch_add(1, std::memory_order_relaxed);
                if (list->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT)
                    copy_page(list, b.pResource, desc, from, original);
            }
        }
    }
    original(list, count, groups);
}

template <size_t I>
HRESULT STDMETHODCALLTYPE on_reset(ID3D12GraphicsCommandList* list, ID3D12CommandAllocator* allocator,
                                   ID3D12PipelineState* state);

template <size_t... I>
constexpr std::array<Barrier, sizeof...(I)> barriers(std::index_sequence<I...>) { return {&on_barrier<I>...}; }
template <size_t... I>
constexpr std::array<Reset, sizeof...(I)> resets(std::index_sequence<I...>) { return {&on_reset<I>...}; }
const auto kBarriers = barriers(std::make_index_sequence<kTables>());
const auto kResets = resets(std::make_index_sequence<kTables>());

bool known(void** table)
{
    for (const auto& t : g_table)
        if (t.load(std::memory_order_acquire) == table)
            return true;
    return false;
}

// Publish what the table had before anyone can reach our callback.
bool wrap(void** table)
{
    std::lock_guard hold(g_wrap_lock);
    if (known(table))
        return true;
    size_t at = 0;
    while (at < kTables && g_table[at].load())
        ++at;
    if (at == kTables)
        return false;
    void* barrier = table[kBarrierSlot];
    void* reset = table[kResetSlot];
    // A copy of a table that is ours already: go on to the real method, not to ourselves.
    for (size_t i = 0; i < kTables; ++i) {
        if (barrier == reinterpret_cast<void*>(kBarriers[i]))
            barrier = g_barrier[i].load();
        if (reset == reinterpret_cast<void*>(kResets[i]))
            reset = g_reset[i].load();
    }
    if (!barrier || !reset)
        return false;
    g_barrier[at].store(barrier, std::memory_order_release);
    g_reset[at].store(reset, std::memory_order_release);
    g_table[at].store(table, std::memory_order_release);
    if (!swap_slot(&table[kBarrierSlot], reinterpret_cast<void*>(kBarriers[at]), nullptr)) {
        g_table[at].store(nullptr);
        return false;
    }
    swap_slot(&table[kResetSlot], reinterpret_cast<void*>(kResets[at]), nullptr);
    return true;
}

// A list from a pool can be opened again on another table than the one it was closed on.
template <size_t I>
HRESULT STDMETHODCALLTYPE on_reset(ID3D12GraphicsCommandList* list, ID3D12CommandAllocator* allocator,
                                   ID3D12PipelineState* state)
{
    void** before = table_of(list);
    const HRESULT hr = reinterpret_cast<Reset>(g_reset[I].load(std::memory_order_acquire))(list, allocator, state);
    if (FAILED(hr) || !g_wanted.load(std::memory_order_acquire))
        return hr;
    void** now = table_of(list);
    if (now == before)
        return hr;
    void* method = now[kBarrierSlot];
    for (const auto mine : kBarriers)
        if (method == reinterpret_cast<void*>(mine))
            return hr;
    // Private tables come and go. One callback per method is enough for all of them.
    for (size_t i = 0; i < kTables; ++i)
        if (method && method == g_barrier[i].load(std::memory_order_acquire)) {
            swap_slot(&now[kBarrierSlot], reinterpret_cast<void*>(kBarriers[i]), nullptr);
            return hr;
        }
    ComPtr<ID3D12GraphicsCommandList7> list7;
    if (SUCCEEDED(list->QueryInterface(IID_PPV_ARGS(&list7))) && table_of(list7.Get()) == now)
        wrap(now);
    return hr;
}

void STDMETHODCALLTYPE on_execute(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists)
{
    for (UINT i = 0; lists && i < count; ++i) {
        if (!lists[i] || known(table_of(lists[i])))
            continue;
        ComPtr<ID3D12GraphicsCommandList7> list;
        if (SUCCEEDED(lists[i]->QueryInterface(IID_PPV_ARGS(&list))))
            wrap(table_of(list.Get()));
    }
    g_execute.load(std::memory_order_acquire)(queue, count, lists);
}

std::string code(const char* what, HRESULT hr)
{
    char s[96];
    std::snprintf(s, sizeof s, "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
    return s;
}

} // namespace

bool install(std::string& why)
{
    static std::mutex lock;
    static bool done = false;
    std::lock_guard hold(lock);
    if (done)
        return true;
    const HMODULE lib = GetModuleHandleW(L"d3d12.dll");
    const auto create = lib ? reinterpret_cast<CreateDevice>(
                                  reinterpret_cast<void*>(GetProcAddress(lib, "D3D12CreateDevice")))
                            : nullptr;
    if (!create) {
        why = "Direct3D 12 is not loaded";
        return false;
    }
    // The runtime hands out the one device it already made for this graphics card. The lists
    // and the queue below only serve to find the method tables.
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12GraphicsCommandList7> list7;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HRESULT hr = create(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    if (SUCCEEDED(hr)) hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
    if (SUCCEEDED(hr)) hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list));
    if (SUCCEEDED(hr)) hr = device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
    if (FAILED(hr)) {
        why = code("Direct3D 12 did not give a device", hr);
        return false;
    }
    if (FAILED(hr = list.As(&list7))) {
        why = code("this Direct3D 12 has no enhanced barriers", hr);
        return false;
    }
    if (!wrap(table_of(list7.Get()))) {
        why = "the command list table cannot be written";
        return false;
    }
    list->Close();
    void** table = table_of(queue.Get());
    g_execute.store(reinterpret_cast<Execute>(table[kExecuteSlot]), std::memory_order_release);
    if (!swap_slot(&table[kExecuteSlot], reinterpret_cast<void*>(&on_execute), nullptr)) {
        why = "the command queue table cannot be written";
        return false;
    }
    // Callbacks are in Direct3D's tables from here on: neither they nor the tables may go.
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&g_wanted), &self);
    (void)device.Detach();
    (void)queue.Detach();
    done = true;
    return true;
}

void show(std::shared_ptr<const Frame> frame)
{
    const bool on = frame != nullptr;
    {
        std::lock_guard hold(g_frame_lock);
        g_frame = std::move(frame);
    }
    g_wanted.store(on, std::memory_order_release);
}

uint64_t copied() { return g_copied.load(std::memory_order_acquire); }

std::string seen()
{
    size_t tables = 0;
    for (const auto& t : g_table)
        tables += t.load() != nullptr;
    char s[160];
    std::snprintf(s, sizeof s, "barrier calls %llu, phone-sized textures leaving %llu, copies %llu, tables %zu",
                  static_cast<unsigned long long>(g_calls.load()), static_cast<unsigned long long>(g_leaving.load()),
                  static_cast<unsigned long long>(g_copies.load()), tables);
    return s;
}

} // namespace screen
