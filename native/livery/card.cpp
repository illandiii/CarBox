#include "card.hpp"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <mutex>
#include <utility>

using Microsoft::WRL::ComPtr;

extern const size_t kBarrierSlot, kResetSlot, kRegionSlot, kResourceSlot, kExecuteSlot;

namespace card {
namespace {

using List = ID3D12GraphicsCommandList;
using Barrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT32, const D3D12_BARRIER_GROUP*);
using Reset = HRESULT(STDMETHODCALLTYPE*)(List*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using Region = void(STDMETHODCALLTYPE*)(List*, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT, const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*);
using Whole = void(STDMETHODCALLTYPE*)(List*, ID3D12Resource*, ID3D12Resource*);
using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

constexpr size_t kTables = 12;
constexpr size_t kSlots = 1024;  // readbacks under way
constexpr ULONGLONG kPatience = 4000, kSettle = 60, kQuiet = 250;
constexpr int kTries = 6;
constexpr UINT kAll = 0xFFFFFFFF;
constexpr uint64_t kEmpty = 0x7E5A11C0DE5A7E31;

// ---- what is known -------------------------------------------------------------------

struct Texture {
    ID3D12Resource* at = nullptr; // one reference of our own, so the address stays taken
    looks::Kind kind = looks::kBC1;
    int side = 0;
    UINT count = 0;               // levels it has
    D3D12_BARRIER_LAYOUT layout = D3D12_BARRIER_LAYOUT_COMMON;
    int model = -1, look = -1;
    int probes = 0;               // readbacks under way
    ULONGLONG touched = 0;        // when the game last copied into it
    bool writing = false;
    int tries = 0;
};
struct Slot {
    bool used = false;
    ID3D12Resource* of = nullptr;
    bool proof = false; // of our own writing
    int look = -1;
    ULONGLONG since = 0, full = 0;
};

std::mutex g_lock; // for all of this
std::vector<looks::Model> g_models;
std::vector<int> g_wanted;
std::array<std::atomic<UINT>, looks::kKinds> g_most{}; // the largest side of each kind there is
std::vector<Texture> g_textures;
std::array<Slot, kSlots> g_slots;
size_t g_next = 0;
ComPtr<ID3D12Device> g_device;
ComPtr<ID3D12Resource> g_back;
uint8_t* g_back_memory = nullptr;
struct Upload {
    int model = -1, look = -1;
    ComPtr<ID3D12Resource> buffer;
};
std::vector<Upload> g_uploads;
struct Tally {
    int written = 0, failed = 0;
};
std::vector<Tally> g_tally;

// Cheap answers for the hooks, which the game calls thousands of times per frame.
std::atomic<bool> g_on{false}, g_work{false};
std::array<std::atomic<uint64_t>, 64> g_filter{};
std::atomic<uint64_t> g_copies{0}, g_fits{0}, g_probed{0}, g_same{0}, g_leaving{0}, g_injected{0}, g_full{0};

size_t hash(const void* p) { return (reinterpret_cast<uintptr_t>(p) >> 4) * 0x9E3779B97F4A7C15ull >> 52; }
bool maybe(const void* p)
{
    const auto h = hash(p);
    return g_filter[h >> 6].load(std::memory_order_relaxed) >> (h & 63) & 1;
}
void refilter()
{
    std::array<uint64_t, 64> f{};
    for (const auto& t : g_textures)
        f[hash(t.at) >> 6] |= 1ull << (hash(t.at) & 63);
    for (size_t i = 0; i < f.size(); ++i)
        g_filter[i].store(f[i], std::memory_order_relaxed);
}
Texture* find(const ID3D12Resource* r)
{
    for (auto& t : g_textures)
        if (t.at == r)
            return &t;
    return nullptr;
}

// kKinds: none of ours.
looks::Kind kind_of(DXGI_FORMAT f)
{
    switch (f) {
    case DXGI_FORMAT_BC1_TYPELESS: case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: return looks::kBC1;
    case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB: return looks::kBC3;
    case DXGI_FORMAT_BC5_TYPELESS: case DXGI_FORMAT_BC5_UNORM: return looks::kBC5;
    default: return looks::kKinds;
    }
}
DXGI_FORMAT format_of(looks::Kind k) { return k == looks::kBC1 ? DXGI_FORMAT_BC1_UNORM : k == looks::kBC3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC5_UNORM; }

// Could it be a picture of a livery? Then `print` is the level that tells which.
struct Fit {
    looks::Kind kind = looks::kKinds;
    int side = 0;
    UINT print = 0, count = 0;
    explicit operator bool() const { return kind != looks::kKinds; }
};
Fit fits(const D3D12_RESOURCE_DESC& d)
{
    const auto kind = kind_of(d.Format);
    if (kind == looks::kKinds || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width != d.Height || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1 || d.Width > g_most[kind].load(std::memory_order_relaxed))
        return {};
    // A picture may lack levels at the top, or have a few less at the bottom.
    const UINT64 least = looks::print_blocks(kind) * 4ull;
    for (UINT level = 1; least << level <= d.Width; ++level)
        if (d.Width == least << level)
            return d.MipLevels > level && !(d.Width >> (d.MipLevels - 1u) == 0) ? Fit{kind, static_cast<int>(d.Width), level, d.MipLevels} : Fit{};
    return {};
}

bool buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, size_t size, ComPtr<ID3D12Resource>& out, uint8_t** memory)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    void* p = nullptr;
    const auto state = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&out))) || FAILED(out->Map(0, nullptr, &p)))
        return false;
    *memory = static_cast<uint8_t*>(p);
    return true;
}

