#pragma once
// Platform-independent install logic (unit tested in tests/test_core.cpp).
#include "json.hpp"

#include <algorithm>
#include <functional>
#include <set>

namespace core {

// Guards every string that ends up in a path or URL.
inline bool safeName(const std::string& s) {
    if (s.empty() || s.size() > 128 || s.front() == '.' || s.back() == '.' || s.find("..") != std::string::npos) return false;
    for (unsigned char c : s)
        if (!std::isalnum(c) && c != '.' && c != '-' && c != '_' && c != '+') return false;
    return true;
}

// Mod jar names may hold spaces and brackets, never path characters. ASCII only.
inline bool safeJarName(const std::string& s) {
    if (s.size() < 5 || s.size() > 180 || s.compare(s.size() - 4, 4, ".jar") != 0) return false;
    if (s.front() == '.' || s.front() == ' ' || s.find("..") != std::string::npos) return false;
    for (unsigned char c : s)
        if (c < 0x20 || c > 0x7E || std::string("<>:\"/\\|?*").find(static_cast<char>(c)) != std::string::npos) return false;
    return true;
}

// ---------- versions ----------
// Release ids only ("1.8", "1.21.11", "26.4.1"), 1.8 and newer.
inline bool supportedRelease(const std::string& id) {
    int part[2] = {0, 0};
    int n = 0;
    bool digit = false;
    for (char c : id) {
        if (c >= '0' && c <= '9') {
            if (n < 2) part[n] = std::min(part[n] * 10 + (c - '0'), 100000);
            digit = true;
        } else if (c == '.' && digit) { ++n; digit = false; }
        else return false;
    }
    if (!digit || n < 1) return false;
    return part[0] > 1 || (part[0] == 1 && part[1] >= 8);
}

// Mojang version_manifest_v2.json -> releases, newest first. New releases appear by themselves.
inline std::vector<std::string> mojangReleases(const js::Value& manifest) {
    std::vector<std::string> out;
    if (const js::Value* list = manifest.find("versions"))
        for (auto& e : list->a) {
            const std::string id = e.str("id");
            if (e.str("type") == "release" && safeName(id) && supportedRelease(id)) out.push_back(id);
        }
    return out;
}

// Fabric / Legacy Fabric meta /v2/versions/game -> set of supported versions.
inline std::set<std::string> gameSet(const js::Value& list) {
    std::set<std::string> out;
    for (auto& e : list.a) {
        const std::string v = e.str("version");
        if (safeName(v)) out.insert(v);
    }
    return out;
}

enum class Loader { Fabric, LegacyFabric, Vanilla };

inline Loader chooseLoader(const std::string& game, const std::set<std::string>& fabric,
                           const std::set<std::string>& legacy) {
    if (fabric.count(game)) return Loader::Fabric;
    if (legacy.count(game)) return Loader::LegacyFabric;
    return Loader::Vanilla;
}

// meta /v2/versions/loader/{game} -> first stable loader, else first.
inline std::string pickLoader(const js::Value& list) {
    std::string first;
    for (auto& e : list.a) {
        const js::Value* l = e.find("loader");
        if (!l) continue;
        std::string v = l->str("version");
        if (!safeName(v)) continue;
        if (first.empty()) first = v;
        const js::Value* st = l->find("stable");
        if (st && st->isTrue()) return v;
    }
    return first;
}

// ---------- mod catalog ----------
struct CatalogEntry { const char* slug; const char* name; const char* group; const char* info; bool on; };

inline const std::vector<CatalogEntry>& catalog() {
    static const std::vector<CatalogEntry> c = {
        {"sodium", "Sodium", "Performance", "Faster chunk rendering", true},
        {"lithium", "Lithium", "Performance", "Faster game logic", true},
        {"ferrite-core", "FerriteCore", "Performance", "Lower memory use", true},
        {"immediatelyfast", "ImmediatelyFast", "Performance", "Faster HUD and text drawing", true},
        {"entityculling", "Entity Culling", "Performance", "Skips hidden entities", true},
        {"moreculling", "More Culling", "Performance", "Skips hidden block faces", false},
        {"dynamic-fps", "Dynamic FPS", "Performance", "Lower FPS when unfocused", true},
        {"renderscale", "RenderScale", "Video", "Render scale, set it in game", true},
        {"iris", "Iris", "Video", "Shader packs", false},
        {"continuity", "Continuity", "Video", "Connected textures", false},
        {"lambdynamiclights", "LambDynamicLights", "Video", "Held torches give light", false},
        {"zoomify", "Zoomify", "HUD", "Zoom key", true},
        {"appleskin", "AppleSkin", "HUD", "Food and saturation info", true},
        {"betterf3", "BetterF3", "HUD", "Cleaner debug screen", false},
        {"jade", "Jade", "HUD", "Shows what you look at", false},
        {"xaeros-minimap", "Xaero's Minimap", "HUD", "Minimap", false},
        {"xaeros-world-map", "Xaero's World Map", "HUD", "Full world map", false},
        {"modmenu", "Mod Menu", "Utility", "Mod settings in game", true},
        {"shulkerboxtooltip", "Shulker Box Tooltip", "Utility", "Preview shulker contents", false},
        {"mouse-tweaks", "Mouse Tweaks", "Utility", "Faster inventory dragging", false},
        {"chat-heads", "Chat Heads", "Utility", "Player heads in chat", false},
    };
    return c;
}

// ---------- settings / install request ----------
struct Request {
    std::string game;
    int ramGb = 4;
    std::vector<std::string> mods;   // catalog slugs, catalog order
};

// "<version>|<ramGB>|slug,slug". Unknown slugs are dropped.
inline bool parseRequest(const std::string& text, Request& out) {
    const size_t a = text.find('|'), b = a == std::string::npos ? a : text.find('|', a + 1);
    if (b == std::string::npos) return false;
    Request r;
    r.game = text.substr(0, a);
    if (!safeName(r.game) || !supportedRelease(r.game)) return false;
    const std::string ram = text.substr(a + 1, b - a - 1);
    if (ram.empty() || ram.size() > 2 || ram.find_first_not_of("0123456789") != std::string::npos) return false;
    r.ramGb = std::stoi(ram);
    if (r.ramGb < 2 || r.ramGb > 16) return false;
    const std::string mods = "," + text.substr(b + 1) + ",";
    for (auto& e : catalog())
        if (mods.find("," + std::string(e.slug) + ",") != std::string::npos) r.mods.push_back(e.slug);
    out = r;
    return true;
}

inline std::string formatRequest(const Request& r) {
    std::string s = r.game + "|" + std::to_string(r.ramGb) + "|";
    for (size_t i = 0; i < r.mods.size(); ++i) s += (i ? "," : "") + r.mods[i];
    return s;
}

// ---------- Modrinth ----------
struct Dependency { std::string project, version; };
struct ModFile {
    std::string url, filename, sha512, project, versionId;
    std::vector<Dependency> needs;
    std::vector<std::string> conflicts;
    bool pinned = false;
};

// One Modrinth version object -> ModFile (empty url if unusable).
inline ModFile readVersion(const js::Value& v) {
    const js::Value* files = v.find("files");
    if (!files || files->a.empty()) return {};
    const js::Value* f = &files->a[0];
    for (auto& c : files->a) {
        const js::Value* p = c.find("primary");
        if (p && p->isTrue()) { f = &c; break; }
    }
    const js::Value* h = f->find("hashes");
    ModFile m;
    m.url = f->str("url");
    m.filename = f->str("filename");
    m.sha512 = h ? h->str("sha512") : "";
    m.project = v.str("project_id");
    m.versionId = v.str("id");
    if (m.url.rfind("https://cdn.modrinth.com/", 0) != 0 || !safeJarName(m.filename) || m.sha512.size() != 128)
        return {};
    if (const js::Value* deps = v.find("dependencies"))
        for (auto& d : deps->a) {
            const std::string type = d.str("dependency_type");
            if (type == "required") m.needs.push_back({d.str("project_id"), d.str("version_id")});
            else if (type == "incompatible" && !d.str("project_id").empty()) m.conflicts.push_back(d.str("project_id"));
        }
    return m;
}

// Version list -> newest "release", else newest of any type.
inline ModFile pickMod(const js::Value& list) {
    for (int releaseOnly = 1; releaseOnly >= 0; --releaseOnly)
        for (auto& v : list.a) {
            if (releaseOnly && v.str("version_type") != "release") continue;
            ModFile m = readVersion(v);
            if (!m.url.empty()) return m;
        }
    return {};
}

// Returns the response body, "" for HTTP 404. Any other failure must throw, so that a
// network outage aborts the install instead of looking like "no build".
using Fetch = std::function<std::string(const std::string&)>;

struct Resolved {
    std::vector<ModFile> files;
    std::vector<std::string> skipped;   // requested slugs with no usable build
};

class Resolver {
    const std::string query;
    const Fetch fetch;
    std::vector<ModFile> files;

