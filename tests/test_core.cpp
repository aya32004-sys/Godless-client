#undef NDEBUG   // keep asserts alive in Release builds
#include <cassert>
#include <cstdio>
#include <map>
#include "../src/core.hpp"

static const std::string H(128, 'a');
static std::string ver(const std::string& project, const std::string& id, const std::string& deps = "") {
    return R"({"project_id":")" + project + R"(","id":")" + id + R"(","version_type":"release","dependencies":[)" + deps +
           R"(],"files":[{"url":"https://cdn.modrinth.com/)" + id + R"(","filename":")" + id +
           R"(.jar","primary":true,"hashes":{"sha512":")" + H + R"("}}]})";
}
static std::string dep(const std::string& project, const std::string& version = "", const char* type = "required") {
    return R"({"project_id":")" + project + R"(","version_id":)" + (version.empty() ? "null" : "\"" + version + "\"") +
           R"(,"dependency_type":")" + type + R"("})";
}

int main() {
    using namespace core;
    assert(safeName("26.4.1") && !safeName("a/b") && !safeName(".."));
    assert(safeJarName("Xaero's Minimap (fabric) [1].jar"));
    for (auto bad : {"a.zip", "..\\x.jar", "a/b.jar", "c:x.jar", ".jar", "a..b.jar"}) assert(!safeJarName(bad));

    for (auto ok : {"1.8", "1.8.9", "1.14", "1.21.11", "26.4.1", "27.1"}) assert(supportedRelease(ok));
    for (auto bad : {"1.7.10", "26.4-pre1", "24w14a", "1", "", "1..8", "26."}) assert(!supportedRelease(bad));

    auto mf = js::parse(R"({"versions":[{"id":"26.5-snapshot-1","type":"snapshot"},{"id":"26.4.1","type":"release"},
        {"id":"1.8","type":"release"},{"id":"1.7.10","type":"release"}]})");
    assert((mojangReleases(mf) == std::vector<std::string>{"26.4.1", "1.8"}));
    auto fab = gameSet(js::parse(R"([{"version":"26.4.1","stable":true}])"));
    auto leg = gameSet(js::parse(R"([{"version":"1.8.9","stable":true}])"));
    assert(chooseLoader("26.4.1", fab, leg) == Loader::Fabric);
    assert(chooseLoader("1.8.9", fab, leg) == Loader::LegacyFabric);
    assert(chooseLoader("1.8", fab, leg) == Loader::Vanilla);

    auto l = js::parse(R"([{"loader":{"version":"2","stable":false}},{"loader":{"version":"1","stable":true}}])");
    assert(pickLoader(l) == "1" && pickLoader(js::parse("[]")).empty());

    Request rq;
    assert(parseRequest("26.4.1|6|modmenu,evil,sodium", rq));
    assert(formatRequest(rq) == "26.4.1|6|sodium,modmenu");
    for (auto bad : {"", "26.4.1", "26.4.1|4", "../x|4|", "26.4.1|999|", "26.4.1|1|", "1.7.10|4|", "26.4.1|x|"})
        assert(!parseRequest(bad, rq));

    // Resolver against a fake Modrinth.
    const std::string api = "https://api.modrinth.com/v2/";
    const std::string q = "/version?loaders=%5B%22fabric%22%5D&game_versions=%5B%2226.4%22%5D";
    std::map<std::string, std::string> web = {
        {api + "project/sodium" + q, "[" + ver("SOD", "sodium-new") + "]"},
        {api + "project/iris" + q, "[" + ver("IRIS", "iris1", dep("SOD", "sodium-old")) + "]"},
        {api + "version/sodium-old", ver("SOD", "sodium-old")},
        {api + "project/modmenu" + q, "[" + ver("MM", "mm1", dep("API")) + "]"},
        {api + "project/API" + q, "[" + ver("API", "api1") + "]"},
        {api + "project/broken" + q, "[" + ver("BR", "br1", dep("API") + "," + dep("GONE")) + "]"},
        {api + "project/hater" + q, "[" + ver("HT", "ht1", dep("SOD", "", "incompatible")) + "]"},
        {api + "project/empty" + q, "[]"},
    };
    Fetch fake = [&](const std::string& u) { auto i = web.find(u); return i == web.end() ? std::string() : i->second; };
    auto names = [](const Resolved& r) {
        std::set<std::string> s;
        for (auto& f : r.files) s.insert(f.filename);
        return s;
    };
    Resolver res("fabric", "26.4", fake);
    // Exact dependency wins in either order.
    assert((names(res.run({"sodium", "iris"})) == std::set<std::string>{"sodium-old.jar", "iris1.jar"}));
    assert((names(res.run({"iris", "sodium"})) == std::set<std::string>{"sodium-old.jar", "iris1.jar"}));
    auto r = res.run({"modmenu", "empty", "missing"});
    assert((names(r) == std::set<std::string>{"mm1.jar", "api1.jar"}));
    assert((r.skipped == std::vector<std::string>{"empty", "missing"}));
    r = res.run({"broken"});                       // a missing dependency drops the whole mod
    assert(r.files.empty() && r.skipped.size() == 1);
    r = res.run({"sodium", "hater"});
    assert(r.files.size() == 1 && r.skipped == std::vector<std::string>{"hater"});
    bool threw = false;                            // outage must abort, not skip
    try { Resolver("fabric", "26.4", [](const std::string&) -> std::string { throw std::runtime_error("down"); }).run({"sodium"}); }
    catch (const std::exception&) { threw = true; }
    assert(threw);

    auto p = js::parse("\xEF\xBB\xBF{\"profiles\":{\"x\":{\"name\":\"keep \\u00e9 \\ud83d\\ude00\"}},\"version\":3}");
    addProfile(p, "26.4.1", "id", "C:\\a \"b\"", "T1", 4);
    addProfile(p, "26.4.1", "id2", "C:\\a", "T2", 8);
    auto o = js::parse(js::dump(p));
    assert(o.find("profiles")->o.size() == 2 && o.find("version")->s == "3");
    auto* gp = o.find("profiles")->find("godless-26.4.1");
    assert(gp->str("created") == "T1" && gp->str("lastUsed") == "T2" && gp->str("lastVersionId") == "id2");
    assert(gp->str("javaArgs").rfind("-Xmx8G ", 0) == 0);
    assert(o.find("profiles")->find("x")->str("name") == "keep \xC3\xA9 \xF0\x9F\x98\x80");
    for (auto bad : {"{", "[1,]", "{\"a\":1}x", "\"\\q\""}) {
        bool t = false;
        try { js::parse(bad); } catch (const std::exception&) { t = true; }
        assert(t);
    }
    std::puts("ALL TESTS PASSED");
}
