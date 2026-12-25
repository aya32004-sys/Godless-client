#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <thread>

#include "core.hpp"

namespace fs = std::filesystem;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WM_APP_POST = WM_APP + 1;   // lParam = std::string* (JSON for the page)

HWND g_wnd = nullptr;
ComPtr<ICoreWebView2Controller> g_ctl;
ComPtr<ICoreWebView2> g_web;
std::atomic<bool> g_busy{false};
std::thread g_worker;

// ---------- strings and files ----------
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
fs::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    HRESULT hr = SHGetKnownFolderPath(id, 0, nullptr, &p);
    fs::path out = SUCCEEDED(hr) ? fs::path(p) : fs::path();
    CoTaskMemFree(p);
    if (out.empty()) throw std::runtime_error("Cannot locate the AppData folder");
    return out;
}
std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read " + utf8(p.wstring()));
    return std::string(std::istreambuf_iterator<char>(f), {});
}
// Write to a temp file, then replace, so a crash never leaves half a file.
void writeFile(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    fs::path tmp = p;
    tmp += L".part";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), (std::streamsize)data.size());
        f.close();
        if (!f) throw std::runtime_error("Cannot write " + utf8(tmp.wstring()));
    }
    if (!MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING))
        throw std::runtime_error("Cannot replace " + utf8(p.wstring()) + " (in use?)");
}

// RCDATA resource compiled into the exe, "" if absent. 101 = UI page, 102 = mod jar.
std::string embedded(int id) {
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RCDATA */);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    if (!mem) return {};
    return std::string((const char*)LockResource(mem), SizeofResource(nullptr, res));
}

// ---------- network ----------
struct Handle {
    HINTERNET h;
    Handle(HINTERNET x) : h(x) { if (!h) throw std::runtime_error("Network error " + std::to_string(GetLastError())); }
    ~Handle() { WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};

// allow404: return "" instead of throwing when the resource does not exist.
std::string httpGet(const std::string& url, bool allow404 = false) {
    std::wstring w = wide(url);
    URL_COMPONENTS u{sizeof(u)};
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS)
        throw std::runtime_error("Bad URL: " + url);
    std::wstring host(u.lpszHostName, u.dwHostNameLength);
    std::wstring path(u.lpszUrlPath, u.dwUrlPathLength);
    path.append(u.lpszExtraInfo, u.dwExtraInfoLength);

    Handle session(WinHttpOpen(L"GodlessClient/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);
    Handle conn(WinHttpConnect(session, host.c_str(), u.nPort, 0));
    Handle req(WinHttpOpenRequest(conn, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!WinHttpSendRequest(req, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req, nullptr))
        throw std::runtime_error("Request failed (" + std::to_string(GetLastError()) + "): " + url);
    DWORD status = 0, len = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
    if (status == 404 && allow404) return {};
    if (status != 200) throw std::runtime_error("HTTP " + std::to_string(status) + ": " + url);

    std::string out;
    char buf[1 << 16];
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(req, buf, sizeof(buf), &got)) throw std::runtime_error("Download interrupted");
        if (!got) break;
        out.append(buf, got);
        if (out.size() > (64u << 20)) throw std::runtime_error("Download too large");
    }
    return out;
}

std::string sha512Hex(const std::string& data) {
    BYTE d[64];
    if (BCryptHash(BCRYPT_SHA512_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), d, sizeof(d)) < 0)
        throw std::runtime_error("SHA-512 failed");
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (BYTE b : d) { out += hex[b >> 4]; out += hex[b & 15]; }
    return out;
}

// ---------- page messaging ----------
// Safe from any thread.
void post(const js::Value& msg) {
    auto s = std::make_unique<std::string>(js::dump(msg));
    if (PostMessageW(g_wnd, WM_APP_POST, 0, (LPARAM)s.get())) s.release();
}
void status(const std::string& text, const char* state = "work") {
    js::Value m = js::Value::object();
    m["type"] = "status";
    m["state"] = state;
    m["text"] = text;
    post(m);
}