// The card of the first texture that fits. All others must be on the same one.
bool ready(ID3D12Resource* r)
{
    ComPtr<ID3D12Device> device;
    if (FAILED(r->GetDevice(IID_PPV_ARGS(&device))))
        return false;
    if (g_device)
        return g_device == device;
    ComPtr<ID3D12Resource> back;
    uint8_t* memory = nullptr;
    if (!buffer(device.Get(), D3D12_HEAP_TYPE_READBACK, kSlots * looks::kPrintMost, back, &memory))
        return false;
    g_device = device;
    g_back = back;
    g_back_memory = memory;
    return true;
}

// ---- reading back --------------------------------------------------------------------

int take_slot(ID3D12Resource* of, looks::Kind kind, bool proof, int look)
{
    for (size_t i = 0; i < kSlots; ++i) {
        const size_t at = (g_next + i) % kSlots;
        if (g_slots[at].used)
            continue;
        g_next = at + 1;
        auto* p = g_back_memory + at * looks::kPrintMost;
        for (size_t row = 0; row < looks::print_blocks(kind); ++row)
            for (const size_t x : {size_t{0}, looks::kPrintPitch - 8})
                std::memcpy(p + row * looks::kPrintPitch + x, &kEmpty, 8);
        g_slots[at] = {true, of, proof, look, GetTickCount64(), 0};
        g_probed.fetch_add(1, std::memory_order_relaxed);
        return static_cast<int>(at);
    }
    g_full.fetch_add(1, std::memory_order_relaxed);
    return -1;
}
D3D12_TEXTURE_COPY_LOCATION slot_place(int slot, looks::Kind kind)
{
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = g_back.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint.Offset = slot * looks::kPrintMost;
    to.PlacedFootprint.Footprint = {format_of(kind), looks::print_blocks(kind) * 4, looks::print_blocks(kind) * 4, 1, looks::kPrintPitch};
    return to;
}

Texture* adopt(ID3D12Resource* r, const Fit& f)
{
    if (auto* t = find(r))
        return t;
    if (!ready(r))
        return nullptr;
    r->AddRef();
    Texture t;
    t.at = r;
    t.kind = f.kind;
    t.side = f.side;
    t.count = f.count;
    g_textures.push_back(t);
    refilter();
    return &g_textures.back();
}

