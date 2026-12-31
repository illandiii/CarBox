// cadillac-engine.asi: the sound of the Cadillac's engine, and its catalogue item.
//
// Events from the car's script, always on the game's own script tick:
//   cadillac_engine:pop   { car = "32 hex digits" }   one backfire
//   cadillac_engine:loud  { car = "32 hex digits" }   3 dB louder and no turbo valve, sent on every frame
//   cadillac_engine:plain { car = "32 hex digits" }   back to the game's own volume
//   cadillac_engine:parts { car, name }   for tests: writes the car's sound parts to the log
//   cadillac_engine:item  { kit, from, to = "8 hex digits" each }   the item shops know it by
//   cadillac_engine:fees  { item, from, parts = "8 hex digits" each }   the item asks for the same fees as
//                         one other, and is bought with the same parts as another (without parts: as from)
// cadillac-engine.txt next to it lists the items of the cars. They are made before a save is read.
#include "voice.hpp"
#include "item.hpp"
#include "fees.hpp"
#include "unlock.hpp"
#include "bundle.hpp"
#include "saved.hpp"
#include <vise.hpp>
#include <psapi.h>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

namespace {

vise::Host g_host;
vise_handle_t g_pop{}, g_loud{}, g_plain{}, g_item{}, g_fees{}, g_parts{};
voice::Game g_game;
item::Shop g_shop;
std::atomic<int> g_known = 0; // the same for the car list of the shops
fees::Shop g_prices;
std::atomic<int> g_priced = 0; // and for its fees
std::atomic<int> g_parted = 0; // and for its parts
int g_items = 0, g_copies = 0;
std::atomic<int> g_ready = 0; // 1 found, -1 not in this game version
// Never destroyed: a game that closes without calling shutdown would end in an error here.
std::thread& g_search = *new std::thread;
unlock::Ours g_ours; // items that may be bought although the game's own list does not have them
void* g_ask = nullptr; // the game's own answer
std::atomic<int> g_asking = 0;  // 1 answered for our cars, -1 not possible
std::atomic<int> g_answers = 0;
int g_troubles = 0;
saved::Game g_saves;
std::vector<saved::Car> g_kept; // read once at the start, never changed after
void* g_restore = nullptr;      // the game's own way through the things of a save
std::atomic<int> g_early = 0;   // 1 in place, -1 not possible
bool g_told = false, g_odd = false, g_quiet = false, g_noisy = false;

void say(vise_log_level_t level, const std::string& text)
{
    g_host.log(level, "cadillac-engine: " + text);
}

bool answer(uint32_t item, uint8_t* kinds, void* reasons)
{
    if (g_ours.has(item)) {
        g_answers.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    const auto game = reinterpret_cast<unlock::Ask>(g_ask);
    return game && game(item, kinds, reasons);
}

// VISE puts a function of this plugin in place, and takes it out before the plugin is stopped.
vise_status_t put(const uint8_t* image, const uint8_t* where, void* mine, void** game, uint32_t start)
{
    vise_hook_desc_v1 d{};
    d.size = sizeof d;
    d.target_rva = static_cast<uint64_t>(where - image);
    d.detour = mine;
    d.original = game;
    d.expected = where;
    d.expected_len = start;
    vise_handle_t hook{};
    vise_status_t s = VISE_ERR_NOT_SUPPORTED;
    for (int i = 0; i < 40 && g_host.has_hooks(); ++i) {
        s = g_host.register_hook(&d, &hook);
        if (s != VISE_ERR_UNAVAILABLE)
            break;
        Sleep(50);
    }
    return s;
}

void listen(const uint8_t* image, const uint8_t* ask)
{
    const auto s = put(image, ask, reinterpret_cast<void*>(&answer), &g_ask, unlock::kStart);
    g_asking.store(s == VISE_OK ? 1 : -1, std::memory_order_release);
    say(s == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN,
        s == VISE_OK ? "shops may sell and register our cars" : "cars cannot be registered, VISE says " + std::to_string(s));
}

void before_restore(void* things);
void keep(const uint8_t* image, const saved::Game& game)
{
    g_saves = game;
    const auto s = put(image, game.restore, reinterpret_cast<void*>(&before_restore), &g_restore, saved::kStart);
    g_early.store(s == VISE_OK ? 1 : -1, std::memory_order_release);
    say(s == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN, s == VISE_OK ? "registered cars are kept in saves, " + std::to_string(g_kept.size()) + " listed"
                                                                  : "registered cars may be missing after a restart, VISE says " + std::to_string(s));
}

void search()
{
    std::vector<HMODULE> modules(1024);
    DWORD bytes = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules.data(), static_cast<DWORD>(modules.size() * sizeof(HMODULE)), &bytes))
        return;
    modules.resize(std::min(modules.size(), static_cast<size_t>(bytes / sizeof(HMODULE))));
    const char* missing = "game";
    for (const auto module : modules) {
        MODULEINFO info{};
        // The game is by far the largest program in here. Its name is the runner's choice.
        if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof info) || info.SizeOfImage < 100u << 20)
            continue;
        const auto* image = static_cast<const uint8_t*>(info.lpBaseOfDll);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
        const auto* section = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE) || section->Misc.VirtualSize < 1u << 20)
                continue;
            const voice::Bytes code{image + section->VirtualAddress, section->Misc.VirtualSize};
            if (const auto shop = g_known.load() ? std::nullopt : item::recognize(code)) {
                g_shop = *shop;
                g_known.store(1, std::memory_order_release);
            }
            if (const auto shop = g_priced.load() ? std::nullopt : fees::recognize(code)) {
                g_prices = *shop;
                g_priced.store(1, std::memory_order_release);
            }
            if (!g_parted.load() && bundle::recognize(code))
                g_parted.store(1, std::memory_order_release);
            if (const auto* ask = g_asking.load() ? nullptr : unlock::recognize(code))
                listen(image, ask);
            if (const auto saves = g_early.load() || g_kept.empty() ? std::nullopt : saved::recognize(code))
                keep(image, *saves);
            if (const auto found = voice::recognize(code, missing)) {
                g_game = *found;
                g_ready.store(1, std::memory_order_release);
                say(VISE_LOG_INFO, g_game.volume ? "engine voice and volume found" : "engine voice found, volume left to the game");
                return;
            }
        }
    }
    g_ready.store(-1, std::memory_order_release);
    say(VISE_LOG_WARN, std::string("off, this game version looks different: ") + missing);
}