// ---------- install ----------
std::string nowIso() {
    SYSTEMTIME t;
    GetSystemTime(&t);
    char b[32];
    sprintf_s(b, "%04u-%02u-%02uT%02u:%02u:%02u.000Z", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return b;
}

const char* const kFabricMeta = "https://meta.fabricmc.net/v2";
const char* const kLegacyMeta = "https://meta.legacyfabric.net/v2";

fs::path godlessDir() { return knownFolder(FOLDERID_RoamingAppData) / L".godless"; }

// Legacy Fabric is optional: if its server is down, old versions install as vanilla,
// and install() refuses to do that silently (see legacyOk).
std::set<std::string> loadLegacy(bool& legacyOk) {
    try {
        auto set = core::gameSet(js::parse(httpGet(std::string(kLegacyMeta) + "/versions/game")));
        legacyOk = true;
        return set;
    } catch (const std::exception&) {
        legacyOk = false;
        return {};
    }
}

void sendCatalog() {
    js::Value m = js::Value::object();
    m["type"] = "catalog";
    js::Value arr = js::Value::array();
    for (auto& e : core::catalog()) {
        js::Value o = js::Value::object();
        o["slug"] = e.slug;
        o["name"] = e.name;
        o["group"] = e.group;
        o["info"] = e.info;
        js::Value on;
        on.type = js::Value::Bool;
        on.s = e.on ? "true" : "false";
        o["on"] = on;
        arr.a.push_back(o);
    }
    m["list"] = arr;
    try {
        const fs::path anim = godlessDir() / L"anim.txt";
        if (fs::exists(anim)) m["anim"] = readFile(anim) == "0" ? "0" : "1";
        const fs::path saved = godlessDir() / L"settings.txt";
        core::Request r;
        if (fs::exists(saved) && core::parseRequest(readFile(saved), r)) m["saved"] = core::formatRequest(r);
    } catch (const std::exception&) {}   // unreadable settings: keep defaults
    post(m);
}

void loadVersions() {
    sendCatalog();
    status("Loading versions");
    const auto releases = core::mojangReleases(
        js::parse(httpGet("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json")));
    const auto fabric = core::gameSet(js::parse(httpGet(std::string(kFabricMeta) + "/versions/game")));
    bool legacyOk = false;
    const auto legacy = loadLegacy(legacyOk);

    js::Value m = js::Value::object();
    m["type"] = "versions";
    js::Value arr = js::Value::array();
    for (auto& v : releases) {
        js::Value o = js::Value::object();
        o["id"] = v;
        const auto kind = core::chooseLoader(v, fabric, legacy);
        o["loader"] = kind == core::Loader::Fabric ? "Fabric" : kind == core::Loader::LegacyFabric ? "Legacy Fabric" : "Vanilla";
        arr.a.push_back(o);
    }
    m["list"] = arr;
    post(m);
    status(legacyOk ? "Ready" : "Ready (Legacy Fabric server unreachable)", "idle");
}

// Jar names this launcher put in the instance, one per line. User mods are never listed.
std::vector<std::string> readManifest(const fs::path& inst) {
    std::vector<std::string> out;
    for (auto name : {L"godless-mods.txt", L"godless-sodium.txt"}) {   // second = 0.1 layout
        if (!fs::exists(inst / name)) continue;
        const std::string text = readFile(inst / name);
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(at, end - at);
            if (core::safeJarName(line)) out.push_back(line);
            at = end + 1;
        }
    }
    return out;
}