// The game just recorded a copy into level `level` of `to`. Copies the same thing to us:
// its source is where a copy may read from at this point of the list, so no barrier is needed.
void copied(List* list, ID3D12Resource* to, UINT level, const D3D12_TEXTURE_COPY_LOCATION& from, Region region)
{
    const auto fit = fits(to->GetDesc());
    if (!fit)
        return;
    g_fits.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard hold(g_lock);
    if (g_models.empty())
        return;
    const bool print = level == fit.print;
    auto* t = print ? adopt(to, fit) : find(to);
    if (!t)
        return;
    t->touched = GetTickCount64();
    t->tries = 0;
    if (t->model >= 0)
        t->look = -1; // no longer known what it shows
    if (!print)
        return;
    const int slot = take_slot(to, fit.kind, false, -1);
    if (slot < 0)
        return;
    ++t->probes;
    if (from.Type == D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX) {
        const auto back = slot_place(slot, fit.kind);
        region(list, &back, 0, 0, 0, &from, nullptr);
        return;
    }
    const auto& f = from.PlacedFootprint;
    const UINT64 at = slot * looks::kPrintMost;
    if (f.Footprint.RowPitch == looks::kPrintPitch)
        list->CopyBufferRegion(g_back.Get(), at, from.pResource, f.Offset, looks::print_size(fit.kind));
    else
        for (UINT64 row = 0; row < looks::print_blocks(fit.kind); ++row)
            list->CopyBufferRegion(g_back.Get(), at + row * looks::kPrintPitch, from.pResource, f.Offset + row * f.Footprint.RowPitch, looks::kPrintPitch);
}

bool covers(const D3D12_BARRIER_SUBRESOURCE_RANGE& r, UINT level)
{
    if (!r.NumMipLevels)
        return r.IndexOrFirstMipLevel == kAll || r.IndexOrFirstMipLevel == level;
    return level >= r.IndexOrFirstMipLevel && level - r.IndexOrFirstMipLevel < r.NumMipLevels;
}
D3D12_TEXTURE_BARRIER turn(ID3D12Resource* r, D3D12_BARRIER_LAYOUT from, D3D12_BARRIER_LAYOUT to);
void put(ID3D12GraphicsCommandList7* list, Barrier original, const D3D12_TEXTURE_BARRIER& b);

// A texture was filled some other way, and the game is about to call it finished. This is the
// moment to read it, before its barrier.
void leaving(ID3D12GraphicsCommandList7* list, const D3D12_TEXTURE_BARRIER& b, Barrier original, Region region)
{
    const auto fit = fits(b.pResource->GetDesc());
    if (!fit || !covers(b.Subresources, fit.print))
        return;
    std::lock_guard hold(g_lock);
    if (g_models.empty() || find(b.pResource))
        return;
    auto* t = adopt(b.pResource, fit);
    if (!t)
        return;
    t->touched = GetTickCount64();
    const int slot = take_slot(t->at, fit.kind, false, -1);
    if (slot < 0)
        return;
    ++t->probes;
    const auto level = fit.print;
    auto a = turn(t->at, D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_SOURCE);
    a.Subresources.IndexOrFirstMipLevel = level;
    put(list, original, a);
    const auto back = slot_place(slot, fit.kind);
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = t->at;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = level;
    region(list, &back, 0, 0, 0, &from, nullptr);
    a = turn(t->at, D3D12_BARRIER_LAYOUT_COPY_SOURCE, D3D12_BARRIER_LAYOUT_COPY_DEST);
    a.Subresources.IndexOrFirstMipLevel = level;
    put(list, original, a);
}

// ---- writing -------------------------------------------------------------------------