void guarded_search() noexcept
{
    __try {
        search();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_ready.store(-1);
    }
}

// "name":"8 hex digits"
uint32_t number(std::string_view text, std::string_view name)
{
    const auto at = text.find(name);
    uint32_t v = 0;
    if (at == text.npos || at + name.size() + 9 > text.size())
        return 0;
    const char* p = text.data() + at + name.size();
    return std::from_chars(p, p + 8, v, 16).ptr == p + 8 && p[8] == '"' ? v : 0;
}

void VISE_CALL on_item(void*, vise_str_view_t, vise_str_view_t payload)
{
    if (g_known.load(std::memory_order_acquire) != 1)
        return;
    const auto text = vise::view(payload);
    const auto kit = number(text, "\"kit\":\""), from = number(text, "\"from\":\""), to = number(text, "\"to\":\"");
    if (!kit || !from || !to)
        return;
    const auto what = item::put(g_shop, kit, from, to);
    if (what == item::Result::fault)
        g_known = -1;
    if (what == item::Result::done || what == item::Result::same) {
        g_ours.add(to);
        if (g_early.load(std::memory_order_acquire) == 1)
            saved::belongs(g_saves, to, kit);
    }
    if (what != item::Result::same && g_items++ < 6) {
        constexpr const char* kSay[] = {"changed", "", "car not in the list", "not the expected one, left alone", "could not be read, off for this session"};
        char s[96];
        std::snprintf(s, sizeof s, "catalogue item %08X to %08X: %s", from, to, kSay[static_cast<int>(what)]);
        say(VISE_LOG_INFO, s);
    }
}