void install(const core::Request& rq) {
    const std::string& game = rq.game;
    const fs::path mc = knownFolder(FOLDERID_RoamingAppData) / L".minecraft";
    const fs::path inst = godlessDir() / L"instances" / wide(game);

    std::vector<fs::path> profileFiles;
    for (auto name : {L"launcher_profiles.json", L"launcher_profiles_microsoft_store.json"})
        if (fs::exists(mc / name)) profileFiles.push_back(mc / name);
    if (profileFiles.empty())
        throw std::runtime_error("Open the official Minecraft Launcher once, close it, then retry");
    writeFile(godlessDir() / L"settings.txt", core::formatRequest(rq));

    status("Checking loader support");
    const auto fabric = core::gameSet(js::parse(httpGet(std::string(kFabricMeta) + "/versions/game")));
    bool legacyOk = true;
    std::set<std::string> legacy;
    if (!fabric.count(game)) legacy = loadLegacy(legacyOk);
    if (!legacyOk) throw std::runtime_error("Legacy Fabric server unreachable, try again later");
    const auto kind = core::chooseLoader(game, fabric, legacy);

    std::string versionId = game, note;
    std::string profile;                       // loader version json, empty for vanilla
    core::Resolved mods;
    std::vector<std::string> jars;

    if (kind == core::Loader::Vanilla) {
        note = " as vanilla (no Fabric for this version, so no mods)";
    } else {
        status("Finding loader");
        const std::string meta = std::string(kind == core::Loader::Fabric ? kFabricMeta : kLegacyMeta) +
                                 "/versions/loader/" + game;
        const std::string loader = core::pickLoader(js::parse(httpGet(meta)));
        if (loader.empty()) throw std::runtime_error("No loader build for " + game);
        profile = httpGet(meta + "/" + loader + "/profile/json");
        versionId = js::parse(profile).str("id");
        if (!core::safeName(versionId)) throw std::runtime_error("Unexpected loader profile");

        status("Resolving mods");
        core::Resolver resolver(kind == core::Loader::Fabric ? "fabric" : "legacy-fabric", game,
                                [](const std::string& url) { return httpGet(url, true); });
        // The Godless mod is compiled for 26.4.x only and is embedded by the build.
        const bool modGame = game == "26.4" || game.rfind("26.4.", 0) == 0;
        const std::string own = modGame && kind == core::Loader::Fabric ? embedded(102) : std::string();
        auto wanted = rq.mods;
        if (!own.empty()) wanted.insert(wanted.begin(), "fabric-api");
        mods = resolver.run(wanted);

        // Download and verify everything before touching the mods folder.
        for (size_t i = 0; i < mods.files.size(); ++i) {
            const auto& f = mods.files[i];
            status("Downloading " + std::to_string(i + 1) + "/" + std::to_string(mods.files.size()) + ": " + f.filename);
            jars.push_back(httpGet(f.url));
            if (sha512Hex(jars.back()) != f.sha512) throw std::runtime_error("Hash check failed: " + f.filename);
        }
        const bool noApi = std::find(mods.skipped.begin(), mods.skipped.end(), "fabric-api") != mods.skipped.end();
        if (!own.empty() && !noApi) {
            core::ModFile m;
            m.filename = "godless-client.jar";
            mods.files.push_back(m);
            jars.push_back(own);
            note = " with the Godless mod (Right Shift in game)";
        } else if (modGame) {
            note = own.empty() ? " (this build has no Godless mod in it)" : " (Godless mod left out: no Fabric API)";
        }
    }

    status("Writing files");
    if (!profile.empty()) writeFile(mc / L"versions" / wide(versionId) / wide(versionId + ".json"), profile);
    fs::create_directories(inst / L"mods");

    const auto old = readManifest(inst);
    std::set<std::string> keep;
    std::string manifest;
    for (auto& f : mods.files) { keep.insert(f.filename); manifest += f.filename + "\n"; }
    // Record old and new first, so an interrupted install is cleaned up next time.
    std::string both = manifest;
    for (auto& n : old) if (!keep.count(n)) both += n + "\n";
    writeFile(inst / L"godless-mods.txt", both);
    for (size_t i = 0; i < jars.size(); ++i) writeFile(inst / L"mods" / wide(mods.files[i].filename), jars[i]);
    for (auto& n : old)
        if (!keep.count(n)) fs::remove(inst / L"mods" / wide(n));
    writeFile(inst / L"godless-mods.txt", manifest);
    fs::remove(inst / L"godless-sodium.txt");

    status("Adding launcher profile");
    for (auto& file : profileFiles) {
        js::Value root = js::parse(readFile(file));
        fs::path backup = file;
        backup += L".godless.bak";
        fs::copy_file(file, backup, fs::copy_options::overwrite_existing);
        core::addProfile(root, game, versionId, utf8(inst.wstring()), nowIso(), rq.ramGb);
        writeFile(file, js::dump(root));
    }

    if (!mods.skipped.empty()) {
        note += ". No build for: ";
        for (size_t i = 0; i < mods.skipped.size(); ++i) note += (i ? ", " : "") + mods.skipped[i];
    }
    status("Installed " + game + note + ". Press PLAY.", "done");
}

template <class F> void runWorker(F job) {
    if (g_busy.exchange(true)) return;
    if (g_worker.joinable()) g_worker.join();
    g_worker = std::thread([job] {
        try { job(); }
        catch (const std::exception& e) { status(e.what(), "error"); }
        g_busy = false;
    });
}