D3D12_TEXTURE_BARRIER turn(ID3D12Resource* r, D3D12_BARRIER_LAYOUT from, D3D12_BARRIER_LAYOUT to)
{
    D3D12_TEXTURE_BARRIER b{};
    const auto access = [](D3D12_BARRIER_LAYOUT l) {
        return l == D3D12_BARRIER_LAYOUT_COPY_DEST ? D3D12_BARRIER_ACCESS_COPY_DEST : l == D3D12_BARRIER_LAYOUT_COPY_SOURCE ? D3D12_BARRIER_ACCESS_COPY_SOURCE
             : l == D3D12_BARRIER_LAYOUT_UNDEFINED ? D3D12_BARRIER_ACCESS_NO_ACCESS : D3D12_BARRIER_ACCESS_COMMON;
    };
    const auto sync = [](D3D12_BARRIER_LAYOUT l) {
        return l == D3D12_BARRIER_LAYOUT_COPY_DEST || l == D3D12_BARRIER_LAYOUT_COPY_SOURCE ? D3D12_BARRIER_SYNC_COPY : D3D12_BARRIER_SYNC_ALL;
    };
    b.LayoutBefore = from;
    b.LayoutAfter = to;
    b.AccessBefore = access(from);
    b.AccessAfter = access(to);
    b.SyncBefore = sync(from);
    b.SyncAfter = sync(to);
    b.pResource = r;
    b.Subresources.IndexOrFirstMipLevel = kAll;
    return b;
}
void put(ID3D12GraphicsCommandList7* list, Barrier original, const D3D12_TEXTURE_BARRIER& b)
{
    D3D12_BARRIER_GROUP g{};
    g.Type = D3D12_BARRIER_TYPE_TEXTURE;
    g.NumBarriers = 1;
    g.pTextureBarriers = &b;
    original(list, 1, &g);
}

ID3D12Resource* upload_of(int model, int look)
{
    for (const auto& u : g_uploads)
        if (u.model == model && u.look == look)
            return u.buffer.Get();
    return nullptr;
}
bool due(const Texture& t, ULONGLONG now)
{
    return t.model >= 0 && g_wanted[t.model] >= 0 && t.look != g_wanted[t.model] && !t.writing && !t.probes && t.tries < kTries && now - t.touched > kQuiet;
}

// Into a list of the game, right before a barrier of its own: outside of any drawing pass.
void write(ID3D12GraphicsCommandList7* list, UINT32 count, const D3D12_BARRIER_GROUP* groups, Barrier original)
{
    std::unique_lock hold(g_lock, std::try_to_lock);
    if (!hold)
        return; // the next list will do
    const auto now = GetTickCount64();
    for (auto& t : g_textures) {
        if (!due(t, now))
            continue;
        const int look = g_wanted[t.model];
        auto* from = upload_of(t.model, look);
        if (!from)
            continue; // step() makes it
        t.at->AddRef();
        if (t.at->Release() < 2)
            continue; // the game has let go of it
        bool mentioned = false;
        for (UINT32 i = 0; i < count; ++i)
            for (UINT32 j = 0; groups[i].Type == D3D12_BARRIER_TYPE_TEXTURE && j < groups[i].NumBarriers; ++j)
                mentioned |= groups[i].pTextureBarriers[j].pResource == t.at;
        if (mentioned)
            continue;
        const int slot = take_slot(t.at, t.kind, true, look);
        if (slot < 0)
            return;
        // Everything in it is replaced, so it does not matter what it was used for before.
        put(list, original, turn(t.at, D3D12_BARRIER_LAYOUT_UNDEFINED, D3D12_BARRIER_LAYOUT_COPY_DEST));
        const auto& shape = g_models[t.model].shape;
        const int skip = std::countr_zero(shape.side / static_cast<uint32_t>(t.side)); // levels the card does not have at the top
        for (UINT i = 0; i < t.count; ++i) {
            const auto& l = shape.level[i + skip];
            D3D12_TEXTURE_COPY_LOCATION to{}, src{};
            to.pResource = t.at;
            to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            to.SubresourceIndex = i;
            src.pResource = from;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = l.at;
            src.PlacedFootprint.Footprint = {format_of(t.kind), l.blocks * 4, l.blocks * 4, 1, l.pitch};
            list->CopyTextureRegion(&to, 0, 0, 0, &src, nullptr);
        }
        put(list, original, turn(t.at, D3D12_BARRIER_LAYOUT_COPY_DEST, D3D12_BARRIER_LAYOUT_COPY_SOURCE));
        const auto back = slot_place(slot, t.kind);
        D3D12_TEXTURE_COPY_LOCATION made{};
        made.pResource = t.at;
        made.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        made.SubresourceIndex = static_cast<UINT>(shape.print - skip);
        list->CopyTextureRegion(&back, 0, 0, 0, &made, nullptr);
        put(list, original, turn(t.at, D3D12_BARRIER_LAYOUT_COPY_SOURCE, t.layout));
        t.writing = true;
        ++t.tries;
        g_injected.fetch_add(1, std::memory_order_relaxed);
        return; // one per list is plenty
    }
    g_work.store(false, std::memory_order_relaxed); // until step() finds more
}