// Everything an item of ours needs besides its own entry.
void furnish(uint32_t to, uint32_t from, uint32_t parts)
{
    const auto tell = [&](const char* what, uint32_t of, fees::Result got) {
        if (got == fees::Result::same || g_copies++ >= 24)
            return;
        constexpr const char* kSay[] = {"copied", "", "not there", "not as expected, left alone", "could not be read, off for this session"};
        char s[96];
        std::snprintf(s, sizeof s, "%s of %08X for %08X: %s", what, of, to, kSay[static_cast<int>(got)]);
        say(VISE_LOG_INFO, s);
    };
    if (g_priced.load(std::memory_order_acquire) != 1)
        return;
    if (g_parted.load(std::memory_order_acquire) == 1) {
        const auto got = bundle::equip(g_prices, to, parts);
        if (got == fees::Result::fault)
            g_parted = -1;
        tell("parts", parts, got);
    }
    if (g_prices.resale) {
        const auto got = fees::copy(g_prices, to, from, &fees::Table::resale);
        if (got == fees::Result::fault)
            g_prices.resale = false;
        tell("resale", from, got);
    }
    const auto got = fees::copy(g_prices, to, from);
    if (got == fees::Result::fault)
        g_priced = -1;
    tell("fees", from, got);
}

void VISE_CALL on_fees(void*, vise_str_view_t, vise_str_view_t payload)
{
    const auto text = vise::view(payload);
    const auto to = number(text, "\"item\":\""), from = number(text, "\"from\":\""), parts = number(text, "\"parts\":\"");
    if (to && from)
        furnish(to, from, parts ? parts : from);
}

// The game is about to go through the things of a save.
void before_restore(void* things)
{
    int known = 0;
    for (const auto& car : g_kept) {
        if (saved::announce(g_saves.load, car.item) && saved::belongs(g_saves, car.item, car.kit))
            ++known;
        g_ours.add(car.item);
        furnish(car.item, car.from, car.parts);
    }
    static std::atomic<int> times = 0;
    if (!g_kept.empty() && times++ < 4)
        say(VISE_LOG_INFO, "a save is read, " + std::to_string(known) + " of " + std::to_string(g_kept.size()) + " cars announced first");
    if (const auto game = reinterpret_cast<saved::Restore>(g_restore))
        game(things);
}

// cadillac-engine.txt next to this plugin.
void read_kept()
{
    HMODULE self = nullptr;
    wchar_t path[MAX_PATH * 2]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&read_kept), &self))
        return;
    const auto length = GetModuleFileNameW(self, path, static_cast<DWORD>(std::size(path)));
    std::wstring file(path, length);
    const auto dot = file.find_last_of(L'.');
    if (!length || length >= std::size(path) || dot == file.npos)
        return;
    file.replace(dot, file.npos, L".txt");
    const HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return;
    char text[4096];
    DWORD got = 0;
    if (ReadFile(h, text, sizeof text, &got, nullptr))
        g_kept = saved::read({text, got});
    CloseHandle(h);
}

struct Order {
    alignas(16) unsigned char car[16]{};
};

// Only this mod's own script writes these, so one field is all there is to read.
bool read(std::string_view text, Order& out)
{
    const auto at = text.find("\"car\"");
    if (at == text.npos)
        return false;
    const auto open = text.find('"', text.find(':', at));
    if (open == text.npos || open + 33 >= text.size() || text[open + 33] != '"')
        return false;
    for (int i = 0; i < 16; ++i) {
        const char* p = text.data() + open + 1 + i * 2;
        if (std::from_chars(p, p + 2, out.car[i], 16).ptr != p + 2)
            return false;
    }
    return true;
}

void trouble(voice::Result r)
{
    if (r == voice::Result::fault) {
        g_ready = -1;
        say(VISE_LOG_WARN, "off for this session, the car's sound could not be read");
    } else if (g_troubles++ < 3) {
        say(VISE_LOG_INFO, r == voice::Result::gone ? "car not found" : "engine has no voice yet");
    }
}

void VISE_CALL on_pop(void*, vise_str_view_t, vise_str_view_t payload)
{
    Order o;
    if (g_ready.load(std::memory_order_acquire) != 1 || !read(vise::view(payload), o))
        return;
    if (const auto what = voice::Car::backfire(g_game, o.car); what != voice::Result::done)
        trouble(what);
}

