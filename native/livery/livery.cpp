// livery-swap.asi: another livery on a modded car, while the game runs.
//
// Event from a script, repeated about once a second while such a car is near:
//   livery_swap:want  { model, look, folder }   folder: where the car's looks are, <look>.pack,
//                                               below the packages folder of VISE. Which other
//                                               parts a look may change is said in looks.hpp.
// Event to the scripts, whenever something changed:
//   livery_swap:state { model, look, textures, why }
//
// The liveries of all cars are read at the start, from packages/<mod>/assets/looks/<model>,
// because the game may load a car before any script asks. How the picture is changed is in
// card.hpp. Up to 0.1.0 this searched the memory of the game instead. There is nothing to find:
// the picture only passes through it on its way to the graphics card.
//
// The last livery of each car is kept in livery-swap.txt next to the packages folder, one
// line "model look". A car mod can read it before the game starts and put the right livery
// into its files, so that the car is never seen in the wrong one.
#include "card.hpp"
#include "../src/json.hpp"
#include <vise.hpp>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

vise::Host g_host;
std::filesystem::path g_packages;
vise_handle_t g_want{};

struct Order {
    std::string model, look, folder;
    bool operator==(const Order&) const = default;
};
struct Inbox {
    std::mutex lock;
    std::condition_variable bell;
    Order order;
    Clock::time_point heard{};
} g_in;
std::atomic<bool> g_stop = false;
// Never destroyed: a game that closes without calling shutdown would end in an error here.
std::thread& g_worker = *new std::thread;

void say(vise_log_level_t level, const std::string& text) { g_host.log(level, "livery-swap: " + text); }

bool word(std::string_view s, bool path = false)
{
    if (s.empty() || s.size() > 120 || s.front() == '/' || s.find("..") != s.npos)
        return false;
    return std::all_of(s.begin(), s.end(), [&](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (path && (c == '/' || c == '.')); });
}

// One line per car. Written to a second file first, so there is always a whole one.
void remember(const Order& o)
{
    const auto file = g_packages.parent_path() / L"livery-swap.txt";
    std::map<std::string, std::string> all;
    {
        std::ifstream in(file);
        for (std::string m, l; in >> m >> l && all.size() < 200;)
            if (word(m) && word(l))
                all[m] = l;
    }
    if (const auto at = all.find(o.model); at != all.end() && at->second == o.look)
        return;
    all[o.model] = o.look;
    auto fresh = file;
    fresh += L".new";
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        for (const auto& [m, l] : all)
            out << m << ' ' << l << '\n';
        if (!out.flush())
            return;
    }
    MoveFileExW(fresh.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
}

void tell(const Order& o, int textures, const std::string& why)
{
    std::string clean;
    for (const char c : why)
        clean += c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    g_host.emit_event("livery_swap:state", "{\"model\":\"" + o.model + "\",\"look\":\"" + o.look + "\",\"textures\":" + std::to_string(textures) + ",\"why\":\"" + clean + "\"}");
}

// A car has its paint first and then whatever else a livery changes, such as the glass. For
// card.hpp each of these is a model of its own.
struct Part {
    std::string name;
    int model = -1;
    std::vector<std::string> looks;
    int find(std::string_view look) const
    {
        const auto at = std::find(looks.begin(), looks.end(), look);
        return at == looks.end() ? -1 : static_cast<int>(at - looks.begin());
    }
};
struct Car {
    std::string folder; // "<mod>/assets/looks/<model>"
    std::vector<Part> parts;
};
std::vector<Car> g_cars;