    ModFile* find(const std::string& project) {
        for (auto& f : files) if (f.project == project) return &f;
        return nullptr;
    }
    // Adds a mod and everything it requires. False = cannot be satisfied.
    bool add(const std::string& project, const std::string& pin, int depth) {
        if (depth > 16) return false;
        if (!project.empty())
            if (ModFile* have = find(project)) {
                if (pin.empty() || have->versionId == pin) return true;
                if (have->pinned) return false;
            }
        ModFile m;
        if (!pin.empty()) {
            if (!safeName(pin)) return false;
            const std::string body = fetch("https://api.modrinth.com/v2/version/" + pin);
            if (body.empty()) return false;
            m = readVersion(js::parse(body));
            m.pinned = true;
        } else {
            if (!safeName(project)) return false;
            const std::string body = fetch("https://api.modrinth.com/v2/project/" + project + "/version?" + query);
            if (body.empty()) return false;
            m = pickMod(js::parse(body));
        }
        if (m.url.empty() || m.project.empty()) return false;
        if (ModFile* have = find(m.project)) {       // requested by slug, already present by id
            if (!m.pinned || have->versionId == m.versionId) { have->pinned |= m.pinned; return true; }
            if (have->pinned) return false;
            *have = m;                               // an exact requirement beats "newest"
        } else {
            files.push_back(m);
        }
        for (auto& d : m.needs)
            if (!add(d.project, d.version, depth + 1)) return false;
        return true;
    }
    bool conflicting() {
        for (auto& f : files)
            for (auto& c : f.conflicts)
                if (find(c)) return true;
        return false;
    }
public:
    // loader: "fabric" or "legacy-fabric". game must already be validated.
    Resolver(const std::string& loader, const std::string& game, Fetch f)
        : query("loaders=%5B%22" + loader + "%22%5D&game_versions=%5B%22" + game + "%22%5D"), fetch(std::move(f)) {}