void volume(vise_str_view_t payload, bool on)
{
    Order o;
    if (g_ready.load(std::memory_order_acquire) != 1 || !g_game.volume || !read(vise::view(payload), o))
        return;
    float found = 0;
    const auto what = voice::Car::louder(g_game, o.car, on, found);
    if (what == voice::Result::done && on && !g_told) {
        g_told = true;
        char s[96];
        std::snprintf(s, sizeof s, "volume from %.1f to %.1f dB", found, voice::kLouder);
        say(VISE_LOG_INFO, s);
    } else if (what == voice::Result::odd && !g_odd) {
        g_odd = true;
        char s[96];
        std::snprintf(s, sizeof s, "volume is %.1f dB, left alone", found);
        say(VISE_LOG_INFO, s);
    } else if (what == voice::Result::fault) {
        trouble(what);
    }
}

void quiet(vise_str_view_t payload)
{
    Order o;
    if (g_ready.load(std::memory_order_acquire) != 1 || !g_game.valve || !read(vise::view(payload), o))
        return;
    const auto what = voice::Car::quiet(g_game, o.car);
    if (what == voice::Result::done && !g_quiet) {
        g_quiet = true;
        say(VISE_LOG_INFO, "turbo valve silenced");
    } else if (what == voice::Result::odd && !g_noisy) {
        g_noisy = true;
        say(VISE_LOG_INFO, "turbo valve left alone, its time is not one");
    } else if (what == voice::Result::fault) {
        trouble(what);
    }
}

void VISE_CALL on_loud(void*, vise_str_view_t, vise_str_view_t payload)
{
    volume(payload, true);
    quiet(payload);
}
void VISE_CALL on_plain(void*, vise_str_view_t, vise_str_view_t payload) { volume(payload, false); }

// Written into the log a few hundred characters at a time.
void VISE_CALL on_parts(void*, vise_str_view_t, vise_str_view_t payload)
{
    Order o;
    const auto text = vise::view(payload);
    const char* who = text.find("\"thrax\"") != text.npos ? "thrax" : text.find("\"phoenix\"") != text.npos ? "phoenix" : "cadillac";
    if (g_ready.load(std::memory_order_acquire) != 1 || !read(text, o))
        return;
    const auto all = std::make_unique<voice::Parts>();
    const auto what = voice::Car::list(g_game, o.car, *all);
    char s[128];
    std::snprintf(s, sizeof s, "sounds of %s: result %d, %zu parts, %zu brought by fitted pieces", who, static_cast<int>(what), all->parts, all->sounds);
    say(VISE_LOG_INFO, s);
    std::string line;
    auto put = [&](const char* more, bool last) {
        line += more;
        if (!line.empty() && (last || line.size() > 600)) {
            say(VISE_LOG_INFO, std::string("sounds of ") + who + " " + line);
            line.clear();
        }
    };
    for (size_t i = 0; i < all->parts; ++i) {
        const auto& p = all->seen[i];
        std::snprintf(s, sizeof s, "part %08X", p.name);
        put(s, false);
        for (size_t k = 0; k < std::size(p.word); ++k) {
            if (!p.word[k])
                continue;
            std::snprintf(s, sizeof s, " +%zX=%llX", k * 8, static_cast<unsigned long long>(p.word[k]));
            line += s;
            if (p.points[k]) {
                std::snprintf(s, sizeof s, "(%X %X %X %X)", p.behind[k][0], p.behind[k][1], p.behind[k][2], p.behind[k][3]);
                line += s;
            }
            put("", false);
        }
        put("", true);
    }
    for (size_t i = 0; i < all->sounds; ++i) {
        const auto& b = all->brought[i];
        std::snprintf(s, sizeof s, "piece %08X: %X %X %X %X %X %X | ", b.piece, b.word[0], b.word[1], b.word[2], b.word[3], b.word[4], b.word[5]);
        put(s, i + 1 == all->sounds);
    }
}

