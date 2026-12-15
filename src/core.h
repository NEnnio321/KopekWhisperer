// core.h - portable save model: parses the (decrypted) ES3 JSON text into editable leaves, keeping exact offsets
// so unedited bytes are preserved. No Windows dependencies (unit-testable on Linux).
#pragma once
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>

struct Leaf {
    uint32_t nameOff, nameLen;   // into Model::pool
    uint32_t vs, ve;             // value text range in Model::text (strings include their quotes)
    uint16_t type;               // index into Model::types
    uint8_t kind;                // 'n' number, 'b' bool, 's' string, 'z' null
    uint8_t flags;               // 1 = read only, 2 = integral number
};

static inline void AppendUtf8(std::string& o, uint32_t cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
}

// text is a JSON string literal including quotes -> raw UTF-8
static inline std::string JsonUnquote(const char* p, size_t n) {
    std::string o; if (n < 2) return o;
    for (size_t i = 1; i + 1 < n; i++) {
        char c = p[i];
        if (c != '\\') { o += c; continue; }
        if (++i + 1 > n - 1 + 1) break;
        char e = p[i];
        switch (e) {
            case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
            case 'b': o += '\b'; break; case 'f': o += '\f'; break;
            case 'u': {
                auto hex4 = [&](size_t at) { uint32_t v = 0; for (int k = 0; k < 4; k++) { char h = (at + k < n) ? p[at + k] : '0'; v <<= 4; v |= (h >= '0' && h <= '9') ? h - '0' : (h | 32) - 'a' + 10; } return v; };
                uint32_t cp = hex4(i + 1); i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < n && p[i + 1] == '\\' && p[i + 2] == 'u') { uint32_t lo = hex4(i + 3); cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                AppendUtf8(o, cp); break; }
            default: o += e;
        }
    }
    return o;
}

static inline std::string JsonQuote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
            default: if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c;
        }
    }
    return o + "\"";
}

struct Model {
    std::string text;                 // decrypted JSON (without padding)
    std::string pool;                 // all leaf display names
    std::vector<std::string> types;   // short type names
    std::vector<Leaf> leaves;
    std::unordered_map<std::string, int> byName;
    std::map<int, std::string> edits; // leaf index -> new literal text
    std::string error;

    std::string Name(int i) const { return pool.substr(leaves[i].nameOff, leaves[i].nameLen); }
    const std::string& TypeOf(int i) const { return types[leaves[i].type]; }
    int Find(const std::string& n) const { auto it = byName.find(n); return it == byName.end() ? -1 : it->second; }

    // current literal text (pending edit or original)
    std::string Literal(int i) const { auto it = edits.find(i); if (it != edits.end()) return it->second; return text.substr(leaves[i].vs, leaves[i].ve - leaves[i].vs); }
    // user-facing value text
    std::string Display(int i) const {
        std::string lit = Literal(i);
        if (leaves[i].kind == 's') return JsonUnquote(lit.data(), lit.size());
        return lit;
    }
    bool Modified(int i) const { return edits.count(i) > 0; }

    // validate user text for leaf i and turn it into a JSON literal; returns false + msg when invalid
    bool MakeLiteral(int i, const std::string& in, std::string& lit, std::string& msg) const {
        const Leaf& L = leaves[i];
        if (L.flags & 1) { msg = "This value can't be edited."; return false; }
        std::string s = in; while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
        size_t a = 0; while (a < s.size() && s[a] == ' ') a++; s = s.substr(a);
        if (L.kind == 's') { lit = JsonQuote(in); return true; }
        if (L.kind == 'b') {
            std::string l; for (char c : s) l += (char)tolower((unsigned char)c);
            if (l == "true" || l == "1" || l == "yes" || l == "on") { lit = "true"; return true; }
            if (l == "false" || l == "0" || l == "no" || l == "off") { lit = "false"; return true; }
            msg = "Use true or false."; return false;
        }
        if (L.kind == 'n') {
            std::string t = s; for (auto& c : t) if (c == ',') c = '.';
            if (t.empty()) { msg = "Enter a number."; return false; }
            char* end = nullptr; double d = strtod(t.c_str(), &end);
            if (*end || !std::isfinite(d)) { msg = "That isn't a valid number."; return false; }
            if (t.find_first_of("xXnNiI") != std::string::npos || t[0] == '+' ) { msg = "That isn't a valid number."; return false; }
            if (L.flags & 2) {
                if (t.find_first_of(".eE") != std::string::npos) { if (d != std::floor(d)) { msg = "This value must be a whole number."; return false; } char b[40]; snprintf(b, sizeof b, "%.0f", d); t = b; }
            }
            lit = t; return true;
        }
        msg = "This value can't be edited."; return false;
    }
    bool SetEdit(int i, const std::string& userText, std::string& msg) {
        std::string lit; if (!MakeLiteral(i, userText, lit, msg)) return false;
        std::string orig = text.substr(leaves[i].vs, leaves[i].ve - leaves[i].vs);
        if (lit == orig) edits.erase(i); else edits[i] = lit;
        return true;
    }
    std::string Build() const {
        std::string o; o.reserve(text.size() + 1024); size_t pos = 0;
        for (auto& e : edits) { const Leaf& L = leaves[e.first]; o.append(text, pos, L.vs - pos); o += e.second; pos = L.ve; }
        o.append(text, pos, std::string::npos); return o;
    }

