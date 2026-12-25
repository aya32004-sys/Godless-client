#pragma once
// Minimal JSON reader/writer. Numbers keep their original text.
#include <cctype>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace js {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    std::string s;                                      // String text, Number/Bool literal
    std::vector<Value> a;                               // Array
    std::vector<std::pair<std::string, Value>> o;       // Object, order preserved

    Value() = default;
    Value(const std::string& v) : type(String), s(v) {}
    Value(const char* v) : type(String), s(v) {}
    static Value object() { Value v; v.type = Object; return v; }
    static Value array() { Value v; v.type = Array; return v; }

    bool isTrue() const { return type == Bool && s == "true"; }
    const Value* find(const std::string& k) const {
        for (auto& p : o) if (p.first == k) return &p.second;
        return nullptr;
    }
    std::string str(const std::string& k) const {
        const Value* v = find(k);
        return v && v->type == String ? v->s : std::string();
    }
    Value& operator[](const std::string& k) {
        if (type == Null) type = Object;
        if (type != Object) throw std::runtime_error("JSON: not an object");
        for (auto& p : o) if (p.first == k) return p.second;
        o.emplace_back(k, Value());
        return o.back().second;
    }
};

class Parser {
    const std::string& t;
    size_t i = 0;
    int depth = 0;
    [[noreturn]] void fail() const { throw std::runtime_error("JSON: parse error at byte " + std::to_string(i)); }
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i; }
    bool eat(char c) { ws(); if (i < t.size() && t[i] == c) { ++i; return true; } return false; }
    unsigned hex4() {
        if (i + 4 > t.size()) fail();
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = t[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else fail();
        }
        return v;
    }
    static void utf8(std::string& out, unsigned c) {
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xC0 | (c >> 6)); out += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { out += char(0xE0 | (c >> 12)); out += char(0x80 | ((c >> 6) & 63)); out += char(0x80 | (c & 63)); }
        else { out += char(0xF0 | (c >> 18)); out += char(0x80 | ((c >> 12) & 63)); out += char(0x80 | ((c >> 6) & 63)); out += char(0x80 | (c & 63)); }
    }
    std::string string() {
        if (!eat('"')) fail();
        std::string out;
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"') return out;
            if (c != '\\') { out += c; continue; }
            if (i >= t.size()) fail();
            char e = t[i++];
            switch (e) {
                case '"': case '\\': case '/': out += e; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned u = hex4();
                    if (u >= 0xD800 && u < 0xDC00 && t.compare(i, 2, "\\u") == 0) {
                        i += 2;
                        unsigned lo = hex4();
                        if (lo < 0xDC00 || lo > 0xDFFF) fail();
                        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(out, u);
                    break;
                }
                default: fail();
            }
        }
        fail();
    }
public:
    explicit Parser(const std::string& text) : t(text) {
        if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) i = 3;
    }
    Value value() {
        ws();
        if (i >= t.size() || ++depth > 100) fail();
        Value v;
        if (t[i] == '{') {
            ++i; v.type = Value::Object;
            if (!eat('}')) {
                do {
                    std::string k = string();
                    if (!eat(':')) fail();
                    v.o.emplace_back(std::move(k), value());
                } while (eat(','));
                if (!eat('}')) fail();
            }
        } else if (t[i] == '[') {
            ++i; v.type = Value::Array;
            if (!eat(']')) {
                do v.a.push_back(value()); while (eat(','));
                if (!eat(']')) fail();
            }
        } else if (t[i] == '"') {
            v.type = Value::String; v.s = string();
        } else if (t.compare(i, 4, "true") == 0) { v.type = Value::Bool; v.s = "true"; i += 4; }
        else if (t.compare(i, 5, "false") == 0) { v.type = Value::Bool; v.s = "false"; i += 5; }
        else if (t.compare(i, 4, "null") == 0) { i += 4; }
        else {
            size_t start = i;
            while (i < t.size() && (std::isdigit((unsigned char)t[i]) || std::string("+-.eE").find(t[i]) != std::string::npos)) ++i;
            if (i == start) fail();
            v.type = Value::Number; v.s = t.substr(start, i - start);
        }
        --depth;
        return v;
    }
    void end() { ws(); if (i != t.size()) fail(); }
};

inline Value parse(const std::string& text) {
    Parser p(text);
    Value v = p.value();
    p.end();
    return v;
}

inline void quote(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += char(c);
    }
    out += '"';
}

inline void dump(const Value& v, std::string& out) {
    switch (v.type) {
        case Value::Null: out += "null"; break;
        case Value::Bool: case Value::Number: out += v.s; break;
        case Value::String: quote(out, v.s); break;
        case Value::Array:
            out += '[';
            for (size_t n = 0; n < v.a.size(); ++n) { if (n) out += ','; dump(v.a[n], out); }
            out += ']';
            break;
        case Value::Object:
            out += '{';
            for (size_t n = 0; n < v.o.size(); ++n) {
                if (n) out += ',';
                quote(out, v.o[n].first); out += ':'; dump(v.o[n].second, out);
            }
            out += '}';
            break;
    }
}
inline std::string dump(const Value& v) { std::string out; dump(v, out); return out; }

} // namespace js
