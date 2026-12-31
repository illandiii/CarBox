// phone-canvas.asi: lets a VISE script draw a page on the phone's own screen.
//
// Events from a script:
//   phone_canvas:show { app, page, parts = { "text", ... } }   draw and show a page
//   phone_canvas:hold { app, page }                            still wanted (at least every 2 s)
//   phone_canvas:hide { app }                                  give the screen back
// Events to the scripts:
//   phone_canvas:shown  { app, page }        the page is on the glass
//   phone_canvas:failed { app, page, why }   it is not, and why
//
// Drawing happens on a thread of its own. The game's threads only ever copy a finished picture.
#include "paint.hpp"
#include "screen.hpp"
#include <vise.hpp>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto kForget = 2500ms; // a script that stopped talking loses the screen
constexpr auto kPatience = 2s;   // how long a page may take to reach the glass

vise::Host g_host;
std::filesystem::path g_packages;
vise_handle_t g_show{}, g_hold{}, g_hide{};

struct Inbox {
    std::mutex lock;
    std::condition_variable bell;
    std::optional<page::Page> next;
    std::string app;     // who has the screen
    uint64_t number = 0; // and which page it asked for last
    Clock::time_point heard{};
    bool stop = false;
} g_in;
// Never destroyed: a game that closes without calling shutdown would end in an error here.
std::thread& g_worker = *new std::thread;

std::string as_json(std::string_view s)
{
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\')
            out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + '"';
}

void tell(const char* event, const std::string& app, uint64_t number, const std::string& why = {})
{
    std::string s = "{\"app\":" + as_json(app) + ",\"page\":" + std::to_string(number);
    if (!why.empty())
        s += ",\"why\":" + as_json(why);
    g_host.emit_event(event, s + "}", VISE_EVENT_EMIT_DEFERRED);
}

void fail(const std::string& app, uint64_t number, const std::string& why)
{
    g_host.log(VISE_LOG_WARN, "phone-canvas: " + app + " page " + std::to_string(number) + ": " + why);
    tell("phone_canvas:failed", app, number, why);
}

void work()
{
    paint::Painter painter;
    uint64_t serial = 0, waiting = 0, number = 0;
    std::string app;
    Clock::time_point since{};
    while (true) {
        std::optional<page::Page> page;
        bool gone = false;
        {
            std::unique_lock hold(g_in.lock);
            g_in.bell.wait_for(hold, waiting ? 8ms : 100ms, [] { return g_in.stop || g_in.next; });
            if (g_in.stop)
                break;
            page = std::exchange(g_in.next, std::nullopt);
            if (!g_in.app.empty() && Clock::now() - g_in.heard > kForget)
                g_in.app.clear();
            gone = g_in.app.empty();
        }
        if (gone) {
            if (!app.empty())
                screen::show(nullptr);
            app.clear();
            waiting = 0;
            continue;
        }
        if (page) {
            std::string why;
            auto frame = std::make_shared<screen::Frame>();
            if (!painter.draw(*page, frame->rgba, why) || !screen::install(why)) {
                fail(page->app, page->number, why);
                continue;
            }
            app = page->app;
            number = page->number;
            frame->serial = waiting = ++serial;
            since = Clock::now();
            screen::show(std::move(frame));
        }
        if (waiting && screen::copied() == waiting) {
            waiting = 0;
            tell("phone_canvas:shown", app, number);
        } else if (waiting && Clock::now() - since > kPatience) {
            waiting = 0;
            fail(app, number, "the phone's screen did not come by; " + screen::seen());
        }
    }
    screen::show(nullptr);
}

void VISE_CALL on_show(void*, vise_str_view_t, vise_str_view_t payload)
{
    try {
        std::string why = "not JSON";
        const auto message = json::parse(vise::view(payload));
        auto page = message ? page::parse(*message, g_packages, why) : std::nullopt;
        if (!page) {
            fail(message ? std::string(message->str("app")) : "?", 0, why);
            return;
        }
        std::lock_guard hold(g_in.lock);
        g_in.app = page->app;
        g_in.number = page->number;
        g_in.heard = Clock::now();
        g_in.next = std::move(page);
        g_in.bell.notify_one();
    } catch (...) {
    }
}

void VISE_CALL on_hold(void*, vise_str_view_t, vise_str_view_t payload)
{
    try {
        const auto m = json::parse(vise::view(payload));
        std::lock_guard hold(g_in.lock);
        if (m && !g_in.app.empty() && m->str("app") == g_in.app)
            g_in.heard = Clock::now();
    } catch (...) {
    }
}

void VISE_CALL on_hide(void*, vise_str_view_t, vise_str_view_t payload)
{
    try {
        const auto m = json::parse(vise::view(payload));
        std::lock_guard hold(g_in.lock);
        if (m && m->str("app") == g_in.app) {
            g_in.app.clear();
            g_in.next.reset();
            g_in.bell.notify_one();
        }
    } catch (...) {
    }
}

// <vise>/packages/<mod>/plugins/phone-canvas.asi -> <vise>/packages
std::filesystem::path packages()
{
    HMODULE self = nullptr;
    wchar_t s[2048]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&g_in), &self))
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
    if (const auto s = vise::fill_info(info, "phone-canvas", "0.1.0", "CarBox"); s != VISE_OK)
        return s;
    try {
        g_host = api;
        g_packages = packages();
        if (g_packages.empty())
            return VISE_ERR_NOT_SUPPORTED;
        auto s = api.subscribe_event("phone_canvas:show", &on_show, nullptr, &g_show);
        if (s == VISE_OK)
            s = api.subscribe_event("phone_canvas:hold", &on_hold, nullptr, &g_hold);
        if (s == VISE_OK)
            s = api.subscribe_event("phone_canvas:hide", &on_hide, nullptr, &g_hide);
        if (s != VISE_OK)
            return s;
        g_worker = std::thread(work);
    } catch (...) {
        return VISE_ERR_NOT_SUPPORTED;
    }
    api.log(VISE_LOG_INFO, "phone-canvas 0.1.0 ready");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    const vise::Host api(host);
    for (const auto h : {g_show, g_hold, g_hide})
        if (h.id)
            api.unsubscribe_event(h);
    {
        std::lock_guard hold(g_in.lock);
        g_in.stop = true;
        g_in.bell.notify_one();
    }
    if (g_worker.joinable())
        g_worker.join();
}