    // ---------------- parsing ----------------
    const char* P; size_t N; size_t i_;
    std::vector<std::string> pathStack;
    bool suppress = false; int curType = 0; bool curRO = false; bool curIntegral = false;

    void ws() { while (i_ < N && (P[i_] == ' ' || P[i_] == '\t' || P[i_] == '\r' || P[i_] == '\n')) i_++; }
    bool fail(const char* m) { if (error.empty()) error = m; return false; }
    bool skipString(size_t& s, size_t& e) {
        if (i_ >= N || P[i_] != '"') return fail("expected string");
        s = i_++; while (i_ < N && P[i_] != '"') { if (P[i_] == '\\') i_++; i_++; }
        if (i_ >= N) return fail("unterminated string"); i_++; e = i_; return true;
    }
    static std::string ShortType(const std::string& t) {
        size_t g = t.find("`1[[");
        if (g != std::string::npos) { size_t a = g + 4; size_t c = t.find(',', a); std::string in = t.substr(a, (c == std::string::npos ? t.size() : c) - a); size_t d = in.rfind('.'); if (d != std::string::npos) in = in.substr(d + 1); return "List<" + in + ">"; }
        size_t c = t.find(','); std::string s = t.substr(0, c); if (s.rfind("System.", 0) == 0) s = s.substr(7); return s;
    }
    static bool IsIntegralType(const std::string& t) {
        std::string l; for (char c : t) l += (char)tolower((unsigned char)c);
        size_t c = l.find(','); if (c != std::string::npos) { size_t g = l.find("`1[["); if (g == std::string::npos) l = l.substr(0, c); }
        if (l == "int" || l == "uint" || l == "long" || l == "short" || l == "ulong" || l == "byte") return true;
        return l.find("int32") != std::string::npos || l.find("int64") != std::string::npos || l.find("uint") != std::string::npos || l.find("byte[]") != std::string::npos || l.find("int16") != std::string::npos;
    }
    int TypeIdx(const std::string& s) { for (size_t k = 0; k < types.size(); k++) if (types[k] == s) return (int)k; types.push_back(s); return (int)types.size() - 1; }

    void AddLeaf(const std::string& name, size_t vs, size_t ve, char kind) {
        if (suppress) return;
        Leaf L; L.nameOff = (uint32_t)pool.size(); L.nameLen = (uint32_t)name.size(); pool += name;
        L.vs = (uint32_t)vs; L.ve = (uint32_t)ve; L.type = (uint16_t)curType; L.kind = (uint8_t)kind;
        L.flags = (curRO || kind == 'z' ? 1 : 0) | (curIntegral ? 2 : 0);
        byName.emplace(name, (int)leaves.size()); leaves.push_back(L);
    }
    std::string Path() const { std::string p; for (auto& s : pathStack) p += s; return p; }