// ---- hooks ---------------------------------------------------------------------------

// Our own copies go through the same tables. They are not news.
thread_local bool g_inside = false;
struct Inside {
    bool before = std::exchange(g_inside, true);
    ~Inside() { g_inside = before; }
};

// The runtime can keep more than one method table for its lists: one per kind, one for closed
// lists, private copies. Each wrapped table has its own set of callbacks, so a call always
// goes on to the method that table had.
struct Table {
    std::atomic<void*> at{nullptr}, barrier{nullptr}, reset{nullptr}, region{nullptr}, whole{nullptr};
};
std::array<Table, kTables> g_table;
std::atomic<Execute> g_execute{nullptr};
std::mutex g_wrap_lock;

void** table_of(void* object) { return *static_cast<void***>(object); }

bool swap_slot(void** slot, void* mine)
{
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old))
        return false;
    InterlockedExchangePointer(slot, mine);
    DWORD ignore = 0;
    VirtualProtect(slot, sizeof(void*), old, &ignore);
    return true;
}

template <size_t I>
void STDMETHODCALLTYPE on_barrier(ID3D12GraphicsCommandList7* list, UINT32 count, const D3D12_BARRIER_GROUP* groups)
{
    const auto original = reinterpret_cast<Barrier>(g_table[I].barrier.load(std::memory_order_acquire));
    if (groups && !g_inside && g_on.load(std::memory_order_relaxed)) {
        const Inside mark;
        bool changes = false;
        for (UINT32 i = 0; i < count; ++i) {
            const auto& g = groups[i];
            if (g.Type != D3D12_BARRIER_TYPE_TEXTURE || !g.pTextureBarriers)
                continue;
            for (UINT32 j = 0; j < g.NumBarriers; ++j) {
                const auto& b = g.pTextureBarriers[j];
                if (!b.pResource || b.LayoutBefore == b.LayoutAfter)
                    continue;
                changes = true;
                if (b.LayoutBefore == D3D12_BARRIER_LAYOUT_COPY_DEST) {
                    g_leaving.fetch_add(1, std::memory_order_relaxed);
                    leaving(list, b, original, reinterpret_cast<Region>(g_table[I].region.load(std::memory_order_acquire)));
                }
                if (!maybe(b.pResource))
                    continue;
                std::lock_guard hold(g_lock);
                if (auto* t = find(b.pResource))
                    t->layout = b.LayoutAfter;
            }
        }
        if (changes && g_work.load(std::memory_order_acquire) && list->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT)
            write(list, count, groups, original);
    }
    original(list, count, groups);
}

template <size_t I>
void STDMETHODCALLTYPE on_region(List* list, const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y, UINT z, const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* box)
{
    const auto original = reinterpret_cast<Region>(g_table[I].region.load(std::memory_order_acquire));
    original(list, to, x, y, z, from, box);
    if (g_inside || !to || !from || to->Type != D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX || !to->pResource || !from->pResource || !g_on.load(std::memory_order_relaxed))
        return;
    g_copies.fetch_add(1, std::memory_order_relaxed);
    const Inside mark;
    const bool whole = !x && !y && !z && (!box || (!box->left && !box->top && !box->front));
    if (from->Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT) {
        const auto& f = from->PlacedFootprint.Footprint;
        const auto kind = kind_of(f.Format);
        if (kind == looks::kKinds)
            return;
        const UINT side = looks::print_blocks(kind) * 4;
        if (whole && f.Width == side && f.Height == side && (!box || (box->right >= side && box->bottom >= side)))
            copied(list, to->pResource, to->SubresourceIndex, *from, original);
        else if (maybe(to->pResource)) {
            std::lock_guard hold(g_lock);
            if (auto* t = find(to->pResource)) {
                t->touched = GetTickCount64();
                if (t->model >= 0)
                    t->look = -1, t->tries = 0;
            }
        }
    } else if (whole && !box)
        copied(list, to->pResource, to->SubresourceIndex, *from, original);
}