// Opens the official launcher, which handles Microsoft sign-in and Java.
void play() {
    wchar_t pf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH)) {
        fs::path exe = fs::path(pf) / L"Minecraft Launcher" / L"MinecraftLauncher.exe";
        std::error_code ec;
        if (fs::exists(exe, ec) &&
            (INT_PTR)ShellExecuteW(g_wnd, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32) return;
    }
    const wchar_t* store = L"shell:AppsFolder\\Microsoft.4297127D64EC6_8wekyb3d8bbwe!Minecraft";
    if ((INT_PTR)ShellExecuteW(g_wnd, L"open", L"explorer.exe", store, nullptr, SW_SHOWNORMAL) <= 32)
        status("Could not open the Minecraft Launcher, start it yourself", "error");
}

void onMessage(const std::string& m) {
    if (m == "ready") runWorker(loadVersions);
    else if (m == "play") play();
    else if (m == "anim:0" || m == "anim:1") {
        try { writeFile(godlessDir() / L"anim.txt", m.substr(5)); }
        catch (const std::exception& e) { status(e.what(), "error"); }
    }
    else if (m.rfind("install:", 0) == 0) {
        core::Request rq;
        if (core::parseRequest(m.substr(8), rq)) runWorker([rq] { install(rq); });
    }
}

// ---------- window + WebView2 ----------
void resize() {
    if (!g_ctl) return;
    RECT r;
    GetClientRect(g_wnd, &r);
    g_ctl->put_Bounds(r);
}

void fatal(const wchar_t* what, HRESULT hr) {
    wchar_t b[256];
    swprintf_s(b, L"%s (0x%08lX)\n\nInstall the Microsoft Edge WebView2 Runtime and retry.", what, (unsigned long)hr);
    MessageBoxW(g_wnd, b, L"Godless Client", MB_ICONERROR);
    PostQuitMessage(1);
}

std::wstring loadPage() {
    const std::string page = embedded(101);
    return page.empty() ? L"<h1>UI resource missing</h1>" : wide(page);
}

HRESULT onController(HRESULT hr, ICoreWebView2Controller* ctl) {
    if (FAILED(hr) || !ctl) { fatal(L"WebView2 controller failed", hr); return S_OK; }
    g_ctl = ctl;
    g_ctl->get_CoreWebView2(&g_web);

    ComPtr<ICoreWebView2Settings> s;
    g_web->get_Settings(&s);
    s->put_AreDefaultContextMenusEnabled(FALSE);
    s->put_AreDevToolsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsZoomControlEnabled(FALSE);

    ComPtr<ICoreWebView2Controller2> c2;
    if (SUCCEEDED(g_ctl.As(&c2))) c2->put_DefaultBackgroundColor({255, 0, 0, 0});

    EventRegistrationToken tok{};
    g_web->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                LPWSTR raw = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw) {
                    onMessage(utf8(raw));
                    CoTaskMemFree(raw);
                }
                return S_OK;
            }).Get(), &tok);
    g_web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
                a->put_Handled(TRUE);
                return S_OK;
            }).Get(), &tok);

    resize();
    g_web->NavigateToString(loadPage().c_str());
    return S_OK;
}

void initWebView() {
    const std::wstring data = (knownFolder(FOLDERID_LocalAppData) / L"GodlessClient").wstring();
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT r, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(r) || !env) { fatal(L"WebView2 failed to start", r); return S_OK; }
                env->CreateCoreWebView2Controller(
                    g_wnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(onController).Get());
                return S_OK;
            }).Get());
    if (FAILED(hr)) fatal(L"WebView2 Runtime not found", hr);
}

LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_SIZE:
            if (g_ctl) g_ctl->put_IsVisible(w != SIZE_MINIMIZED);  // no rendering while minimized
            resize();
            return 0;
        case WM_APP_POST: {
            std::unique_ptr<std::string> s((std::string*)l);
            if (g_web) g_web->PostWebMessageAsJson(wide(*s).c_str());
            return 0;
        }
        case WM_GETMINMAXINFO:
            ((MINMAXINFO*)l)->ptMinTrackSize = {860, 560};
            return 0;
        case WM_DESTROY:
            if (g_ctl) g_ctl->Close();
            g_web.Reset();
            g_ctl.Reset();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

    WNDCLASSW wc{};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"GodlessClient";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"Godless Client", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700, nullptr, nullptr, inst, nullptr);
    if (!g_wnd) return 1;
    ShowWindow(g_wnd, show);

    int code = 1;
    try {
        initWebView();
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        code = (int)msg.wParam;
    } catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "Godless Client", MB_ICONERROR);
    }
    if (g_worker.joinable()) g_worker.join();   // finish file writes before exit
    CoUninitialize();
    return code;
}