    // value inside an entry's "value" slot (or deeper)
    bool parseValue() {
        ws(); if (i_ >= N) return fail("unexpected end");
        char c = P[i_];
        if (c == '{') {
            i_++; ws(); if (P[i_] == '}') { i_++; return true; }
            for (;;) { ws(); size_t s, e; if (!skipString(s, e)) return false; std::string k = JsonUnquote(P + s, e - s);
                ws(); if (P[i_] != ':') return fail("expected :"); i_++;
                pathStack.push_back("." + k); if (!parseValue()) return false; pathStack.pop_back();
                ws(); if (P[i_] == ',') { i_++; continue; } if (P[i_] == '}') { i_++; return true; } return fail("expected , or }"); }
        }
        if (c == '[') {
            i_++; ws(); if (P[i_] == ']') { i_++; return true; } int idx = 0;
            for (;;) { pathStack.push_back("[" + std::to_string(idx++) + "]"); if (!parseValue()) return false; pathStack.pop_back();
                ws(); if (P[i_] == ',') { i_++; continue; } if (P[i_] == ']') { i_++; return true; } return fail("expected , or ]"); }
        }
        if (c == '"') { size_t s, e; if (!skipString(s, e)) return false; AddLeaf(Path(), s, e, 's'); return true; }
        size_t s = i_;
        if (!strncmp(P + i_, "true", 4)) { i_ += 4; AddLeaf(Path(), s, i_, 'b'); return true; }
        if (!strncmp(P + i_, "false", 5)) { i_ += 5; AddLeaf(Path(), s, i_, 'b'); return true; }
        if (!strncmp(P + i_, "null", 4)) { i_ += 4; AddLeaf(Path(), s, i_, 'z'); return true; }
        while (i_ < N && (isdigit((unsigned char)P[i_]) || P[i_] == '-' || P[i_] == '+' || P[i_] == '.' || P[i_] == 'e' || P[i_] == 'E')) i_++;
        if (i_ == s) return fail("unexpected character");
        AddLeaf(Path(), s, i_, 'n'); return true;
    }

    bool Parse() {
        leaves.clear(); pool.clear(); types.clear(); byName.clear(); edits.clear(); error.clear();
        P = text.data(); N = text.size(); i_ = 0; byName.reserve(1 << 17);
        ws(); if (i_ >= N || P[i_] != '{') return fail("not a save file");
        i_++; ws(); if (P[i_] == '}') return true;
        for (;;) {
            ws(); size_t s, e; if (!skipString(s, e)) return false; std::string key = JsonUnquote(P + s, e - s);
            ws(); if (P[i_] != ':') return fail("expected :"); i_++; ws();
            if (P[i_] != '{') return fail("unexpected entry layout");
            // entry: { "__type": T, "value": V }
            i_++; std::string tname = "?"; size_t entryStart = i_; (void)entryStart;
            // find the type first (it is the first member in ES3 output, but don't rely on that)
            { size_t save = i_; int depth = 0; size_t j = i_; bool inStr = false;
              for (; j < N; j++) { char ch = P[j]; if (inStr) { if (ch == '\\') j++; else if (ch == '"') inStr = false; continue; }
                if (ch == '"') { if (depth == 0 && !strncmp(P + j, "\"__type\"", 8)) { size_t k = j + 8; while (k < N && (P[k] == ' ' || P[k] == ':')) k++; if (P[k] == '"') { size_t k2 = k + 1; while (k2 < N && P[k2] != '"') { if (P[k2] == '\\') k2++; k2++; } tname = JsonUnquote(P + k, k2 + 1 - k); } break; } inStr = true; }
                else if (ch == '{' || ch == '[') depth++; else if (ch == '}' || ch == ']') { if (depth == 0) break; depth--; } }
              i_ = save; }
            curType = TypeIdx(ShortType(tname)); curIntegral = IsIntegralType(tname); curRO = tname.find("Byte[]") != std::string::npos;
            pathStack.clear(); pathStack.push_back(key);
            ws(); if (P[i_] != '}') for (;;) {
                ws(); size_t ks, ke; if (!skipString(ks, ke)) return false; std::string mk = JsonUnquote(P + ks, ke - ks);
                ws(); if (P[i_] != ':') return fail("expected :"); i_++;
                if (mk == "value") { if (!parseValue()) return false; }
                else { pathStack.push_back("." + mk); bool ro = curRO, sp = suppress; curRO = true; if (mk == "__type") suppress = true; if (!parseValue()) return false; curRO = ro; suppress = sp; pathStack.pop_back(); }
                ws(); if (P[i_] == ',') { i_++; continue; } if (P[i_] == '}') break; return fail("expected , or }");
            }
            i_++; // closing }
            // __type leaves are noise: they're hidden by flag in the UI via name suffix check
            ws(); if (P[i_] == ',') { i_++; continue; } if (P[i_] == '}') { i_++; return true; } return fail("expected , or }");
        }
    }
};