template <size_t I>
void STDMETHODCALLTYPE on_whole(List* list, ID3D12Resource* to, ID3D12Resource* from)
{
    reinterpret_cast<Whole>(g_table[I].whole.load(std::memory_order_acquire))(list, to, from);
    if (g_inside || !to || !from || !g_on.load(std::memory_order_relaxed))
        return;
    const Inside mark;
    const auto fit = fits(to->GetDesc());
    if (!fit)
        return;
    D3D12_TEXTURE_COPY_LOCATION l{};
    l.pResource = from;
    l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    l.SubresourceIndex = fit.print;
    copied(list, to, l.SubresourceIndex, l, reinterpret_cast<Region>(g_table[I].region.load(std::memory_order_acquire)));
}

template <size_t I>
HRESULT STDMETHODCALLTYPE on_reset(List* list, ID3D12CommandAllocator* allocator, ID3D12PipelineState* state);

struct Mine {
    void *barrier, *reset, *region, *whole;
};
template <size_t... I>
std::array<Mine, sizeof...(I)> callbacks(std::index_sequence<I...>)
{
    return {Mine{reinterpret_cast<void*>(&on_barrier<I>), reinterpret_cast<void*>(&on_reset<I>), reinterpret_cast<void*>(&on_region<I>), reinterpret_cast<void*>(&on_whole<I>)}...};
}
const auto kMine = callbacks(std::make_index_sequence<kTables>());

bool known(void** table)
{
    for (const auto& t : g_table)
        if (t.at.load(std::memory_order_acquire) == table)
            return true;
    return false;
}
void enter(void** table, size_t i)
{
    swap_slot(&table[kBarrierSlot], kMine[i].barrier);
    swap_slot(&table[kRegionSlot], kMine[i].region);
    swap_slot(&table[kResourceSlot], kMine[i].whole);
    swap_slot(&table[kResetSlot], kMine[i].reset);
}
// Publish what the table had before anyone can reach our callbacks.
bool wrap(void** table)
{
    std::lock_guard hold(g_wrap_lock);
    if (known(table))
        return true;
    size_t at = 0;
    while (at < kTables && g_table[at].at.load())
        ++at;
    if (at == kTables)
        return false;
    void *barrier = table[kBarrierSlot], *reset = table[kResetSlot], *region = table[kRegionSlot], *whole = table[kResourceSlot];
    // A copy of a table that is ours already: go on to the real methods, not to ourselves.
    for (size_t i = 0; i < kTables; ++i) {
        if (barrier == kMine[i].barrier) barrier = g_table[i].barrier.load();
        if (reset == kMine[i].reset) reset = g_table[i].reset.load();
        if (region == kMine[i].region) region = g_table[i].region.load();
        if (whole == kMine[i].whole) whole = g_table[i].whole.load();
    }
    if (!barrier || !reset || !region || !whole)
        return false;
    g_table[at].barrier.store(barrier, std::memory_order_release);
    g_table[at].reset.store(reset, std::memory_order_release);
    g_table[at].region.store(region, std::memory_order_release);
    g_table[at].whole.store(whole, std::memory_order_release);
    g_table[at].at.store(table, std::memory_order_release);
    enter(table, at);
    return true;
}
bool wrap_list(IUnknown* object)
{
    ComPtr<ID3D12GraphicsCommandList7> list;
    return object && SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&list))) && wrap(table_of(list.Get()));
}

// A list from a pool can be opened again on another table than the one it was closed on.
template <size_t I>
HRESULT STDMETHODCALLTYPE on_reset(List* list, ID3D12CommandAllocator* allocator, ID3D12PipelineState* state)
{
    void** before = table_of(list);
    const HRESULT hr = reinterpret_cast<Reset>(g_table[I].reset.load(std::memory_order_acquire))(list, allocator, state);
    if (FAILED(hr) || !g_on.load(std::memory_order_acquire))
        return hr;
    void** now = table_of(list);
    if (now == before || !now[kBarrierSlot])
        return hr;
    for (const auto& m : kMine)
        if (now[kBarrierSlot] == m.barrier)
            return hr;
    // Private tables come and go. One set of callbacks is enough for all of the same kind.
    for (size_t i = 0; i < kTables; ++i) {
        const auto& t = g_table[i];
        if (now[kBarrierSlot] == t.barrier.load(std::memory_order_acquire) && now[kResetSlot] == t.reset.load() && now[kRegionSlot] == t.region.load() && now[kResourceSlot] == t.whole.load()) {
            enter(now, i);
            return hr;
        }
    }
    wrap_list(list);
    return hr;
}