void learn()
{
    namespace fs = std::filesystem;
    std::vector<looks::Model> models;
    const auto add = [&](Car& car, const std::string& name, looks::Model&& m) {
        auto& p = car.parts.emplace_back(Part{name, static_cast<int>(models.size()), {}});
        for (const auto& l : m.looks)
            p.looks.push_back(l.name);
        models.push_back(std::move(m));
    };
    std::error_code ec;
    for (const auto& mod : fs::directory_iterator(g_packages, ec)) {
        const auto all = mod.path() / "assets" / "looks";
        for (const auto& at : fs::directory_iterator(all, ec)) {
            if (!at.is_directory(ec))
                continue;
            looks::Model m;
            std::string why, name, list;
            Car car{mod.path().filename().string() + "/assets/looks/" + at.path().filename().string(), {}};
            if (!looks::load(at.path(), looks::kBC1, m, why)) {
                say(VISE_LOG_WARN, car.folder + ": " + why);
                continue;
            }
            add(car, "paint", std::move(m));
            std::error_code ignore;
            for (const auto& e : fs::directory_iterator(at.path(), ignore)) {
                looks::Kind kind{};
                if (!e.is_directory(ignore) || !looks::part(e.path(), name, kind))
                    continue;
                looks::Model more;
                if (looks::load(e.path(), kind, more, why)) {
                    list += ", " + std::to_string(more.looks.size()) + " for the " + name;
                    add(car, name, std::move(more));
                } else
                    say(VISE_LOG_WARN, car.folder + "/" + e.path().filename().string() + ": " + why);
            }
            say(VISE_LOG_INFO, at.path().filename().string() + ": " + std::to_string(car.parts[0].looks.size()) + " liveries" + list);
            g_cars.push_back(std::move(car));
        }
        ec.clear();
    }
    card::teach(std::move(models));
}

// Every part of the car. A part without a picture for this look keeps what it has.
void wear(const Car& car, const std::string& look)
{
    for (const auto& p : car.parts) {
        const int own = p.find(look);
        card::wear(p.model, own >= 0 ? own : p.find("other"));
    }
}
card::State state(const Car& car, std::string* list = nullptr)
{
    card::State all;
    for (const auto& p : car.parts) {
        const auto s = card::state(p.model);
        all.textures += s.textures;
        all.right += s.right;
        all.written += s.written;
        all.failed += s.failed;
        if (list)
            *list += (list->empty() ? "" : ", ") + p.name + " " + std::to_string(s.right) + "/" + std::to_string(s.textures);
    }
    return all;
}

// The hooks need the graphics device of the game. Asked for too early, we would be the ones
// who make it. A window that has been there for a while means the game has made its own.
bool window_there()
{
    struct Seen {
        DWORD process;
        bool yes;
    } seen{GetCurrentProcessId(), false};
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        auto& s = *reinterpret_cast<Seen*>(p);
        DWORD process = 0;
        GetWindowThreadProcessId(w, &process);
        RECT r{};
        if (process == s.process && IsWindowVisible(w) && GetClientRect(w, &r) && r.right >= 320 && r.bottom >= 200)
            s.yes = true;
        return !s.yes;
    }, reinterpret_cast<LPARAM>(&seen));
    return seen.yes;
}

