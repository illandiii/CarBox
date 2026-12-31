// Loads phone-canvas.asi the way VISE does, with a stand-in for VISE, and sends it pages.
// There is no phone in this process: a good page must end in "did not come by", a bad one
// in its reason, and after the last one the plugin must stop cleanly.
#include <vise.hpp>
#include <windows.h>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>
static std::mutex g_lock;
static std::map<std::string, std::pair<vise_event_fn, void*>> g_on;
static std::vector<std::pair<std::string, std::string>> g_out;
static std::vector<std::string> g_log;
static int bad = 0, all = 0;
static void check(bool ok, const char* what) { ++all; if (!ok) { ++bad; std::printf("FAIL %s\n", what); } }
static std::string text(vise_str_view_t s) { return {s.data, static_cast<size_t>(s.len)}; }
static void VISE_CALL on_log(void*, vise_log_level_t, vise_str_view_t m) { std::lock_guard h(g_lock); g_log.push_back(text(m)); }
static vise_status_t VISE_CALL on_query(void*, vise_str_view_t, int32_t* out) { *out = 1; return VISE_OK; }
static vise_status_t VISE_CALL on_subscribe(void*, vise_str_view_t n, vise_event_fn f, void* u, vise_handle_t* out)
{
    g_on[text(n)] = {f, u}; *out = {}; out->id = static_cast<decltype(out->id)>(g_on.size()); return VISE_OK;
}
static vise_status_t VISE_CALL on_unsubscribe(void*, vise_handle_t) { return VISE_OK; }
static vise_status_t VISE_CALL on_emit(void*, vise_str_view_t n, vise_str_view_t p, uint32_t flags)
{
    std::lock_guard h(g_lock); check(flags == VISE_EVENT_EMIT_DEFERRED, "answers are queued for the script thread"); g_out.push_back({text(n), text(p)}); return VISE_OK;
}
static void send(const char* n, const std::string& p)
{
    const auto& f = g_on.at(n); f.first(f.second, {n, std::strlen(n)}, {p.data(), p.size()});
}
static bool answer(const char* n, const char* part, int ms)
{
    for (int t = 0; t < ms; t += 10) {
        { std::lock_guard h(g_lock); for (const auto& [a, b] : g_out) if (a == n && b.find(part) != std::string::npos) return true; }
        Sleep(10);
    }
    return false;
}
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
    LoadLibraryW(L"d3d12.dll");
    const HMODULE m = LoadLibraryW(argv[1]);
    if (!m) { std::printf("cannot load, error %lu\n", GetLastError()); return 1; }
    const auto init = reinterpret_cast<vise_plugin_entry_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_init")));
    const auto stop = reinterpret_cast<void(VISE_CALL*)(const vise_host_api_v1*)>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_shutdown")));
    check(init && stop, "exports");
    vise_host_api_v1 host{}; host.size = sizeof host; host.abi_major = VISE_ABI_MAJOR; host.abi_minor = VISE_ABI_MINOR;
    host.log = on_log; host.query_capability = on_query; host.subscribe_event = on_subscribe; host.unsubscribe_event = on_unsubscribe; host.emit_event = on_emit;
    vise_plugin_info_v1 info{}; info.size = sizeof info;
    auto old = host; old.abi_major = VISE_ABI_MAJOR + 1;
    check(init(&old, &info) != VISE_OK && g_on.empty(), "another major version is refused");
    check(init(&host, &info) == VISE_OK && g_on.size() == 3, "starts");
    send("phone_canvas:show", "nonsense"); check(answer("phone_canvas:failed", "not JSON", 500), "nonsense");
    send("phone_canvas:show", R"({"app":"a","page":1,"parts":["boom\t1"]})"); check(answer("phone_canvas:failed", "unknown instruction", 500), "an unknown instruction");
    send("phone_canvas:show", R"({"app":"a","page":2,"parts":["image\t0\t0\t9\t9\t0\t../../secret.png"]})"); check(answer("phone_canvas:failed", "bad picture", 500), "a picture outside packages");
    send("phone_canvas:show", R"({"app":"a","page":7,"parts":["fill\tFF0000FF","text\t0\t0\t400\t60\t30\t700\tl\tFFFFFFFF\t1\tCiao"]})");
    for (int i = 0; i < 6; ++i) { Sleep(300); send("phone_canvas:hold", R"({"app":"a","page":7})"); }
    const bool went = answer("phone_canvas:failed", "\"page\":7", 3000);
    check(went, "a page without a phone is reported");
    { std::lock_guard h(g_lock); for (const auto& [a, b] : g_out) if (b.find("\"page\":7") != std::string::npos) std::printf("answer: %s %s\n", a.c_str(), b.c_str()); }
    send("phone_canvas:hide", R"({"app":"a"})");
    const auto t0 = GetTickCount64(); stop(&host);
    check(GetTickCount64() - t0 < 1000, "stops at once");
    std::printf("%d of %d passed\n", all - bad, all);
    return bad ? 1 : 0;
}