void STDMETHODCALLTYPE on_execute(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists)
{
    if (g_on.load(std::memory_order_relaxed))
        for (UINT i = 0; lists && i < count; ++i)
            if (lists[i] && !known(table_of(lists[i])))
                wrap_list(lists[i]);
    g_execute.load(std::memory_order_acquire)(queue, count, lists);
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
    const auto create = lib ? reinterpret_cast<CreateDevice>(reinterpret_cast<void*>(GetProcAddress(lib, "D3D12CreateDevice"))) : nullptr;
    if (!create) {
        why = "Direct3D 12 is not loaded";
        return false;
    }
    // The runtime hands out the one device it already made for this graphics card. The lists
    // and the queue below only serve to find the method tables.
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HRESULT hr = create(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    if (SUCCEEDED(hr))
        hr = device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
    int wrapped = 0;
    for (const auto type : {D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_LIST_TYPE_COMPUTE}) {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<List> list;
        if (SUCCEEDED(hr)) hr = device->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator));
        if (SUCCEEDED(hr)) hr = device->CreateCommandList(0, type, allocator.Get(), nullptr, IID_PPV_ARGS(&list));
        if (FAILED(hr))
            break;
        wrapped += wrap_list(list.Get());
        list->Close();
        wrap_list(list.Get());
    }
    if (FAILED(hr) || !wrapped) {
        char s[96];
        std::snprintf(s, sizeof s, "Direct3D 12 did not answer (0x%08lX, %d)", static_cast<unsigned long>(hr), wrapped);
        why = s;
        return false;
    }
    void** table = table_of(queue.Get());
    g_execute.store(reinterpret_cast<Execute>(table[kExecuteSlot]), std::memory_order_release);
    if (!swap_slot(&table[kExecuteSlot], reinterpret_cast<void*>(&on_execute))) {
        why = "the command queue table cannot be written";
        return false;
    }
    // Callbacks are in Direct3D's tables from here on: neither they nor the tables may go.
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&g_on), &self);
    (void)device.Detach();
    (void)queue.Detach();
    done = true;
    g_on.store(true, std::memory_order_release);
    return true;
}

void teach(std::vector<looks::Model> models)
{
    std::lock_guard hold(g_lock);
    if (!g_models.empty())
        return;
    g_wanted.assign(models.size(), -1);
    g_tally.assign(models.size(), {});
    for (const auto& m : models)
        if (g_most[m.shape.kind].load() < m.shape.side)
            g_most[m.shape.kind].store(m.shape.side);
    g_models = std::move(models);
}

void wear(int model, int look)
{
    std::lock_guard hold(g_lock);
    if (model < 0 || model >= static_cast<int>(g_models.size()) || look < -1 || look >= static_cast<int>(g_models[model].looks.size()) || g_wanted[model] == look)
        return;
    g_wanted[model] = look;
    for (auto& t : g_textures)
        t.tries = 0;
}

State state(int model)
{
    std::lock_guard hold(g_lock);
    State s;
    if (model < 0 || model >= static_cast<int>(g_models.size()))
        return s;
    for (const auto& t : g_textures)
        if (t.model == model) {
            ++s.textures;
            s.right += t.look >= 0 && t.look == g_wanted[model];
        }
    s.written = g_tally[model].written;
    s.failed = g_tally[model].failed;
    return s;
}