// PROBE ONLY: shows and moves one joint of a car.
void VISE_CALL on_wing(void*, vise_str_view_t, vise_str_view_t payload)
{
    Order o;
    const auto text = vise::view(payload);
    if (g_ready.load(std::memory_order_acquire) != 1 || !read(text, o))
        return;
    auto num = [&](const char* key, float other) {
        const auto at = text.find(key);
        if (at == text.npos) return other;
        const auto from = text.find('"', text.find(':', at)) + 1;
        float v = other;
        std::from_chars(text.data() + from, text.data() + text.size(), v);
        return v;
    };
    const int joint = static_cast<int>(num("\"joint\"", 0));
    const float z = num("\"z\"", -99.f), half = num("\"half\"", 0);
    char s[600];
    __try {
        auto* v = g_game.vehicle(o.car);
        if (!v) return;
        auto* k = reinterpret_cast<uint8_t*(__fastcall*)(void*)>((*reinterpret_cast<void***>(v))[0xA8 / 8])(v);
        if (!k) return;
        const auto count = *reinterpret_cast<uint32_t*>(k + 0x1D4);
        const auto slots = *reinterpret_cast<int32_t*>(k + 0x1D8);
        auto* block = *reinterpret_cast<uint8_t**>(k);
        const auto slot = reinterpret_cast<int16_t*>(block + slots * 96 + 0x30)[joint];
        if (slot < 0) { std::snprintf(s, sizeof s, "WING joint %d of %u has no slot (%d slots)", joint, count, slots); g_host.log(VISE_LOG_INFO, s); return; }
        auto* a = reinterpret_cast<float*>(block + slot * 48);
        auto* b = reinterpret_cast<float*>(block + slots * 48 + 0x30 + slot * 48);
        if (z > -90.f) (half > 0 ? b : a)[6] = z;
        std::snprintf(s, sizeof s, "WING joint %d slot %d of %d/%u A %.3f %.3f %.3f %.3f | %.3f %.3f %.3f | %.2f %.2f %.2f B %.3f %.3f %.3f %.3f | %.3f %.3f %.3f | %.2f", joint, slot, slots, count,
            a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[8], a[9], a[10], b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[8]);
        g_host.log(VISE_LOG_INFO, s);
        auto* data = *reinterpret_cast<uint8_t**>(k + 0x18);
        auto* rest = *reinterpret_cast<uint8_t**>(data + 0x28);
        auto* local = *reinterpret_cast<uint8_t**>(data + 0x38);
        const auto* d = reinterpret_cast<float*>(rest + 80 * joint);
        const auto* l = reinterpret_cast<float*>(local + 64 * joint);
        std::snprintf(s, sizeof s, "WINGAT car %p skeleton %p block %p data %p rest %p local %p | rest q %.3f %.3f %.3f %.3f t %.3f %.3f %.3f local t %.3f %.3f %.3f", v, k, block, data, rest, local,
            d[0], d[1], d[2], d[3], d[4], d[5], d[6], l[12], l[13], l[14]);
        g_host.log(VISE_LOG_INFO, s);
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_host.log(VISE_LOG_WARN, "WING fault"); }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    const vise::Host api(host);
    if (const auto s = api.check(); s != VISE_OK)
        return s;
    if (!api.has_events())
        return VISE_ERR_NOT_SUPPORTED;
    if (const auto s = vise::fill_info(info, "cadillac-engine", "1.7.0", "Cadillac V-Series R"); s != VISE_OK)
        return s;
    g_host = api;
    auto s = api.subscribe_event("cadillac_engine:pop", &on_pop, nullptr, &g_pop);
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:loud", &on_loud, nullptr, &g_loud);
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:plain", &on_plain, nullptr, &g_plain);
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:item", &on_item, nullptr, &g_item);
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:fees", &on_fees, nullptr, &g_fees);
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:parts", &on_parts, nullptr, &g_parts);
    vise_handle_t wing{};
    if (s == VISE_OK)
        s = api.subscribe_event("cadillac_engine:wing", &on_wing, nullptr, &wing);
    if (s != VISE_OK)
        return s;
    read_kept();
    try {
        g_search = std::thread(guarded_search);
    } catch (...) {
        return VISE_ERR_NOT_SUPPORTED;
    }
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    const vise::Host api(host);
    for (const auto h : {g_pop, g_loud, g_plain, g_item, g_fees, g_parts})
        if (h.id)
            api.unsubscribe_event(h);
    if (g_search.joinable())
        g_search.join();
}