    Resolved run(const std::vector<std::string>& slugs) {
        Resolved r;
        files.clear();
        for (auto& slug : slugs) {
            const auto before = files;                 // all-or-nothing per requested mod
            if (!add(slug, "", 0) || conflicting()) {
                files = before;
                r.skipped.push_back(slug);
            }
        }
        r.files = files;
        return r;
    }
};

// ---------- launcher profile ----------
// Same GC flags the official launcher uses by default; only the heap size changes.
inline std::string javaArgs(int ramGb) {
    return "-Xmx" + std::to_string(ramGb) + "G -XX:+UnlockExperimentalVMOptions -XX:+UseG1GC -XX:G1NewSizePercent=20"
           " -XX:G1ReservePercent=20 -XX:MaxGCPauseMillis=50 -XX:G1HeapRegionSize=32M";
}

// Adds or updates one profile without touching anything else in launcher_profiles.json.
inline void addProfile(js::Value& root, const std::string& game, const std::string& versionId,
                       const std::string& gameDir, const std::string& now, int ramGb) {
    js::Value& p = root["profiles"]["godless-" + game];
    if (p.type == js::Value::Null) p["created"] = now;
    p["name"] = "Godless " + game;
    p["type"] = "custom";
    p["lastUsed"] = now;              // newest lastUsed = preselected in the launcher
    p["lastVersionId"] = versionId;
    p["gameDir"] = gameDir;
    p["javaArgs"] = javaArgs(ramGb);
}

} // namespace core