bool step()
{
    std::vector<ID3D12Resource*> gone; // released without the lock
    std::pair<int, int> make{-1, -1};
    ComPtr<ID3D12Device> device;
    bool busy = false;
    {
        std::lock_guard hold(g_lock);
        const auto now = GetTickCount64();
        for (size_t i = 0; i < kSlots; ++i) {
            auto& s = g_slots[i];
            if (!s.used)
                continue;
            busy = true;
            const auto* p = g_back_memory + i * looks::kPrintMost;
            auto* t = find(s.of);
            if (!t) {
                s.used = false;
                continue;
            }
            int model = -1, look = -1;
            for (size_t m = 0; m < g_models.size() && model < 0; ++m)
                for (size_t l = 0; l < g_models[m].looks.size() && g_models[m].shape.kind == t->kind && g_models[m].shape.side >= static_cast<uint32_t>(t->side); ++l)
                    if (!std::memcmp(p, g_models[m].looks[l].print.data(), looks::print_size(t->kind))) {
                        model = static_cast<int>(m);
                        look = static_cast<int>(l);
                        break;
                    }
            if (model < 0) {
                bool full = true;
                for (size_t row = 0; row < looks::print_blocks(t->kind) && full; ++row)
                    for (const size_t x : {size_t{0}, looks::kPrintPitch - 8})
                        full &= std::memcmp(p + row * looks::kPrintPitch + x, &kEmpty, 8) != 0;
                if (full && !s.full)
                    s.full = now;
                if (now - s.since < kPatience && !(s.full && now - s.full > kSettle))
                    continue;
            }
            s.used = false;
            if (s.proof) {
                t->writing = false;
                auto& n = g_tally[t->model < 0 ? 0 : t->model];
                if (look == s.look && model == t->model) {
                    ++n.written;
                    // Unless the game wrote again in the meantime.
                    if (t->touched < s.since)
                        t->look = look;
                } else
                    ++n.failed;
                continue;
            }
            --t->probes;
            if (model >= 0) {
                g_same.fetch_add(1, std::memory_order_relaxed);
                t->model = model;
                t->look = look;
            } else if (!t->probes)
                t->model = t->look = -1; // it holds something else now
        }
        bool work = false;
        for (size_t i = 0; i < g_textures.size();) {
            auto& t = g_textures[i];
            t.at->AddRef();
            const bool ours_only = t.at->Release() < 2;
            if (!t.writing && !t.probes && (t.model < 0 || ours_only)) {
                gone.push_back(t.at);
                t = g_textures.back();
                g_textures.pop_back();
                continue;
            }
            if (t.model >= 0 && g_wanted[t.model] >= 0 && t.look != g_wanted[t.model]) {
                busy = true;
                if (!upload_of(t.model, g_wanted[t.model]))
                    make = {t.model, g_wanted[t.model]};
                else
                    work |= due(t, now);
            }
            ++i;
        }
        if (!gone.empty())
            refilter();
        g_work.store(work, std::memory_order_release);
        device = g_device;
    }
    for (auto* r : gone)
        r->Release();
    if (make.first >= 0 && device) {
        // g_models does not change once it is there.
        Upload u{make.first, make.second, {}};
        uint8_t* memory = nullptr;
        if (buffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, g_models[u.model].shape.upload, u.buffer, &memory)) {
            const auto& shape = g_models[u.model].shape;
            for (int i = 0; i < shape.levels; ++i)
                shape.rows(g_models[u.model].looks[u.look].file.data(), i, memory + shape.level[i].at);
            u.buffer->Unmap(0, nullptr);
            std::lock_guard hold(g_lock);
            g_uploads.push_back(std::move(u));
        }
    }
    return busy;
}

void stop()
{
    g_work.store(false);
    g_on.store(false);
}

std::string seen()
{
    size_t tables = 0, textures = 0;
    for (const auto& t : g_table)
        tables += t.at.load() != nullptr;
    {
        std::lock_guard hold(g_lock);
        textures = g_textures.size();
    }
    const auto n = [](const std::atomic<uint64_t>& v) { return static_cast<unsigned long long>(v.load(std::memory_order_relaxed)); };
    char s[260];
    std::snprintf(s, sizeof s, "tables %zu, copies %llu, barriers after a copy %llu, fitting %llu, read back %llu, liveries among them %llu, written %llu, held %zu, no room %llu",
                  tables, n(g_copies), n(g_leaving), n(g_fits), n(g_probed), n(g_same), n(g_injected), textures, n(g_full));
    return s;
}

} // namespace card