void work()
{
    learn();
    if (g_cars.empty())
        return;
    Order now;
    const Car* car = nullptr;
    int notes = 0, tries = 0;
    card::State before;
    Clock::time_point since{}, window{}, asked{}, reported = Clock::now();
    bool kept = true, on = false, missing = false;
    while (!g_stop) {
        const bool busy = card::step();
        Order next;
        bool heard = false;
        {
            std::unique_lock hold(g_in.lock);
            g_in.bell.wait_for(hold, busy ? 15ms : 100ms, [&] { return g_stop || (g_in.order != now && !g_in.order.model.empty()); });
            if (g_stop)
                break;
            if (!g_in.order.model.empty() && Clock::now() - g_in.heard > 6s)
                g_in.order = {};
            next = g_in.order;
            heard = !next.model.empty();
        }
        const auto t = Clock::now();
        if (!on && tries < 4 && t - asked > 3s) {
            const bool there = GetModuleHandleW(L"d3d12.dll") && window_there();
            if (!there)
                window = {};
            else if (window == Clock::time_point{})
                window = t;
            if (heard || (there && t - window > 4s)) {
                std::string why;
                asked = t;
                ++tries;
                on = card::install(why);
                say(on ? VISE_LOG_INFO : VISE_LOG_WARN, on ? std::string("watching the graphics card") + (heard ? ", late" : "") : why);
                if (!on && tries == 4)
                    tell(next, 0, "the graphics card cannot be watched");
            }
        }
        if (next != now) {
            if (!heard && !kept)
                remember(now); // the car went away before two seconds were over
            now = next;
            since = t;
            kept = !heard;
            missing = false;
            car = nullptr;
            if (!heard)
                continue; // nobody asks any more. What the car wears it keeps.
            for (const auto& c : g_cars)
                if (c.folder == now.folder && now.folder.ends_with("/" + now.model))
                    car = &c;
            if (!car || car->parts[0].find(now.look) < 0) {
                tell(now, 0, car ? "no such livery" : "no liveries for this car");
                kept = true;
                car = nullptr;
                continue;
            }
            wear(*car, now.look);
            before = state(*car);
        }
        if (!car)
            continue;
        if (!kept && t - since > 2s) {
            remember(now); // not every colour somebody only looks at
            kept = true;
        }
        std::string list;
        const auto s = state(*car, &list);
        if (s.written != before.written || s.failed != before.failed || s.textures != before.textures) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t - since).count();
            if (notes++ < 80)
                say(VISE_LOG_INFO, now.model + " in " + now.look + ": " + std::to_string(s.right) + " of " + std::to_string(s.textures) + " textures (" + list + "), " + std::to_string(s.written) + " written, " + std::to_string(s.failed) + " failed, " + std::to_string(ms) + " ms");
            if (s.written != before.written)
                tell(now, s.right, "");
            before = s;
        }
        // It should have worked by now. Say once how far it got.
        if (!missing && t - since > 4s && (!s.textures || s.right < s.textures)) {
            missing = true;
            say(VISE_LOG_WARN, now.model + " in " + now.look + ": " + std::to_string(s.right) + " of " + std::to_string(s.textures) + " textures (" + list + ") after 4 s; " + card::seen());
        }
        if (t - reported > 120s) {
            reported = t;
            if (notes++ < 80)
                say(VISE_LOG_INFO, card::seen());
        }
    }
    card::stop();
}

// Nothing in here may take the game down.
void guarded() noexcept
{
    try {
        work();
    } catch (...) {
        card::stop();
        say(VISE_LOG_WARN, "off for this session");
    }
}

void VISE_CALL on_want(void*, vise_str_view_t, vise_str_view_t payload)
{
    try {
        const auto m = json::parse(vise::view(payload));
        if (!m)
            return;
        Order o{std::string(m->str("model")), std::string(m->str("look")), std::string(m->str("folder"))};
        if (!word(o.model) || !word(o.look) || !word(o.folder, true))
            return;
        std::lock_guard hold(g_in.lock);
        g_in.heard = Clock::now();
        if (g_in.order != o) {
            g_in.order = std::move(o);
            g_in.bell.notify_one();
        }
    } catch (...) {
    }
}

// <vise>/packages/<mod>/plugins/livery-swap.asi -> <vise>/packages
std::filesystem::path packages()
{
    HMODULE self = nullptr;
    wchar_t s[2048]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&g_in), &self))
        return {};
    const DWORD n = GetModuleFileNameW(self, s, static_cast<DWORD>(std::size(s)));
    if (!n || n >= std::size(s))
        return {};
    return std::filesystem::path(s).parent_path().parent_path().parent_path();
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    const vise::Host api(host);
    if (const auto s = api.check(); s != VISE_OK)
        return s;
    if (!api.has_events())
        return VISE_ERR_NOT_SUPPORTED;
    if (const auto s = vise::fill_info(info, "livery-swap", "0.3.0", "CarBox"); s != VISE_OK)
        return s;
    try {
        g_host = api;
        g_packages = packages();
        if (g_packages.empty())
            return VISE_ERR_NOT_SUPPORTED;
        if (const auto s = api.subscribe_event("livery_swap:want", &on_want, nullptr, &g_want); s != VISE_OK)
            return s;
        g_worker = std::thread(guarded);
    } catch (...) {
        return VISE_ERR_NOT_SUPPORTED;
    }
    api.log(VISE_LOG_INFO, "livery-swap 0.3.0 ready");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    const vise::Host api(host);
    if (g_want.id)
        api.unsubscribe_event(g_want);
    {
        std::lock_guard hold(g_in.lock);
        g_stop = true;
        g_in.bell.notify_one();
    }
    if (g_worker.joinable())
        g_worker.join();
}
