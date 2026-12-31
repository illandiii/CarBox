// Loads cadillac-engine.asi the way VISE does. No game is in this process, so the plugin
// has to say that it stays off, ignore every order and stop cleanly.
#include <vise.hpp>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
static std::mutex g_lock;
static std::map<std::string, std::pair<vise_event_fn, void*>> g_on;
static std::string g_log;
static int bad = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }
static std::string text(vise_str_view_t s) { return {s.data, static_cast<size_t>(s.len)}; }
static void VISE_CALL on_log(void*, vise_log_level_t, vise_str_view_t m) { std::lock_guard h(g_lock); g_log += text(m) + "\n"; }
static vise_status_t VISE_CALL on_query(void*, vise_str_view_t, int32_t* out) { *out = 1; return VISE_OK; }
static vise_status_t VISE_CALL on_subscribe(void*, vise_str_view_t n, vise_event_fn f, void* u, vise_handle_t* out)
{
    g_on[text(n)] = {f, u}; *out = {}; out->id = static_cast<decltype(out->id)>(g_on.size()); return VISE_OK;
}
static vise_status_t VISE_CALL on_unsubscribe(void*, vise_handle_t h) { check(h.id >= 1 && h.id <= 8, "gives the event back"); return VISE_OK; }
static std::string g_said;
static vise_status_t VISE_CALL on_emit(void*, vise_str_view_t n, vise_str_view_t p, uint32_t) { g_said = text(n) + text(p); return VISE_OK; }
static void send(const char* n, const char* p) { const auto& f = g_on.at(n); f.first(f.second, {n, std::strlen(n)}, {p, std::strlen(p)}); }
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
    const HMODULE m = LoadLibraryW(argv[1]);
    if (!m) { std::printf("cannot load, error %lu\n", GetLastError()); return 1; }
    const auto init = reinterpret_cast<vise_plugin_entry_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_init")));
    const auto stop = reinterpret_cast<vise_plugin_shutdown_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_shutdown")));
    check(init && stop, "exports");
    vise_host_api_v1 host{}; host.size = sizeof host; host.abi_major = VISE_ABI_MAJOR; host.abi_minor = VISE_ABI_MINOR;
    host.log = on_log; host.query_capability = on_query; host.subscribe_event = on_subscribe; host.unsubscribe_event = on_unsubscribe; host.emit_event = on_emit;
    vise_plugin_info_v1 info{}; info.size = sizeof info;
    auto other = host; other.abi_major = VISE_ABI_MAJOR + 1;
    check(init(&other, &info) != VISE_OK && g_on.empty(), "another major version is refused");
    check(init(&host, &info) == VISE_OK && g_on.size() == 8 && g_on.count("cadillac_engine:shelf") && g_on.count("cadillac_engine:wing") && g_on.count("cadillac_engine:fees") && g_on.count("cadillac_engine:parts") && g_on.count("cadillac_engine:pop") && g_on.count("cadillac_engine:loud") && g_on.count("cadillac_engine:plain"), "starts with its three orders");
    for (const char* p : {"", "nonsense", R"({"car":"12"})", R"({"car":"000102030405060708090a0b0c0d0e0f","gain":9})", R"({"gain":9,"car":"zz0102030405060708090a0b0c0d0e0f"})"}) {
        for (const char* n : {"cadillac_engine:pop", "cadillac_engine:loud", "cadillac_engine:plain", "cadillac_engine:parts"})
            send(n, p);
    }
    for (int t = 0; t < 200; ++t) { { std::lock_guard h(g_lock); if (!g_log.empty()) break; } Sleep(10); }
    { std::lock_guard h(g_lock); std::printf("%s", g_log.c_str()); check(g_log.find("off, this game version looks different") != std::string::npos, "says that it is off"); }
    for (const char* n : {"cadillac_engine:pop", "cadillac_engine:loud", "cadillac_engine:plain", "cadillac_engine:parts"})
        send(n, R"({"car":"000102030405060708090a0b0c0d0e0f"})");
    for (const char* t : {"", "{}", R"({"kit":"21832FA0"})", R"({"kit":"21832FA0","from":"6F433A91","to":"12345678"})", R"({"kit":"zz832FA0","from":"6F433A91","to":"1234567"})"})
        send("cadillac_engine:item", t);
    for (const char* t : {"", "{}", R"({"item":"4BBA611F"})", R"({"item":"4BBA611F","from":"6F433A91"})", R"({"item":"4BBA611F","from":"6F433A9"})"})
        send("cadillac_engine:fees", t);
    for (const char* t : {"", "{}", R"({"car":"000102030405060708090a0b0c0d0e0f"})", R"({"car":"000102030405060708090a0b0c0d0e0f","turns":"00000001","carries":"00000008","stays":"0000011A","rest":"00078F8C","up":"000249F0"})"})
        send("cadillac_engine:wing", t);
    send("cadillac_engine:shelf", "");
    check(g_said == R"(cadillac_engine:shelved{"items":""})", "answers that no car is on the shelf");
    const auto t0 = GetTickCount64(); stop(&host);
    check(GetTickCount64() - t0 < 1000, "stops at once");
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
