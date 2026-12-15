// Kopek Whisperer - save editor for Red Life. Opens SaveFile.es3, edits any value, writes it back (with backup).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <map>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <algorithm>
#include "core.h"
#include "crypto.h"

#define APP_NAME L"Kopek Whisperer"
#define APP_VER L"1.3"

// ---------- ids ----------
enum {
    ID_OPEN = 100, ID_SAVE, ID_RELOAD, ID_PATH, ID_DARK, ID_TABQ, ID_TABA, ID_TABC, ID_TABF, ID_FLULIST, ID_FLUAPPLY, ID_FLUFILL, ID_FLUFIX, ID_CARCOMBO, ID_CARLIST, ID_FIXBOLTS, ID_LOOSEN, ID_REPAIR, ID_SELAPPLY, ID_STATUS, ID_SEARCH, ID_MODONLY, ID_LIST, ID_SELKEY, ID_VALUE, ID_APPLY, ID_REVERT, ID_SETMAX,
    ID_ALLKEYS, ID_NOKEYS,
    ID_Q = 1000 // quick controls start here
};

// ---------- state ----------
static HWND g_wnd, g_tabQ, g_tabA, g_tabC, g_tabF, g_status, g_path, g_btnOpen, g_btnSave, g_btnReload;
static HFONT g_font; static int g_dpi = 96;
using namespace Gdiplus;
static Model g_m; static std::wstring g_file; static bool g_loaded = false;
static std::vector<int> g_view; static int g_sel = -1;
static std::string g_lower; // lowercase copy of pool for searching
static int S(int v) { return MulDiv(v, g_dpi, 96); }
static bool CollectAll();

// all-values page
static HWND g_search, g_modonly, g_selkey, g_valLbl, g_value, g_apply, g_revert, g_typeLbl;

// quick page
struct QCtl { HWND label = 0, ctl = 0; int leaf = -1, leaf2 = -1; int mode = 0; /*0 text 1 number 2 hours 3 check*/ std::wstring shown; };
static std::vector<QCtl> g_q;
static HWND g_grp[5];
static HWND g_btnMax, g_btnAllKeys, g_btnNoKeys, g_note1, g_note2;
struct QDef { const wchar_t* label; const char* key; const char* key2; int mode; int group; };
static const QDef kDefs[] = {
    { L"Name", "PlayerName", nullptr, 0, 0 }, { L"Money", "PlayerMoney", "PlayerMoneyExact", 1, 0 }, { L"Day", "Day", nullptr, 1, 0 },
    { L"Time of day (hours, 0-24)", "SecondsToday", nullptr, 2, 0 }, { L"Days in jail", "world_jailDays", nullptr, 1, 0 },
    { L"X", "world_playerPosition.x", nullptr, 1, 1 }, { L"Y", "world_playerPosition.y", nullptr, 1, 1 }, { L"Z", "world_playerPosition.z", nullptr, 1, 1 },
    { L"Hunger", "PlayerHunger", nullptr, 1, 2 }, { L"Thirst", "PlayerThirst", nullptr, 1, 2 }, { L"Bladder", "PlayerBladder", nullptr, 1, 2 },
    { L"Stress", "PlayerStress", nullptr, 1, 2 }, { L"Fatigue", "PlayerFatigue", nullptr, 1, 2 }, { L"Dirtiness", "PlayerDirty", nullptr, 1, 2 },
    { L"Hangover", "PlayerHangover", nullptr, 1, 2 }, { L"Drunk", "world_playerDrunk", nullptr, 1, 2 },
};
static const int kNumDefs = sizeof(kDefs) / sizeof(kDefs[0]);
static const int MAXKEYS = 12, MAXFUEL = 8;
static int g_fixedCount = 0, g_keyBase = 0, g_fuelBase = 0, g_page = 0;

// ---------- helpers ----------
static std::wstring U8W(const std::string& s) { if (s.empty()) return L""; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w; }
static std::string W8(const std::wstring& w) { if (w.empty()) return ""; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, 0, 0); return s; }
static std::wstring GetText(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, &w[0], n + 1); w.resize(n); return w; }
static void SetStatus(const std::wstring& s) { SetWindowTextW(g_status, s.c_str()); }
static void Msg(const std::wstring& s, UINT icon = MB_ICONINFORMATION) { MessageBoxW(g_wnd, s.c_str(), APP_NAME, MB_OK | icon); }
static void UpdateTitle() {
    std::wstring t = APP_NAME; if (g_loaded) { size_t p = g_file.find_last_of(L"\\/"); t += L" - " + (p == std::wstring::npos ? g_file : g_file.substr(p + 1)); if (!g_m.edits.empty()) t += L" *"; }
    SetWindowTextW(g_wnd, t.c_str());
    EnableWindow(g_btnSave, g_loaded); EnableWindow(g_btnReload, g_loaded);
}
static void UpdateStatus() {
    if (!g_loaded) { SetStatus(L"Open your SaveFile.es3 to start. Close Red Life first."); return; }
    wchar_t b[200]; swprintf(b, 200, L"%zu values   |   %zu pending change%ls   |   changes are written when you press Save (a backup is made first)", g_m.leaves.size(), g_m.edits.size(), g_m.edits.size() == 1 ? L"" : L"s");
    SetStatus(b);
}
static bool GameRunning() {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (s == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e; e.dwSize = sizeof e; bool found = false;
    if (Process32FirstW(s, &e)) do { if (!_wcsicmp(e.szExeFile, L"Red Life.exe")) { found = true; break; } } while (Process32NextW(s, &e));
    CloseHandle(s); return found;
}
static bool ReadFileBytes(const std::wstring& p, std::vector<BYTE>& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz); out.resize((size_t)sz.QuadPart); DWORD got = 0; bool ok = true; size_t off = 0;
    while (off < out.size()) { DWORD n = (DWORD)std::min<size_t>(out.size() - off, 1 << 24); if (!ReadFile(h, out.data() + off, n, &got, 0) || !got) { ok = false; break; } off += got; }
    CloseHandle(h); return ok;
}
static bool WriteFileBytes(const std::wstring& p, const std::vector<BYTE>& d) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (h == INVALID_HANDLE_VALUE) return false;
    size_t off = 0; DWORD put = 0; bool ok = true;
    while (off < d.size()) { DWORD n = (DWORD)std::min<size_t>(d.size() - off, 1 << 24); if (!WriteFile(h, d.data() + off, n, &put, 0) || !put) { ok = false; break; } off += put; }
    if (ok) FlushFileBuffers(h); CloseHandle(h); return ok;
}
static std::wstring DefaultSaveDir() {
    wchar_t* p = nullptr; std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, 0, &p)) && p) { r = std::wstring(p) + L"\\Black Sea Studios\\Red Life"; CoTaskMemFree(p); }
    return r;
}


// ---------- theme (light / dark with smooth transition) + animated owner-drawn buttons ----------
enum { BK_PUSH, BK_ACCENT, BK_CHECK, BK_TAB };
struct Btn { int kind = 0; float hov = 0, press = 0, sel = 0; bool hot = false, down = false, checked = false; };
static std::map<HWND, Btn> g_btns;
static ULONG_PTR g_gdipTok;
static float g_t = 0, g_tTarget = 0; static bool g_timer = false, g_darkApplied = false;
static HBRUSH g_brBg = 0, g_brEdit = 0; static HWND g_btnDark;
static Btn* BtnOf(HWND h) { auto it = g_btns.find(h); return it == g_btns.end() ? nullptr : &it->second; }
static float Ease() { return g_t * g_t * (3 - 2 * g_t); }
static COLORREF Lerp(COLORREF a, COLORREF b, float e) { return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * e + 0.5f), (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * e + 0.5f), (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * e + 0.5f)); }
static COLORREF Mix(COLORREF light, COLORREF dark) { return Lerp(light, dark, Ease()); }
static COLORREF cBg() { return Mix(RGB(255, 255, 255), RGB(32, 32, 32)); }
static COLORREF cText() { return Mix(RGB(0, 0, 0), RGB(236, 236, 236)); }
static COLORREF cSub() { return Mix(RGB(96, 96, 96), RGB(165, 165, 165)); }
static COLORREF cDis() { return Mix(RGB(150, 150, 150), RGB(115, 115, 115)); }
static COLORREF cEdit() { return Mix(RGB(255, 255, 255), RGB(46, 46, 46)); }
static COLORREF cBtn() { return Mix(RGB(243, 243, 243), RGB(58, 58, 58)); }
static COLORREF cBtnHot() { return Mix(RGB(229, 241, 251), RGB(74, 74, 74)); }
static COLORREF cBtnPress() { return Mix(RGB(204, 228, 247), RGB(92, 92, 92)); }
static COLORREF cBtnBorder() { return Mix(RGB(190, 190, 190), RGB(92, 92, 92)); }
static COLORREF cAccent() { return Mix(RGB(0, 120, 215), RGB(66, 150, 235)); }
static COLORREF cAccentHot() { return Mix(RGB(0, 98, 190), RGB(96, 170, 245)); }
static COLORREF cGroup() { return Mix(RGB(214, 214, 214), RGB(72, 72, 72)); }
static void StartAnim() { if (!g_timer && g_wnd) { SetTimer(g_wnd, 1, 15, 0); g_timer = true; } }
static bool GetChk(HWND h) { Btn* b = BtnOf(h); return b && b->checked; }
static void SetChk(HWND h, bool v) { Btn* b = BtnOf(h); if (b && b->checked != v) { b->checked = v; StartAnim(); } }
static void SetChkNow(HWND h, bool v) { Btn* b = BtnOf(h); if (b) { b->checked = v; b->sel = v ? 1.f : 0.f; InvalidateRect(h, 0, FALSE); } }

static bool LoadDarkPref() { DWORD v = 0, n = sizeof v; if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Ennio\\RedLifeSaveEditor", L"Dark", RRF_RT_REG_DWORD, 0, &v, &n) == ERROR_SUCCESS) return v != 0; return false; }
static void SaveDarkPref(bool d) { DWORD v = d ? 1 : 0; RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Ennio\\RedLifeSaveEditor", L"Dark", REG_DWORD, &v, sizeof v); }

static BOOL CALLBACK ThemeEnum(HWND h, LPARAM dark) {
    wchar_t cls[40]; GetClassNameW(h, cls, 40);
    if (!wcscmp(cls, L"Edit") || !wcscmp(cls, L"ComboBox")) SetWindowTheme(h, dark ? L"DarkMode_CFD" : nullptr, nullptr);
    else if (!wcscmp(cls, L"SysListView32")) SetWindowTheme(h, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    else if (!wcscmp(cls, L"SysHeader32")) SetWindowTheme(h, dark ? L"DarkMode_ItemsView" : nullptr, nullptr);
    return TRUE;
}
static HWND g_list, g_carList, g_fluList;
static void ApplyTheme(bool force) {
    HBRUSH ob = g_brBg, oe = g_brEdit; g_brBg = CreateSolidBrush(cBg()); g_brEdit = CreateSolidBrush(cEdit()); if (ob) DeleteObject(ob); if (oe) DeleteObject(oe);
    bool dark = Ease() >= 0.5f;
    if (force || dark != g_darkApplied) { g_darkApplied = dark; BOOL v = dark; DwmSetWindowAttribute(g_wnd, 20, &v, sizeof v); EnumChildWindows(g_wnd, ThemeEnum, dark); }
    for (HWND l : { g_list, g_carList, g_fluList }) if (l) { ListView_SetBkColor(l, cEdit()); ListView_SetTextBkColor(l, cEdit()); ListView_SetTextColor(l, cText()); }
    RedrawWindow(g_wnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
static bool Step(float& v, float target, float secs) { if (v == target) return false; float d = 0.015f / secs; if (v < target) v = std::min(target, v + d); else v = std::max(target, v - d); return true; }
static void AnimTick() {
    bool more = false;
    for (auto& kv : g_btns) { Btn& b = kv.second; bool en = IsWindowEnabled(kv.first) != 0; bool ch = false;
        ch |= Step(b.hov, (b.hot && en) ? 1.f : 0.f, 0.12f); ch |= Step(b.press, (b.down && b.hot && en) ? 1.f : 0.f, 0.07f); ch |= Step(b.sel, b.checked ? 1.f : 0.f, 0.18f);
        if (ch) { more = true; InvalidateRect(kv.first, 0, FALSE); } }
    if (g_t != g_tTarget) { Step(g_t, g_tTarget, 0.30f); more = true; ApplyTheme(false); }
    if (!more) { KillTimer(g_wnd, 1); g_timer = false; }
}
static LRESULT CALLBACK BtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    Btn* b = BtnOf(h);
    switch (m) {
    case WM_MOUSEMOVE: if (b && !b->hot) { b->hot = true; TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); StartAnim(); } break;
    case WM_MOUSELEAVE: if (b) { b->hot = false; StartAnim(); } break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: if (b) { b->down = true; StartAnim(); } break;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: if (b) { b->down = false; StartAnim(); } break;
    case WM_ENABLE: StartAnim(); break;
    case WM_ERASEBKGND: return 1;
    case WM_NCDESTROY: g_btns.erase(h); break;
    }
    return DefSubclassProc(h, m, w, l);
}
static Color Cg(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }
static void RRPath(GraphicsPath& p, RectF r, float rad) { float d = rad * 2; p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90); p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90); p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90); p.CloseFigure(); }
static void DrawBtn(DRAWITEMSTRUCT* d) {
    HWND h = d->hwndItem; Btn* b = BtnOf(h); if (!b) return; RECT rc = d->rcItem; int W = rc.right - rc.left, H = rc.bottom - rc.top; if (W <= 0 || H <= 0) return;
    bool en = IsWindowEnabled(h) != 0; wchar_t txt[160]; GetWindowTextW(h, txt, 160);
    HDC mem = CreateCompatibleDC(d->hDC); HBITMAP bmp = CreateCompatibleBitmap(d->hDC, W, H); HGDIOBJ old = SelectObject(mem, bmp);
    { HBRUSH bg = CreateSolidBrush(cBg()); RECT r0 = { 0, 0, W, H }; FillRect(mem, &r0, bg); DeleteObject(bg); }
    COLORREF textc = cText();
    { Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); float rad = (float)S(4); RectF rf(0.5f, 0.5f, (REAL)W - 1, (REAL)H - 1);
      if (b->kind == BK_PUSH || b->kind == BK_ACCENT) {
          COLORREF fill, bord;
          if (b->kind == BK_ACCENT) { fill = Lerp(cAccent(), cAccentHot(), b->hov); fill = Lerp(fill, Lerp(cAccentHot(), RGB(0, 50, 110), 0.45f), b->press); bord = fill; textc = RGB(255, 255, 255); if (!en) { fill = bord = Mix(RGB(204, 204, 204), RGB(70, 70, 70)); textc = cDis(); } }
          else { fill = Lerp(cBtn(), cBtnHot(), b->hov); fill = Lerp(fill, cBtnPress(), b->press); bord = Lerp(cBtnBorder(), cAccent(), b->hov); if (!en) { fill = cBtn(); bord = cBtnBorder(); textc = cDis(); } }
          GraphicsPath p; RRPath(p, rf, rad); SolidBrush sb(Cg(fill)); g.FillPath(&sb, &p); Pen pen(Cg(bord), 1.f); g.DrawPath(&pen, &p);
      } else if (b->kind == BK_TAB) {
          COLORREF fill = Lerp(cBg(), cBtnHot(), b->hov * (1.f - b->sel * 0.7f)); GraphicsPath p; RRPath(p, rf, rad); SolidBrush sb(Cg(fill)); g.FillPath(&sb, &p);
          float uw = (REAL)(W - S(24)) * b->sel; if (uw > 0.5f) { SolidBrush ab(Cg(cAccent())); g.FillRectangle(&ab, (REAL)(W - uw) / 2.f, (REAL)(H - S(4)), uw, (REAL)S(3)); }
          textc = Lerp(cText(), cAccent(), b->sel);
      } else {
          int bs = S(18); RectF box(1.f, (REAL)(H - bs) / 2.f, (REAL)bs - 1, (REAL)bs - 1);
          COLORREF bord = Lerp(Lerp(cBtnBorder(), cAccent(), b->hov), cAccent(), b->sel); GraphicsPath p; RRPath(p, box, (float)S(4));
          SolidBrush fb(Cg(Lerp(cEdit(), cAccent(), b->sel))); g.FillPath(&fb, &p); Pen pen(Cg(bord), 1.f); g.DrawPath(&pen, &p);
          if (b->sel > 0.02f) { Pen cp(Color((BYTE)(255 * b->sel), 255, 255, 255), (REAL)S(2)); cp.SetLineJoin(LineJoinRound); cp.SetStartCap(LineCapRound); cp.SetEndCap(LineCapRound);
              float cx = box.X, cy = box.Y, sz = box.Width; PointF pts[3] = { PointF(cx + sz * 0.24f, cy + sz * 0.52f), PointF(cx + sz * 0.43f, cy + sz * 0.72f), PointF(cx + sz * 0.78f, cy + sz * 0.30f) }; g.DrawLines(&cp, pts, 3); }
      }
    }
    SelectObject(mem, g_font); SetBkMode(mem, TRANSPARENT); SetTextColor(mem, en ? textc : cDis());
    RECT tr = { 0, 0, W, H }; UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if (b->kind == BK_CHECK) { tr.left = S(18) + S(8); fmt |= DT_LEFT; } else { fmt |= DT_CENTER; if (b->press > 0.5f) OffsetRect(&tr, 0, 1); if (b->kind == BK_TAB) OffsetRect(&tr, 0, -S(1)); }
    DrawTextW(mem, txt, -1, &tr, fmt);
    BitBlt(d->hDC, rc.left, rc.top, W, H, mem, 0, 0, SRCCOPY); SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
}
static void DrawGroup(DRAWITEMSTRUCT* d) {
    HWND h = d->hwndItem; RECT rc = d->rcItem; int W = rc.right - rc.left, H = rc.bottom - rc.top; if (W <= 0 || H <= 0) return; wchar_t txt[100]; GetWindowTextW(h, txt, 100);
    HDC mem = CreateCompatibleDC(d->hDC); HBITMAP bmp = CreateCompatibleBitmap(d->hDC, W, H); HGDIOBJ old = SelectObject(mem, bmp);
    { HBRUSH bg = CreateSolidBrush(cBg()); RECT r0 = { 0, 0, W, H }; FillRect(mem, &r0, bg); DeleteObject(bg); }
    int top = S(9);
    { Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); GraphicsPath p; RRPath(p, RectF(0.5f, (REAL)top + 0.5f, (REAL)W - 1, (REAL)(H - top) - 1), (float)S(6)); Pen pen(Cg(cGroup()), 1.f); g.DrawPath(&pen, &p); }
    SelectObject(mem, g_font); SetBkMode(mem, TRANSPARENT); SIZE sz; GetTextExtentPoint32W(mem, txt, (int)wcslen(txt), &sz);
    { HBRUSH bg = CreateSolidBrush(cBg()); RECT gap = { S(10), 0, S(10) + sz.cx + S(8), top * 2 }; FillRect(mem, &gap, bg); DeleteObject(bg); }
    SetTextColor(mem, cText()); RECT tr = { S(14), 0, W, top * 2 }; DrawTextW(mem, txt, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    BitBlt(d->hDC, rc.left, rc.top, W, H, mem, 0, 0, SRCCOPY); SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
}

// ---------- quick page ----------
static std::wstring QShow(const QCtl& q) {
    if (q.leaf < 0) return L"";
    std::string d = g_m.Display(q.leaf);
    if (q.mode == 2) { double v = atof(d.c_str()) / 3600.0; char b[40]; snprintf(b, sizeof b, "%.2f", v); return U8W(b); }
    return U8W(d);
}
static void QRefresh() {
    for (auto& q : g_q) {
        if (!q.ctl) continue;
        if (q.leaf < 0) { SetWindowTextW(q.ctl, L""); if (q.mode != 3) EnableWindow(q.ctl, FALSE); continue; }
        if (q.mode == 3) { q.shown = QShow(q); SetChkNow(q.ctl, q.shown == L"true"); }
        else { q.shown = QShow(q); SetWindowTextW(q.ctl, q.shown.c_str()); EnableWindow(q.ctl, TRUE); }
    }
}
// push edited quick controls into the model; false = invalid input (already reported)
static bool QCollect() {
    if (!g_loaded) return true;
    for (auto& q : g_q) {
        if (!q.ctl || q.leaf < 0) continue;
        std::wstring now;
        if (q.mode == 3) now = GetChk(q.ctl) ? L"true" : L"false"; else now = GetText(q.ctl);
        if (now == q.shown) continue;
        std::string txt = W8(now), msg;
        if (q.mode == 2) { double h = atof(txt.c_str()); if (h < 0 || h > 24) { Msg(L"Time of day must be between 0 and 24 hours.", MB_ICONWARNING); SetFocus(q.ctl); return false; } char b[40]; snprintf(b, sizeof b, "%.1f", h * 3600.0); txt = b; }
        if (!g_m.SetEdit(q.leaf, txt, msg)) { Msg(U8W(g_m.Name(q.leaf)) + L": " + U8W(msg), MB_ICONWARNING); SetFocus(q.ctl); return false; }
        if (q.leaf2 >= 0) g_m.SetEdit(q.leaf2, txt, msg);
        q.shown = now;
    }
    return true;
}
static void QBind() {
    int fixed = 0;
    for (int i = 0; i < kNumDefs; i++, fixed++) { g_q[fixed].leaf = g_loaded ? g_m.Find(kDefs[i].key) : -1; g_q[fixed].leaf2 = (g_loaded && kDefs[i].key2) ? g_m.Find(kDefs[i].key2) : -1; }
    // keys
    int k = 0;
    if (g_loaded) for (size_t i = 0; i < g_m.leaves.size() && k < MAXKEYS; i++) { if (g_m.leaves[i].kind != 'b') continue; std::string n = g_m.Name((int)i); if (n.rfind("PlayerKey_", 0) == 0) { QCtl& q = g_q[g_keyBase + k]; q.leaf = (int)i; SetWindowTextW(q.ctl, (L"Key: " + U8W(n.substr(10))).c_str()); k++; } }
    for (; k < MAXKEYS; k++) g_q[g_keyBase + k].leaf = -1;
    // fuel
    int f = 0;
    if (g_loaded) for (size_t i = 0; i < g_m.leaves.size() && f < MAXFUEL; i++) {
        if (g_m.leaves[i].kind != 'n') continue; std::string n = g_m.Name((int)i); const char* suf = ":VehicleController_fuel";
        if (n.size() > strlen(suf) && n.compare(n.size() - strlen(suf), strlen(suf), suf) == 0) {
            size_t a = n.find("VEHICLES["); std::string nm = n; if (a != std::string::npos) { a = n.find(']', a); size_t b = n.find('[', a + 1); if (a != std::string::npos && b != std::string::npos) nm = n.substr(a + 2, b - a - 2); }
            QCtl& q = g_q[g_fuelBase + f]; q.leaf = (int)i; SetWindowTextW(q.label, U8W(nm).c_str()); f++; }
    }
    for (; f < MAXFUEL; f++) { g_q[g_fuelBase + f].leaf = -1; SetWindowTextW(g_q[g_fuelBase + f].label, L""); }
    QRefresh();
}


// ---------- car report page ----------
struct PartRow { std::string key, disp; std::vector<int> bolts; int active = -1; double cond = -1; int maxStage = 5; bool installed = true; };
struct CarGrp { std::string label, prefix; int condLeaf = -1; std::string base; };
static std::vector<CarGrp> g_cars; static std::vector<PartRow> g_parts; static int g_carSel = 0, g_partSel = -1;
static HWND g_carCombo, g_carGrp[4], g_ovLbl[7], g_ovVal[7], g_vehLbl[4], g_vehEd[4], g_btnFix, g_btnLoosen, g_btnRepair, g_selName, g_selBoltsLbl, g_selBolts, g_selCondLbl, g_selCond, g_selApply, g_carNote;
static int g_vehLeaf[4] = { -1, -1, -1, -1 }; static std::wstring g_vehShown[4];
static std::wstring g_ccell;

static std::string Lower(std::string x) { for (auto& c : x) c = (char)tolower((unsigned char)c); return x; }
static bool StartsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
static bool EndsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
static int MaxStageFor(const std::string& key, const std::vector<int>& vals) {
    if (key.find("HeadGasket") != std::string::npos || key.find("FanBelt") != std::string::npos || key.find("ClutchDisc") != std::string::npos || key.find("RearSpring") != std::string::npos) return 20;
    for (int v : vals) if (v > 5) return 20; return 5;
}
// condition_data string helpers: "vc3|e=..|g=..|r=..|t=|p=saved:NAME:Attachable=0.99;..."
static std::map<std::string, double> CondMap(const std::string& s) {
    std::map<std::string, double> m; size_t pos = 0; const std::string tag = "saved:", mid = ":Attachable=";
    while ((pos = s.find(tag, pos)) != std::string::npos) {
        size_t a = pos + tag.size(), b = s.find(':', a); if (b == std::string::npos) break;
        if (s.compare(b, mid.size(), mid) == 0) { size_t v = b + mid.size(); if (v < s.size() && (isdigit((unsigned char)s[v]) || s[v] == '-')) m[s.substr(a, b - a)] = atof(s.c_str() + v); }
        pos = b;
    }
    return m;
}
static bool NumEnd(char c) { return isdigit((unsigned char)c) || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E'; }
static bool SetCondIn(std::string& s, const std::string& name, double val) {
    std::string tag = "saved:" + name + ":Attachable="; size_t p = s.find(tag); if (p == std::string::npos) return false;
    size_t v = p + tag.size(); if (v >= s.size() || !(isdigit((unsigned char)s[v]) || s[v] == '-')) return false; size_t e = v; while (e < s.size() && NumEnd(s[e])) e++;
    char b[40]; snprintf(b, sizeof b, "%.9g", val); s.replace(v, e - v, b); return true;
}
static bool SetHeadIn(std::string& s, const char* field, double val) { // "|e=0.89"
    std::string tag = std::string("|") + field + "="; size_t p = s.find(tag); if (p == std::string::npos) return false; size_t v = p + tag.size(), e = v; while (e < s.size() && NumEnd(s[e])) e++;
    char b[40]; snprintf(b, sizeof b, "%.9g", val); s.replace(v, e - v, b); return true;
}
static void CarInit() {
    g_cars.clear(); g_parts.clear(); g_partSel = -1; g_carSel = 0;
    if (g_loaded) for (const char* pf : { "Kopek", "RIVA" }) {
        std::string p1 = Lower(pf) + "_", p2 = Lower(pf) + ":"; bool any = false;
        for (size_t i = 0; i < g_m.leaves.size() && !any; i++) { if (g_m.leaves[i].kind != 'b') continue; std::string n = Lower(g_m.Name((int)i)); if (EndsWith(n, "_active") && (StartsWith(n, p1) || StartsWith(n, p2))) any = true; }
        if (!any) continue;
        CarGrp c; c.label = pf; c.prefix = Lower(pf); std::string up = pf; for (auto& ch : up) ch = (char)toupper((unsigned char)ch);
        for (size_t i = 0; i < g_m.leaves.size(); i++) { std::string n = g_m.Name((int)i); if (EndsWith(n, ":VehicleController:condition_data") && n.find("/" + up) != std::string::npos && StartsWith(n, "Assets/")) { c.condLeaf = (int)i; c.base = n.substr(0, n.size() - std::string(":VehicleController:condition_data").size()); break; } }
        g_cars.push_back(c);
    }
    SendMessageW(g_carCombo, CB_RESETCONTENT, 0, 0);
    for (auto& c : g_cars) SendMessageW(g_carCombo, CB_ADDSTRING, 0, (LPARAM)U8W(c.label + (c.condLeaf >= 0 ? "" : "  (no wear data)")).c_str());
    if (!g_cars.empty()) SendMessageW(g_carCombo, CB_SETCURSEL, 0, 0);
}
static void CarBuild() {
    g_parts.clear(); if (!g_loaded || g_cars.empty()) return; const CarGrp& c = g_cars[g_carSel];
    std::string p1 = c.prefix + "_", p2 = c.prefix + ":";
    std::map<std::string, double> cm; if (c.condLeaf >= 0) cm = CondMap(g_m.Display(c.condLeaf));
    std::map<std::string, PartRow> rows;
    for (size_t i = 0; i < g_m.leaves.size(); i++) {
        if (g_m.leaves[i].kind != 'b') continue; std::string n = g_m.Name((int)i); if (!EndsWith(n, "_active")) continue; std::string ln = Lower(n);
        if (!(StartsWith(ln, p1) || StartsWith(ln, p2))) continue;
        PartRow r; r.key = n.substr(0, n.size() - 7); r.active = (int)i; r.installed = g_m.Display((int)i) == "true"; rows[r.key] = r;
    }
    for (auto& kv : cm) { if (!rows.count(kv.first)) { PartRow r; r.key = kv.first; r.installed = true; rows[kv.first] = r; } }
    double cx = 0, cy = 0, cz = 0; bool haveCar = false;
    if (!c.base.empty()) { int ix = g_m.Find("world_" + c.base + ":VehicleController_position.x"), iy = g_m.Find("world_" + c.base + ":VehicleController_position.y"), iz = g_m.Find("world_" + c.base + ":VehicleController_position.z");
        if (ix >= 0 && iy >= 0 && iz >= 0) { cx = atof(g_m.Display(ix).c_str()); cy = atof(g_m.Display(iy).c_str()); cz = atof(g_m.Display(iz).c_str()); haveCar = true; } }
    for (auto& kv : rows) {
        PartRow r = kv.second; std::vector<int> vals;
        if (r.active < 0) { int ai = g_m.Find(r.key + "_active"); if (ai >= 0) { r.active = ai; r.installed = g_m.Display(ai) == "true"; } }
        for (int b = 0;; b++) { int li = g_m.Find(r.key + "_boltStages[" + std::to_string(b) + "]"); if (li < 0) break; r.bolts.push_back(li); vals.push_back(atoi(g_m.Display(li).c_str())); }
        // "installed" = exists on the car: a part whose bolts are all out (or that lies far from the car) is loose in the world
        if (r.installed) {
            if (!vals.empty()) { bool any = false; for (int v : vals) if (v > 0) any = true; if (!any) r.installed = false; }
            else if (haveCar) { int px = g_m.Find(r.key + "_pos.x"), py = g_m.Find(r.key + "_pos.y"), pz = g_m.Find(r.key + "_pos.z");
                if (px >= 0 && py >= 0 && pz >= 0) { double dx = atof(g_m.Display(px).c_str()) - cx, dy = atof(g_m.Display(py).c_str()) - cy, dz = atof(g_m.Display(pz).c_str()) - cz; if (dx * dx + dy * dy + dz * dz > 4.5 * 4.5) r.installed = false; } }
        }
        r.maxStage = MaxStageFor(r.key, vals); auto it = cm.find(r.key); if (it != cm.end()) r.cond = it->second;
        std::string d = r.key; size_t k = Lower(d).find(c.prefix); if (k == 0 && d.size() > c.prefix.size() + 1) d = d.substr(c.prefix.size() + 1);
        for (auto& ch : d) if (ch == '_') ch = ' '; r.disp = d; g_parts.push_back(r);
    }
    std::sort(g_parts.begin(), g_parts.end(), [](const PartRow& a, const PartRow& b) { return Lower(a.disp) < Lower(b.disp); });
}
static int PartLoose(const PartRow& p) { int n = 0; if (!p.installed) return 0; for (int li : p.bolts) if (atoi(g_m.Display(li).c_str()) < p.maxStage) n++; return n; }
static int PartTight(const PartRow& p) { return (int)p.bolts.size() - PartLoose(p); }
static void CarVehicleBind() {
    for (int i = 0; i < 4; i++) { g_vehLeaf[i] = -1; g_vehShown[i].clear(); }
    if (g_loaded && !g_cars.empty() && !g_cars[g_carSel].base.empty()) {
        const std::string& b = g_cars[g_carSel].base;
        g_vehLeaf[0] = g_m.Find("world_" + b + ":VehicleController_fuel"); g_vehLeaf[1] = g_m.Find(b + ":VehicleController:odometer_km");
        g_vehLeaf[2] = g_m.Find("world_" + b + ":PartsManager_pistons"); g_vehLeaf[3] = g_m.Find("world_" + b + ":PartsManager_gasket");
    }
    for (int i = 0; i < 4; i++) { bool ok = g_vehLeaf[i] >= 0; g_vehShown[i] = ok ? U8W(g_m.Display(g_vehLeaf[i])) : L""; SetWindowTextW(g_vehEd[i], g_vehShown[i].c_str()); EnableWindow(g_vehEd[i], ok); }
}
static void CarShowSel() {
    bool ok = g_partSel >= 0 && g_partSel < (int)g_parts.size();
    if (!ok) { SetWindowTextW(g_selName, L"(select a part in the list)"); SetWindowTextW(g_selBolts, L""); SetWindowTextW(g_selCond, L""); EnableWindow(g_selBolts, FALSE); EnableWindow(g_selCond, FALSE); EnableWindow(g_selApply, FALSE); return; }
    const PartRow& p = g_parts[g_partSel]; SetWindowTextW(g_selName, U8W(p.disp + (p.installed ? "" : "   (not installed)")).c_str());
    std::string b; for (size_t i = 0; i < p.bolts.size(); i++) { if (i) b += ", "; b += g_m.Display(p.bolts[i]); }
    wchar_t lbl[64]; swprintf(lbl, 64, L"Bolt stages (0 to %d)", p.maxStage); SetWindowTextW(g_selBoltsLbl, lbl);
    SetWindowTextW(g_selBolts, U8W(b).c_str()); EnableWindow(g_selBolts, !p.bolts.empty());
    char c[32] = ""; if (p.cond >= 0) snprintf(c, sizeof c, "%.1f", p.cond * 100.0); SetWindowTextW(g_selCond, U8W(c).c_str()); EnableWindow(g_selCond, p.cond >= 0);
    EnableWindow(g_selApply, !p.bolts.empty() || p.cond >= 0);
}
static void CarFill() {
    ListView_DeleteAllItems(g_carList);
    int total = 0, fast = 0, loose = 0, inst = 0, loosep = 0, worn = 0;
    for (size_t i = 0; i < g_parts.size(); i++) {
        const PartRow& p = g_parts[i]; int lo = PartLoose(p); total += (int)p.bolts.size(); if (p.installed) { inst++; loose += lo; fast += (int)p.bolts.size() - lo; if (lo) loosep++; if (p.cond >= 0 && p.cond < 0.5) worn++; }
        wchar_t b[32] = L"-"; if (!p.bolts.empty() && p.installed) swprintf(b, 32, L"%d / %d", PartTight(p), (int)p.bolts.size());
        wchar_t cd[32] = L"-"; if (p.cond >= 0) swprintf(cd, 32, L"%.1f%%", p.cond * 100.0);
        const wchar_t* st = !p.installed ? L"Removed" : lo ? L"Loose" : (p.cond >= 0 && p.cond < 0.5) ? L"Worn" : L"OK";
        std::wstring name = U8W(p.disp); LVITEMW it = {}; it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = (int)i; it.pszText = (LPWSTR)name.c_str(); it.lParam = (LPARAM)i; int r = ListView_InsertItem(g_carList, &it);
        ListView_SetItemText(g_carList, r, 1, b); ListView_SetItemText(g_carList, r, 2, cd); ListView_SetItemText(g_carList, r, 3, (LPWSTR)(p.installed ? L"✓" : L"-")); ListView_SetItemText(g_carList, r, 4, (LPWSTR)st);
    }
    wchar_t v[32]; int vals[7] = { total, fast, loose, 0, inst, loosep, worn };
    int removedBolts = total - fast - loose; vals[3] = removedBolts;
    for (int i = 0; i < 7; i++) { if (i == 4) swprintf(v, 32, L"%d / %d", inst, (int)g_parts.size()); else swprintf(v, 32, L"%d", vals[i]); SetWindowTextW(g_ovVal[i], v); }
    CarVehicleBind();
    if (g_partSel >= (int)g_parts.size()) g_partSel = -1;
    if (g_partSel >= 0) { ListView_SetItemState(g_carList, g_partSel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); ListView_EnsureVisible(g_carList, g_partSel, FALSE); }
    CarShowSel();
}
static void CarRefresh() { CarBuild(); CarFill(); UpdateTitle(); UpdateStatus(); }
static bool CarCollect() {
    if (!g_loaded) return true;
    for (int i = 0; i < 4; i++) {
        if (g_vehLeaf[i] < 0) continue; std::wstring now = GetText(g_vehEd[i]); if (now == g_vehShown[i]) continue; std::string msg, t = W8(now);
        if (!g_m.SetEdit(g_vehLeaf[i], t, msg)) { Msg(U8W(g_m.Name(g_vehLeaf[i])) + L": " + U8W(msg), MB_ICONWARNING); SetFocus(g_vehEd[i]); return false; }
        if ((i == 2 || i == 3) && !g_cars.empty() && g_cars[g_carSel].condLeaf >= 0) { std::string cs = g_m.Display(g_cars[g_carSel].condLeaf); if (SetHeadIn(cs, i == 2 ? "e" : "g", atof(t.c_str()))) g_m.SetEdit(g_cars[g_carSel].condLeaf, cs, msg); }
        g_vehShown[i] = now;
    }
    return true;
}
static void CarFixBolts(bool loosen) {
    if (!g_loaded || g_cars.empty()) return; int n = 0; std::string msg;
    if (loosen && MessageBoxW(g_wnd, L"Loosen every bolt on every installed part? The car will fall apart until you tighten them again (or press Fix loose bolts).", APP_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    for (auto& p : g_parts) { if (!p.installed) continue; for (int li : p.bolts) { int cur = atoi(g_m.Display(li).c_str()); int want = loosen ? 0 : p.maxStage; if (cur != want && (loosen || cur < p.maxStage)) { if (g_m.SetEdit(li, std::to_string(want), msg)) n++; } } }
    CarRefresh(); wchar_t b[100]; swprintf(b, 100, L"%d bolt%ls %ls", n, n == 1 ? L"" : L"s", loosen ? L"loosened" : L"tightened"); SetStatus(b);
}
static void CarRepairAll() {
    if (!g_loaded || g_cars.empty()) return; const CarGrp& c = g_cars[g_carSel]; if (c.condLeaf < 0) { Msg(L"This car has no wear data in the save."); return; }
    std::string cs = g_m.Display(c.condLeaf), msg; int n = 0; size_t pos = 0; const std::string tag = ":Attachable=";
    std::string out; // set every "saved:X:Attachable=<number>" to 1
    while (true) { size_t p = cs.find(tag, pos); if (p == std::string::npos) { out += cs.substr(pos); break; } size_t v = p + tag.size(); out += cs.substr(pos, v - pos); size_t e = v;
        if (v < cs.size() && (isdigit((unsigned char)cs[v]) || cs[v] == '-')) { while (e < cs.size() && NumEnd(cs[e])) e++; out += "1"; n++; } pos = e; }
    cs = out; SetHeadIn(cs, "e", 1); SetHeadIn(cs, "g", 1); SetHeadIn(cs, "r", 1);
    g_m.SetEdit(c.condLeaf, cs, msg); for (int i : { 2, 3 }) if (g_vehLeaf[i] >= 0) g_m.SetEdit(g_vehLeaf[i], "1", msg);
    CarRefresh(); wchar_t b[100]; swprintf(b, 100, L"%d parts repaired to 100%%", n); SetStatus(b);
}
static void CarApplySel() {
    if (g_partSel < 0 || g_partSel >= (int)g_parts.size()) return; PartRow& p = g_parts[g_partSel]; std::string msg;
    if (!p.bolts.empty()) {
        std::string t = W8(GetText(g_selBolts)); std::vector<int> v; size_t a = 0;
        while (a <= t.size()) { size_t b = t.find(',', a); if (b == std::string::npos) b = t.size(); std::string tok = t.substr(a, b - a); size_t x = tok.find_first_not_of(' '); size_t y = tok.find_last_not_of(' '); if (x == std::string::npos) { Msg(L"Enter one number per bolt, separated by commas.", MB_ICONWARNING); return; } tok = tok.substr(x, y - x + 1);
            char* e; long n = strtol(tok.c_str(), &e, 10); if (*e || n < 0 || n > p.maxStage) { Msg(L"Bolt stages must be whole numbers from 0 to " + std::to_wstring(p.maxStage) + L".", MB_ICONWARNING); return; } v.push_back((int)n); a = b + 1; }
        if (v.size() != p.bolts.size()) { Msg(L"This part has " + std::to_wstring(p.bolts.size()) + L" bolt(s). Enter that many numbers.", MB_ICONWARNING); return; }
        for (size_t i = 0; i < v.size(); i++) g_m.SetEdit(p.bolts[i], std::to_string(v[i]), msg);
    }
    if (p.cond >= 0 && g_cars[g_carSel].condLeaf >= 0) {
        std::string t = W8(GetText(g_selCond)); for (auto& ch : t) if (ch == ',') ch = '.'; char* e; double pc = strtod(t.c_str(), &e);
        if (t.empty() || *e || pc < 0 || pc > 100) { Msg(L"Condition must be a percent from 0 to 100.", MB_ICONWARNING); return; }
        std::string cs = g_m.Display(g_cars[g_carSel].condLeaf); if (SetCondIn(cs, p.key, pc / 100.0)) g_m.SetEdit(g_cars[g_carSel].condLeaf, cs, msg);
    }
    int keep = g_partSel; CarRefresh(); g_partSel = keep; CarFill(); }

// ---------- fluids & leaks page ----------
struct FRow { std::wstring name, info, status; int leaf = -1, kind = 9; /*0 percent, 1 number, 2 whole number, 3 true/false, 9 info only*/ int sev = 0; /*0 ok 1 warn 2 bad*/ std::string fillTo, fixTo; };
static std::vector<FRow> g_fl; static int g_flSel = -1;
static HWND g_fluGrp[2], g_fluCarLbl, g_fluName, g_fluValLbl, g_fluVal, g_fluApply, g_btnFill, g_btnFixLeaks, g_fluNote;
static const char* kLeakParts[] = { "OilPan", "OilPump", "RockerCover", "WaterPump", "Radiator", "UpperHose", "LowerHose", "Thermostat", "HeadGasket", "FuelTank", "FuelPump", "Carburettor" };

static int FindSuffix(const std::string& suf) { for (size_t i = 0; i < g_m.leaves.size(); i++) if (EndsWith(g_m.Name((int)i), suf)) return (int)i; return -1; }
static std::wstring FluText(const FRow& r) {
    if (r.kind == 9) return r.info; if (r.leaf < 0) return L"";
    std::string d = g_m.Display(r.leaf); if (r.kind == 0) { wchar_t b[32]; swprintf(b, 32, L"%.1f%%", atof(d.c_str()) * 100.0); return b; } return U8W(d);
}
static void FluBuild() {
    g_fl.clear(); if (!g_loaded || g_cars.empty()) return; CarBuild();
    const CarGrp& c = g_cars[g_carSel]; bool kop = c.prefix == "kopek";
    auto level = [&](const wchar_t* n, int leaf, bool purity) { if (leaf < 0) return; double v = atof(g_m.Display(leaf).c_str()); FRow r; r.name = n; r.leaf = leaf; r.kind = 0; r.fillTo = "1";
        if (!purity && v < 0.25) { r.status = L"Low"; r.sev = 1; } if (purity && v < 0.5) { r.status = L"Dirty"; r.sev = 1; } g_fl.push_back(r); };
    auto plain = [&](const wchar_t* n, int leaf, int kind) { if (leaf < 0) return; FRow r; r.name = n; r.leaf = leaf; r.kind = kind; g_fl.push_back(r); };
    if (kop) {
        level(L"Engine oil level", FindSuffix(":OilPan_level"), false); level(L"Engine oil purity", FindSuffix(":OilPan_purity"), true);
        level(L"Coolant level", FindSuffix(":Coolant_level"), false); level(L"Coolant purity", FindSuffix(":Coolant_purity"), true);
        level(L"Clutch fluid level", g_m.Find("kopek/clutchReservoir/level"), false);
    }
    if (!c.base.empty()) {
        plain(L"Fuel (litres)", g_m.Find("world_" + c.base + ":VehicleController_fuel"), 1);
        int fw = g_m.Find("world_" + c.base + ":VehicleController_fuelWrong"); if (fw >= 0) { plain(L"Wrong fuel in tank (litres)", fw, 1); FRow& r = g_fl.back(); r.fillTo = "0"; if (atof(g_m.Display(fw).c_str()) > 0) { r.status = L"Contaminated"; r.sev = 2; } }
        plain(L"Engine temperature (C)", g_m.Find("world_" + c.base + ":EngineTemperature_temperature"), 1);
        plain(L"Fuel filler cap", g_m.Find(c.base + ":VehicleController:fuelfiller_cap"), 2);
    }
    if (kop) {
        plain(L"Brake reservoir cap", g_m.Find("kopek/brakeReservoir/cap"), 2); plain(L"Coolant tank cap", g_m.Find("kopek/coolantTank/cap"), 2); plain(L"Clutch reservoir cap", g_m.Find("kopek/clutchReservoir/cap"), 2);
        plain(L"Oil filter turns", g_m.Find("Kopek_OilFilter_filterTurns"), 2);
        plain(L"Oil container (garage storage)", g_m.Find("storage_oil_containerLevel"), 0); plain(L"Coolant container (garage storage)", g_m.Find("storage_tosol_containerLevel"), 0);
        for (size_t i = 0; i < g_m.leaves.size(); i++) {
            std::string n = g_m.Name((int)i); if (!StartsWith(n, "world_Kopek_Wheel") || !EndsWith(n, ":TyreController_leak")) continue;
            std::string id = n.substr(6, n.size() - 6 - 20); std::wstring w = U8W(id); for (auto& ch : w) if (ch == L'_') ch = L' '; std::string base = n.substr(0, n.size() - 4);
            FRow r; r.name = L"Tyre leak - " + w; r.leaf = (int)i; r.kind = 1; r.fixTo = "0"; if (atof(g_m.Display((int)i).c_str()) > 0) { r.status = L"Leaking"; r.sev = 2; } g_fl.push_back(r);
            plain((L"Tyre pressure - " + w).c_str(), g_m.Find(base + "pressure"), 1);
            int ru = g_m.Find(base + "ruined"); if (ru >= 0) { FRow q; q.name = L"Tyre ruined - " + w; q.leaf = ru; q.kind = 3; q.fixTo = "false"; if (g_m.Display(ru) == "true") { q.status = L"Ruined"; q.sev = 2; } g_fl.push_back(q); }
        }
        for (const char* part : kLeakParts) {
            const PartRow* p = nullptr; for (auto& x : g_parts) if (x.key == c.label + "_" + part) { p = &x; break; } if (!p) continue;
            FRow r; r.name = std::wstring(L"Leak source - ") + U8W(part); wchar_t b[64] = L"";
            if (!p->installed) { r.info = L"removed"; r.status = L"Not installed"; }
            else { int lo = PartLoose(*p); if (!p->bolts.empty()) swprintf(b, 64, L"%d / %d bolts tight", PartTight(*p), (int)p->bolts.size()); r.info = b;
                if (p->cond >= 0) { wchar_t cd[32]; swprintf(cd, 32, L"%ls%.0f%% condition", r.info.empty() ? L"" : L", ", p->cond * 100.0); r.info += cd; }
                if (lo) { r.status = L"May leak (loose bolts)"; r.sev = 2; } else if (p->cond >= 0 && p->cond < 0.5) { r.status = L"Worn"; r.sev = 1; } else r.status = L"OK"; }
            g_fl.push_back(r);
        }
    }
}
static void FluShowSel() {
    bool ok = g_flSel >= 0 && g_flSel < (int)g_fl.size(); bool ed = ok && g_fl[g_flSel].kind != 9 && g_fl[g_flSel].leaf >= 0;
    SetWindowTextW(g_fluName, ok ? g_fl[g_flSel].name.c_str() : L"(select an item in the list)");
    if (ed) { const FRow& r = g_fl[g_flSel]; std::wstring v; if (r.kind == 0) { wchar_t b[32]; swprintf(b, 32, L"%.2f", atof(g_m.Display(r.leaf).c_str()) * 100.0); v = b; } else v = U8W(g_m.Display(r.leaf));
        SetWindowTextW(g_fluVal, v.c_str()); SetWindowTextW(g_fluValLbl, r.kind == 0 ? L"Value (0 to 100 %)" : r.kind == 2 ? L"Value (whole number)" : r.kind == 3 ? L"Value (true / false)" : L"Value"); }
    else { SetWindowTextW(g_fluVal, L""); SetWindowTextW(g_fluValLbl, ok ? L"(calculated, edit the bolts on Car report)" : L"Value"); }
    EnableWindow(g_fluVal, ed); EnableWindow(g_fluApply, ed);
}
static void FluFill() {
    ListView_DeleteAllItems(g_fluList);
    wchar_t cl[160]; swprintf(cl, 160, L"Car: %ls   (switch car on the Car report tab)", g_cars.empty() ? L"-" : U8W(g_cars[g_carSel].label).c_str()); SetWindowTextW(g_fluCarLbl, cl);
    for (size_t i = 0; i < g_fl.size(); i++) { LVITEMW it = {}; it.mask = LVIF_TEXT; it.iItem = (int)i; it.pszText = (LPWSTR)g_fl[i].name.c_str(); int r = ListView_InsertItem(g_fluList, &it);
        std::wstring v = FluText(g_fl[i]); ListView_SetItemText(g_fluList, r, 1, (LPWSTR)v.c_str()); ListView_SetItemText(g_fluList, r, 2, (LPWSTR)g_fl[i].status.c_str()); }
    if (g_flSel >= (int)g_fl.size()) g_flSel = -1;
    if (g_flSel >= 0) { ListView_SetItemState(g_fluList, g_flSel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); ListView_EnsureVisible(g_fluList, g_flSel, FALSE); }
    FluShowSel(); EnableWindow(g_btnFill, g_loaded && !g_fl.empty()); EnableWindow(g_btnFixLeaks, g_loaded && !g_fl.empty());
}
static void FluRefresh() { FluBuild(); FluFill(); UpdateTitle(); UpdateStatus(); }
static void FluApply() {
    if (g_flSel < 0 || g_flSel >= (int)g_fl.size() || g_fl[g_flSel].leaf < 0 || g_fl[g_flSel].kind == 9) return; FRow& r = g_fl[g_flSel];
    std::string t = W8(GetText(g_fluVal)); for (auto& ch : t) if (ch == ',') ch = '.'; size_t a = t.find_first_not_of(' '), b = t.find_last_not_of(' '); t = a == std::string::npos ? "" : t.substr(a, b - a + 1);
    std::string out, msg;
    if (r.kind == 0) { char* e; double p = strtod(t.c_str(), &e); if (t.empty() || *e || p < 0 || p > 100) { Msg(L"Enter a percent from 0 to 100.", MB_ICONWARNING); return; } char bf[40]; snprintf(bf, sizeof bf, "%.9g", p / 100.0); out = bf; }
    else if (r.kind == 3) { std::string l = Lower(t); if (l == "true" || l == "1" || l == "yes") out = "true"; else if (l == "false" || l == "0" || l == "no") out = "false"; else { Msg(L"Enter true or false.", MB_ICONWARNING); return; } }
    else out = t;
    if (!g_m.SetEdit(r.leaf, out, msg)) { Msg(U8W(msg), MB_ICONWARNING); return; }
    int keep = g_flSel; FluRefresh(); g_flSel = keep; FluFill();
}
static void FluFillAll() {
    if (!g_loaded) return; std::string msg; int n = 0; for (auto& r : g_fl) if (!r.fillTo.empty() && r.leaf >= 0 && g_m.Display(r.leaf) != r.fillTo && g_m.SetEdit(r.leaf, r.fillTo, msg)) n++;
    int keep = g_flSel; FluRefresh(); g_flSel = keep; FluFill(); wchar_t b[100]; swprintf(b, 100, L"%d fluid value%ls refilled", n, n == 1 ? L"" : L"s"); SetStatus(b);
}
static void FluFixLeaks() {
    if (!g_loaded || g_cars.empty()) return; const CarGrp& c = g_cars[g_carSel]; std::string msg; int bolts = 0, conds = 0, tyres = 0;
    std::string cs = c.condLeaf >= 0 ? g_m.Display(c.condLeaf) : ""; bool csChanged = false;
    for (const char* part : kLeakParts) { const PartRow* p = nullptr; for (auto& x : g_parts) if (x.key == c.label + "_" + part) { p = &x; break; } if (!p || !p->installed) continue;
        for (int li : p->bolts) if (atoi(g_m.Display(li).c_str()) < p->maxStage && g_m.SetEdit(li, std::to_string(p->maxStage), msg)) bolts++;
        if (p->cond >= 0 && p->cond < 1 && !cs.empty() && SetCondIn(cs, p->key, 1.0)) { conds++; csChanged = true;
            if (!strcmp(part, "HeadGasket")) { SetHeadIn(cs, "g", 1); int gi = g_m.Find("world_" + c.base + ":PartsManager_gasket"); if (gi >= 0) g_m.SetEdit(gi, "1", msg); } } }
    if (csChanged) g_m.SetEdit(c.condLeaf, cs, msg);
    for (auto& r : g_fl) if (!r.fixTo.empty() && r.sev == 2 && r.leaf >= 0 && g_m.SetEdit(r.leaf, r.fixTo, msg)) tyres++;
    int keep = g_flSel; FluRefresh(); g_flSel = keep; FluFill(); wchar_t b[140]; swprintf(b, 140, L"Leaks fixed: %d bolts tightened, %d parts repaired, %d tyre values cleared", bolts, conds, tyres); SetStatus(b);
}

// ---------- list page ----------
static void Refilter() {
    g_view.clear(); if (!g_loaded) { ListView_SetItemCountEx(g_list, 0, 0); return; }
    std::string needle = W8(GetText(g_search)); for (auto& c : needle) c = (char)tolower((unsigned char)c);
    bool mod = GetChk(g_modonly);
    for (size_t i = 0; i < g_m.leaves.size(); i++) {
        if (mod && !g_m.Modified((int)i)) continue;
        if (!needle.empty()) {
            const Leaf& L = g_m.leaves[i];
            if (g_lower.compare(L.nameOff, L.nameLen, needle) == 0 || g_lower.substr(L.nameOff, L.nameLen).find(needle) != std::string::npos) {} else {
                std::string t = g_m.TypeOf((int)i); for (auto& c : t) c = (char)tolower((unsigned char)c);
                if (t.find(needle) == std::string::npos) continue;
            }
        }
        g_view.push_back((int)i);
    }
    ListView_SetItemCountEx(g_list, (int)g_view.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
    InvalidateRect(g_list, 0, FALSE);
}
static void ShowSelection() {
    if (g_sel < 0 || g_sel >= (int)g_m.leaves.size()) { SetWindowTextW(g_selkey, L"(select a value in the list)"); SetWindowTextW(g_typeLbl, L""); SetWindowTextW(g_value, L""); EnableWindow(g_value, FALSE); EnableWindow(g_apply, FALSE); EnableWindow(g_revert, FALSE); return; }
    const Leaf& L = g_m.leaves[g_sel]; bool ro = (L.flags & 1) != 0;
    SetWindowTextW(g_selkey, U8W(g_m.Name(g_sel)).c_str());
    std::wstring t = U8W(g_m.TypeOf(g_sel)); if (ro) t += L"   (read only)"; SetWindowTextW(g_typeLbl, t.c_str());
    std::wstring v = ro && L.kind == 's' ? L"(binary data)" : U8W(g_m.Display(g_sel)); SetWindowTextW(g_value, v.c_str());
    EnableWindow(g_value, !ro); EnableWindow(g_apply, !ro); EnableWindow(g_revert, g_m.Modified(g_sel));
}
static void ApplySelected() {
    if (g_sel < 0) return; std::string msg; std::string txt = W8(GetText(g_value));
    if (!g_m.SetEdit(g_sel, txt, msg)) { Msg(U8W(msg), MB_ICONWARNING); return; }
    std::string n = g_m.Name(g_sel);
    int o = n == "PlayerMoney" ? g_m.Find("PlayerMoneyExact") : n == "PlayerMoneyExact" ? g_m.Find("PlayerMoney") : -1; if (o >= 0) g_m.SetEdit(o, txt, msg);
    InvalidateRect(g_list, 0, FALSE); ShowSelection(); UpdateTitle(); UpdateStatus();
}

// ---------- load / save ----------
static bool LoadFile(const std::wstring& path) {
    std::vector<BYTE> raw; if (!ReadFileBytes(path, raw)) { Msg(L"Couldn't read that file.", MB_ICONERROR); return false; }
    std::string plain; if (!SaveDecrypt(raw, plain) || plain.empty()) { Msg(L"That isn't a Red Life save file (or it's damaged). Pick SaveFile.es3.", MB_ICONERROR); return false; }
    // PKCS7 padding already removed by CNG
    Model m; m.text = plain; if (!m.Parse()) { Msg(L"The save decrypted but its contents look unfamiliar:\n" + U8W(m.error), MB_ICONERROR); return false; }
    g_m = std::move(m); g_file = path; g_loaded = true; g_sel = -1;
    g_lower = g_m.pool; for (auto& c : g_lower) c = (char)tolower((unsigned char)c);
    SetWindowTextW(g_path, path.c_str());
    CarInit(); QBind(); Refilter(); ShowSelection(); if (g_page == 2) { CarBuild(); CarFill(); } if (g_page == 3) FluRefresh(); UpdateTitle(); UpdateStatus(); return true;
}
static bool ConfirmDiscard() {
    if (!g_loaded || g_m.edits.empty()) return true;
    return MessageBoxW(g_wnd, L"You have unsaved changes. Discard them?", APP_NAME, MB_YESNO | MB_ICONQUESTION) == IDYES;
}
static void DoOpen(const wchar_t* given = nullptr) {
    if (!ConfirmDiscard()) return;
    std::wstring path;
    if (given) path = given; else {
        wchar_t buf[MAX_PATH * 2] = L""; std::wstring dir = DefaultSaveDir();
        OPENFILENAMEW o = { sizeof o }; o.hwndOwner = g_wnd; o.lpstrFilter = L"Red Life save (*.es3;*.bac;*.old)\0*.es3;*.bac;*.old\0All files\0*.*\0"; o.lpstrFile = buf; o.nMaxFile = MAX_PATH * 2;
        o.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str(); o.lpstrTitle = L"Select your Red Life save"; o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&o)) return; path = buf;
    }
    LoadFile(path);
}
static void DoSave() {
    if (!g_loaded) return; if (!CollectAll()) return;
    if (g_m.edits.empty()) { Msg(L"Nothing to save - no values were changed."); return; }
    if (GameRunning()) { Msg(L"Red Life is running. Close the game first, otherwise it will overwrite your edits when it saves.", MB_ICONWARNING); return; }
    std::string out = g_m.Build();
    Model chk; chk.text = out; if (!chk.Parse()) { Msg(L"Internal check failed, nothing was written:\n" + U8W(chk.error), MB_ICONERROR); return; }
    std::vector<BYTE> enc; if (!SaveEncrypt(out, enc)) { Msg(L"Encryption failed, nothing was written.", MB_ICONERROR); return; }
    // verify it decrypts back to exactly what we meant to write
    { std::string back; if (!SaveDecrypt(enc, back) || back != out) { Msg(L"Verification failed, nothing was written.", MB_ICONERROR); return; } }
    SYSTEMTIME st; GetLocalTime(&st); wchar_t stamp[64]; swprintf(stamp, 64, L".editor-backup-%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring bak = g_file + stamp, tmp = g_file + L".editor-tmp";
    if (!CopyFileW(g_file.c_str(), bak.c_str(), TRUE)) { Msg(L"Couldn't create the backup, nothing was written.", MB_ICONERROR); return; }
    if (!WriteFileBytes(tmp, enc)) { DeleteFileW(tmp.c_str()); Msg(L"Couldn't write the new file. Your original is untouched.", MB_ICONERROR); return; }
    if (!MoveFileExW(tmp.c_str(), g_file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp.c_str()); Msg(L"Couldn't replace the save. Your original is untouched.", MB_ICONERROR); return; }
    size_t n = g_m.edits.size(); g_m.text = out; g_m.Parse(); g_lower = g_m.pool; for (auto& c : g_lower) c = (char)tolower((unsigned char)c);
    g_sel = -1; CarInit(); QBind(); Refilter(); ShowSelection(); if (g_page == 2) { CarBuild(); CarFill(); } if (g_page == 3) FluRefresh(); UpdateTitle(); UpdateStatus();
    size_t p = bak.find_last_of(L"\\/");
    wchar_t m[600]; swprintf(m, 600, L"Saved %zu change%ls.\n\nBackup of the old save:\n%ls", n, n == 1 ? L"" : L"s", bak.substr(p + 1).c_str());
    Msg(m);
}

// ---------- ui construction ----------
static HWND Mk(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(0), 0);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE); return h;
}
static LRESULT CALLBACK BtnProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
static HWND MkBtn(const wchar_t* text, int kind, int id, bool tab = true) {
    HWND h = Mk(L"BUTTON", text, BS_OWNERDRAW | (tab ? WS_TABSTOP : 0), id); Btn b; b.kind = kind; g_btns[h] = b; SetWindowSubclass(h, BtnProc, 1, 0); return h;
}
static HWND MkGroup(const wchar_t* text) { return Mk(L"STATIC", text, SS_OWNERDRAW | WS_CLIPSIBLINGS, 0); }
static void MakeFont() {
    if (g_font) DeleteObject(g_font);
    NONCLIENTMETRICSW ncm = { sizeof ncm }; SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    LOGFONTW lf = {}; lf.lfHeight = -MulDiv(9, g_dpi, 72); lf.lfWeight = FW_NORMAL; lf.lfQuality = CLEARTYPE_QUALITY; wcscpy(lf.lfFaceName, L"Segoe UI");
    g_font = CreateFontIndirectW(&lf);
}
static void ApplyFont(HWND h) { SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE); }
static BOOL CALLBACK FontEnum(HWND h, LPARAM) { ApplyFont(h); return TRUE; }

static void BuildUi() {
    g_btnOpen = MkBtn(L"Open save...", BK_PUSH, ID_OPEN, true);
    g_btnSave = MkBtn(L"Save", BK_ACCENT, ID_SAVE, true);
    g_btnReload = MkBtn(L"Reload", BK_PUSH, ID_RELOAD, true);
    g_btnDark = MkBtn(L"Dark mode", BK_CHECK, ID_DARK, true);
    g_path = Mk(L"STATIC", L"No file open", SS_PATHELLIPSIS | SS_CENTERIMAGE, ID_PATH);
    g_tabQ = MkBtn(L"Quick edit", BK_TAB, ID_TABQ, false);
    g_tabA = MkBtn(L"All values", BK_TAB, ID_TABA, false);
    g_tabC = MkBtn(L"Car report", BK_TAB, ID_TABC, false);
    g_tabF = MkBtn(L"Fluids and leaks", BK_TAB, ID_TABF, false);
    SetChkNow(g_tabQ, true);
    g_status = Mk(L"STATIC", L"", SS_CENTERIMAGE | SS_PATHELLIPSIS, ID_STATUS);
    // quick page
    const wchar_t* gt[5] = { L"Player", L"Position", L"Needs (0 to 1)", L"Keys", L"Vehicle fuel (litres)" };
    for (int i = 0; i < 5; i++) g_grp[i] = MkGroup(gt[i]);
    g_q.assign(kNumDefs + MAXKEYS + MAXFUEL, QCtl()); g_keyBase = kNumDefs; g_fuelBase = kNumDefs + MAXKEYS;
    int id = ID_Q;
    for (int i = 0; i < kNumDefs; i++) { QCtl& q = g_q[i]; q.mode = kDefs[i].mode; q.label = Mk(L"STATIC", kDefs[i].label, SS_CENTERIMAGE, 0); q.ctl = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, id++, WS_EX_CLIENTEDGE); }
    for (int i = 0; i < MAXKEYS; i++) { QCtl& q = g_q[g_keyBase + i]; q.mode = 3; q.ctl = MkBtn(L"", BK_CHECK, id++, true); }
    for (int i = 0; i < MAXFUEL; i++) { QCtl& q = g_q[g_fuelBase + i]; q.mode = 1; q.label = Mk(L"STATIC", L"", SS_CENTERIMAGE | SS_PATHELLIPSIS, 0); q.ctl = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, id++, WS_EX_CLIENTEDGE); }
    g_btnMax = MkBtn(L"Set 1,000,000", BK_PUSH, ID_SETMAX, true);
    g_btnAllKeys = MkBtn(L"All keys", BK_PUSH, ID_ALLKEYS, true);
    g_btnNoKeys = MkBtn(L"No keys", BK_PUSH, ID_NOKEYS, true);
    g_note1 = Mk(L"STATIC", L"Needs are raw values from the save. Which end is good isn't verified, so change one and check in game.", 0, 0);
    g_note2 = Mk(L"STATIC", L"Teleporting by position only works when you're on foot. Every value in the save is on the All values tab.", 0, 0);
    // list page
    g_search = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_SEARCH, WS_EX_CLIENTEDGE); SendMessageW(g_search, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search values (name or type)...");
    g_modonly = MkBtn(L"Changed only", BK_CHECK, ID_MODONLY, true);
    g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 0, 10, 10, g_wnd, (HMENU)ID_LIST, GetModuleHandleW(0), 0);
    ApplyFont(g_list); ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    LVCOLUMNW c = { LVCF_TEXT | LVCF_WIDTH }; c.pszText = (LPWSTR)L"Name"; c.cx = 520; ListView_InsertColumn(g_list, 0, &c); c.pszText = (LPWSTR)L"Type"; c.cx = 150; ListView_InsertColumn(g_list, 1, &c); c.pszText = (LPWSTR)L"Value"; c.cx = 300; ListView_InsertColumn(g_list, 2, &c);
    g_selkey = Mk(L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL, 0); g_typeLbl = Mk(L"STATIC", L"", SS_CENTERIMAGE, 0);
    g_valLbl = Mk(L"STATIC", L"Value", SS_CENTERIMAGE, 0);
    g_value = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_VALUE, WS_EX_CLIENTEDGE);
    g_apply = MkBtn(L"Apply", BK_ACCENT, ID_APPLY, true); g_revert = MkBtn(L"Undo change", BK_PUSH, ID_REVERT, true);
    // car report page
    g_carCombo = Mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_CARCOMBO);
    g_carNote = Mk(L"STATIC", L"Installed = on the car (parts with all bolts out count as removed). Condition 100% = new.", SS_CENTERIMAGE, 0);
    g_carList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 0, 10, 10, g_wnd, (HMENU)ID_CARLIST, GetModuleHandleW(0), 0);
    ApplyFont(g_carList); ListView_SetExtendedListViewStyle(g_carList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    { const wchar_t* cn[5] = { L"Part", L"Bolts", L"Condition", L"Installed", L"Status" }; int cwid[5] = { 230, 90, 90, 80, 90 };
      for (int i = 0; i < 5; i++) { LVCOLUMNW c2 = { LVCF_TEXT | LVCF_WIDTH }; c2.pszText = (LPWSTR)cn[i]; c2.cx = cwid[i]; ListView_InsertColumn(g_carList, i, &c2); } }
    const wchar_t* cg[4] = { L"Overview", L"Vehicle", L"Actions", L"Selected part" };
    for (int i = 0; i < 4; i++) g_carGrp[i] = MkGroup(cg[i]);
    const wchar_t* ol[7] = { L"Total bolts", L"Fastened bolts", L"Loose bolts", L"Bolts of removed parts", L"Installed parts", L"Parts with loose bolts", L"Worn parts (under 50%)" };
    for (int i = 0; i < 7; i++) { g_ovLbl[i] = Mk(L"STATIC", ol[i], SS_CENTERIMAGE, 0); g_ovVal[i] = Mk(L"STATIC", L"-", SS_CENTERIMAGE | SS_RIGHT, 0); }
    const wchar_t* vl[4] = { L"Fuel (litres)", L"Odometer (km)", L"Pistons (0 to 1)", L"Gasket (0 to 1)" };
    for (int i = 0; i < 4; i++) { g_vehLbl[i] = Mk(L"STATIC", vl[i], SS_CENTERIMAGE, 0); g_vehEd[i] = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE); }
    g_btnFix = MkBtn(L"Fix loose bolts", BK_PUSH, ID_FIXBOLTS, true); g_btnLoosen = MkBtn(L"Loosen all bolts", BK_PUSH, ID_LOOSEN, true);
    g_btnRepair = MkBtn(L"Repair all parts (100%)", BK_PUSH, ID_REPAIR, true);
    g_selName = Mk(L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL, 0); g_selBoltsLbl = Mk(L"STATIC", L"Bolt stages", SS_CENTERIMAGE, 0); g_selBolts = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE);
    g_selCondLbl = Mk(L"STATIC", L"Condition (%)", SS_CENTERIMAGE, 0); g_selCond = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE); g_selApply = MkBtn(L"Apply to part", BK_ACCENT, ID_SELAPPLY, true);
    // fluids & leaks page
    g_fluCarLbl = Mk(L"STATIC", L"", SS_CENTERIMAGE, 0);
    g_fluList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 0, 10, 10, g_wnd, (HMENU)ID_FLULIST, GetModuleHandleW(0), 0);
    ApplyFont(g_fluList); ListView_SetExtendedListViewStyle(g_fluList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    { const wchar_t* fn[3] = { L"Item", L"Value", L"Status" }; int fw[3] = { 280, 200, 170 }; for (int i = 0; i < 3; i++) { LVCOLUMNW c3 = { LVCF_TEXT | LVCF_WIDTH }; c3.pszText = (LPWSTR)fn[i]; c3.cx = fw[i]; ListView_InsertColumn(g_fluList, i, &c3); } }
    g_fluGrp[0] = MkGroup(L"Selected item"); g_fluGrp[1] = MkGroup(L"Actions");
    g_fluName = Mk(L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL, 0); g_fluValLbl = Mk(L"STATIC", L"Value", SS_CENTERIMAGE, 0); g_fluVal = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE);
    g_fluApply = MkBtn(L"Apply", BK_ACCENT, ID_FLUAPPLY, true); g_btnFill = MkBtn(L"Fill all fluids (100%, clean)", BK_PUSH, ID_FLUFILL, true); g_btnFixLeaks = MkBtn(L"Fix all leaks", BK_PUSH, ID_FLUFIX, true);
    g_fluNote = Mk(L"STATIC", L"The game works oil, coolant and fuel leaks out while it runs, from loose bolts, worn gasket, hoses and radiator, and the filter and caps. Only tyre leaks are stored as a number. Fix all leaks tightens and repairs the parts marked Leak source and clears tyre leaks. Fill all fluids sets oil, coolant and clutch fluid to 100% clean and removes wrong fuel. Brake fluid is not a plain value in the save, so it is not listed.", 0, 0);
    FluShowSel();
    CarShowSel();
    ShowSelection();
    for (auto h : g_fluGrp) SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    for (auto h : g_grp) SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); for (auto h : g_carGrp) SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); // group frames behind their fields
}
static void CarControls(int sw) {
    ShowWindow(g_carCombo, sw); ShowWindow(g_carNote, sw); ShowWindow(g_carList, sw);
    for (auto h : g_carGrp) ShowWindow(h, sw);
    for (int i = 0; i < 7; i++) { ShowWindow(g_ovLbl[i], sw); ShowWindow(g_ovVal[i], sw); }
    for (int i = 0; i < 4; i++) { ShowWindow(g_vehLbl[i], sw); ShowWindow(g_vehEd[i], sw); }
    for (HWND h : { g_btnFix, g_btnLoosen, g_btnRepair, g_selName, g_selBoltsLbl, g_selBolts, g_selCondLbl, g_selCond, g_selApply }) ShowWindow(h, sw);
}
static void FluControls(int sw) {
    for (HWND h : { g_fluCarLbl, g_fluList, g_fluGrp[0], g_fluGrp[1], g_fluName, g_fluValLbl, g_fluVal, g_fluApply, g_btnFill, g_btnFixLeaks, g_fluNote }) ShowWindow(h, sw);
}
static void ShowPage(int page) {
    g_page = page;
    int q = page == 0 ? SW_SHOW : SW_HIDE, l = page == 1 ? SW_SHOW : SW_HIDE;
    for (auto h : g_grp) ShowWindow(h, q);
    for (auto& c : g_q) { if (c.label) ShowWindow(c.label, q); if (c.ctl) ShowWindow(c.ctl, q); }
    ShowWindow(g_btnMax, q); ShowWindow(g_btnAllKeys, q); ShowWindow(g_btnNoKeys, q); ShowWindow(g_note1, q); ShowWindow(g_note2, q);
    for (HWND h : { g_search, g_modonly, g_list, g_selkey, g_typeLbl, g_valLbl, g_value, g_apply, g_revert }) ShowWindow(h, l);
    CarControls(page == 2 ? SW_SHOW : SW_HIDE); FluControls(page == 3 ? SW_SHOW : SW_HIDE);
    if (page == 0) QBind();
    if (page == 0) { for (int i = 0; i < MAXKEYS; i++) { auto& c = g_q[g_keyBase + i]; ShowWindow(c.ctl, c.leaf >= 0 ? SW_SHOW : SW_HIDE); } for (int i = 0; i < MAXFUEL; i++) { auto& c = g_q[g_fuelBase + i]; int sw = c.leaf >= 0 ? SW_SHOW : SW_HIDE; ShowWindow(c.ctl, sw); ShowWindow(c.label, sw); } }
    if (page == 2) { CarBuild(); CarFill(); }
    if (page == 3) FluRefresh();
    SetChk(g_tabF, page == 3); SetChk(g_tabQ, page == 0); SetChk(g_tabA, page == 1); SetChk(g_tabC, page == 2);
    RedrawWindow(g_wnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}
static bool CollectAll() { return QCollect() && CarCollect(); }
static void Layout() {
    RECT rc; GetClientRect(g_wnd, &rc); int W = rc.right, H = rc.bottom; int m = S(10), bh = S(28);
    MoveWindow(g_btnOpen, m, m, S(110), bh, TRUE); MoveWindow(g_btnSave, m + S(120), m, S(90), bh, TRUE); MoveWindow(g_btnReload, m + S(220), m, S(90), bh, TRUE);
    MoveWindow(g_btnDark, W - m - S(120), m, S(120), bh, TRUE);
    MoveWindow(g_path, m + S(330), m, W - m * 2 - S(330) - S(130), bh, TRUE);
    int top = m * 2 + bh, stH = S(24);
    MoveWindow(g_status, m, H - stH - S(4), W - 2 * m, stH, TRUE);
    MoveWindow(g_tabQ, m, top, S(120), S(30), TRUE); MoveWindow(g_tabA, m + S(126), top, S(120), S(30), TRUE); MoveWindow(g_tabC, m + S(252), top, S(120), S(30), TRUE); MoveWindow(g_tabF, m + S(378), top, S(130), S(30), TRUE);
    int X = m, Y = top + S(42), TW = W - 2 * m, TH = H - Y - stH - S(10);
    // quick page: 3 columns
    int gap = S(12), cw = (TW - 2 * gap) / 3, row = S(28), lh = S(22), pad = S(30);
    int x1 = X, x2 = X + cw + gap, x3 = X + 2 * (cw + gap);
    int labW = S(150), edX = S(158);
    auto place = [&](int idx, int x, int y, int w) { QCtl& q = g_q[idx]; if (q.label) MoveWindow(q.label, x + S(12), y, labW, lh, TRUE); MoveWindow(q.ctl, x + S(12) + edX, y, w - S(24) - edX, lh, TRUE); };
    // player
    int y = Y; int gh = pad + 5 * row + S(8);
    MoveWindow(g_grp[0], x1, y, cw, gh, TRUE);
    for (int i = 0; i < 5; i++) { int yy = y + pad + i * row; place(i, x1, yy, cw); }
    // money quick button squeezes the money edit
    { QCtl& q = g_q[1]; MoveWindow(q.ctl, x1 + S(12) + edX, y + pad + row, cw - S(24) - edX - S(100), lh, TRUE); MoveWindow(g_btnMax, x1 + cw - S(12) - S(96), y + pad + row - S(1), S(96), lh + S(2), TRUE); }
    y += gh + gap;
    gh = pad + 3 * row + S(8); MoveWindow(g_grp[1], x1, y, cw, gh, TRUE);
    for (int i = 0; i < 3; i++) place(5 + i, x1, y + pad + i * row, cw);
    // needs
    y = Y; gh = pad + 8 * row + S(8); MoveWindow(g_grp[2], x2, y, cw, gh, TRUE);
    for (int i = 0; i < 8; i++) place(8 + i, x2, y + pad + i * row, cw);
    y += gh + gap;
    gh = pad + MAXFUEL * row + S(8); MoveWindow(g_grp[4], x2, y, cw, gh, TRUE);
    for (int i = 0; i < MAXFUEL; i++) place(g_fuelBase + i, x2, y + pad + i * row, cw);
    // keys
    y = Y; gh = pad + MAXKEYS * row + S(8) + S(36); MoveWindow(g_grp[3], x3, y, cw, gh, TRUE);
    for (int i = 0; i < MAXKEYS; i++) MoveWindow(g_q[g_keyBase + i].ctl, x3 + S(14), y + pad + i * row, cw - S(28), lh, TRUE);
    MoveWindow(g_btnAllKeys, x3 + S(14), y + gh - S(36), S(90), S(26), TRUE); MoveWindow(g_btnNoKeys, x3 + S(110), y + gh - S(36), S(90), S(26), TRUE);
    int ny = Y + TH - S(44); MoveWindow(g_note1, x1, ny, TW, S(20), TRUE); MoveWindow(g_note2, x1, ny + S(22), TW, S(20), TRUE);
    // list page
    int sw = TW - S(130); MoveWindow(g_search, X, Y, sw, S(26), TRUE); MoveWindow(g_modonly, X + sw + S(10), Y, S(120), S(26), TRUE);
    int edH = S(100); MoveWindow(g_list, X, Y + S(34), TW, TH - S(34) - edH, TRUE);
    int ey = Y + TH - edH + S(6);
    MoveWindow(g_selkey, X, ey, TW - S(260), S(22), TRUE); MoveWindow(g_typeLbl, X + TW - S(250), ey, S(250), S(22), TRUE);
    MoveWindow(g_valLbl, X, ey + S(34), S(50), S(24), TRUE); MoveWindow(g_value, X + S(52), ey + S(34), TW - S(52) - S(200), S(24), TRUE);
    MoveWindow(g_apply, X + TW - S(190), ey + S(32), S(90), S(28), TRUE); MoveWindow(g_revert, X + TW - S(94), ey + S(32), S(94), S(28), TRUE);
    // car page
    { int rw = S(380), lw = TW - rw - S(12), rx = X + TW - rw, lh2 = S(22), r2 = S(24);
      MoveWindow(g_carCombo, X, Y, S(240), S(200), TRUE); MoveWindow(g_carNote, X + S(250), Y, lw - S(250), S(26), TRUE);
      MoveWindow(g_carList, X, Y + S(34), lw, TH - S(34), TRUE);
      int y0 = Y, g1 = S(30) + 7 * r2 + S(8); MoveWindow(g_carGrp[0], rx, y0, rw, g1, TRUE);
      for (int i = 0; i < 7; i++) { MoveWindow(g_ovLbl[i], rx + S(12), y0 + S(26) + i * r2, rw / 2 + S(30), lh2, TRUE); MoveWindow(g_ovVal[i], rx + rw / 2 + S(40), y0 + S(26) + i * r2, rw / 2 - S(52), lh2, TRUE); }
      y0 += g1 + S(8); int g2 = S(30) + 4 * S(28) + S(8); MoveWindow(g_carGrp[1], rx, y0, rw, g2, TRUE);
      for (int i = 0; i < 4; i++) { MoveWindow(g_vehLbl[i], rx + S(12), y0 + S(26) + i * S(28), S(140), lh2, TRUE); MoveWindow(g_vehEd[i], rx + S(156), y0 + S(26) + i * S(28), rw - S(168), lh2, TRUE); }
      y0 += g2 + S(8); int g3 = S(30) + 2 * S(34) + S(6); MoveWindow(g_carGrp[2], rx, y0, rw, g3, TRUE);
      int bw = (rw - S(36)) / 2; MoveWindow(g_btnFix, rx + S(12), y0 + S(26), bw, S(28), TRUE); MoveWindow(g_btnLoosen, rx + S(24) + bw, y0 + S(26), bw, S(28), TRUE); MoveWindow(g_btnRepair, rx + S(12), y0 + S(60), rw - S(24), S(28), TRUE);
      y0 += g3 + S(8); int g4 = S(30) + S(30) + 2 * S(28) + S(40); MoveWindow(g_carGrp[3], rx, y0, rw, g4, TRUE);
      MoveWindow(g_selName, rx + S(12), y0 + S(26), rw - S(24), lh2, TRUE);
      MoveWindow(g_selBoltsLbl, rx + S(12), y0 + S(56), S(140), lh2, TRUE); MoveWindow(g_selBolts, rx + S(156), y0 + S(56), rw - S(168), lh2, TRUE);
      MoveWindow(g_selCondLbl, rx + S(12), y0 + S(84), S(140), lh2, TRUE); MoveWindow(g_selCond, rx + S(156), y0 + S(84), rw - S(168), lh2, TRUE);
      MoveWindow(g_selApply, rx + rw - S(132), y0 + S(114), S(120), S(28), TRUE);
      LVCOLUMNW cc = { LVCF_WIDTH }; cc.cx = std::max(S(160), lw - S(90 + 90 + 80 + 90) - S(30)); ListView_SetColumn(g_carList, 0, &cc); cc.cx = S(90); ListView_SetColumn(g_carList, 1, &cc); ListView_SetColumn(g_carList, 2, &cc); cc.cx = S(80); ListView_SetColumn(g_carList, 3, &cc); cc.cx = S(90); ListView_SetColumn(g_carList, 4, &cc); }
    // fluids page
    { int rw = S(380), lw = TW - rw - S(12), rx = X + TW - rw, lh2 = S(22);
      MoveWindow(g_fluCarLbl, X, Y, lw, S(26), TRUE); MoveWindow(g_fluList, X, Y + S(34), lw, TH - S(34), TRUE);
      int y0 = Y, g1 = S(30) + S(30) + S(30) + S(40); MoveWindow(g_fluGrp[0], rx, y0, rw, g1, TRUE);
      MoveWindow(g_fluName, rx + S(12), y0 + S(26), rw - S(24), lh2, TRUE); MoveWindow(g_fluValLbl, rx + S(12), y0 + S(56), S(150), lh2, TRUE); MoveWindow(g_fluVal, rx + S(166), y0 + S(56), rw - S(178), lh2, TRUE); MoveWindow(g_fluApply, rx + rw - S(132), y0 + S(88), S(120), S(28), TRUE);
      y0 += g1 + S(8); int g2 = S(30) + 2 * S(34) + S(6); MoveWindow(g_fluGrp[1], rx, y0, rw, g2, TRUE);
      MoveWindow(g_btnFill, rx + S(12), y0 + S(26), rw - S(24), S(28), TRUE); MoveWindow(g_btnFixLeaks, rx + S(12), y0 + S(60), rw - S(24), S(28), TRUE);
      y0 += g2 + S(12); MoveWindow(g_fluNote, rx, y0, rw, S(190), TRUE);
      LVCOLUMNW fc = { LVCF_WIDTH }; fc.cx = S(280); ListView_SetColumn(g_fluList, 0, &fc); fc.cx = S(200); ListView_SetColumn(g_fluList, 1, &fc); fc.cx = std::max(S(120), lw - S(480) - S(30)); ListView_SetColumn(g_fluList, 2, &fc); }
    LVCOLUMNW c = { LVCF_WIDTH }; c.cx = S(520); ListView_SetColumn(g_list, 0, &c); c.cx = S(150); ListView_SetColumn(g_list, 1, &c); c.cx = std::max(S(200), TW - S(700) - S(24)); ListView_SetColumn(g_list, 2, &c);
}

static std::wstring g_cell;
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: g_wnd = h; g_dpi = GetDpiForWindow(h); g_t = g_tTarget = LoadDarkPref() ? 1.f : 0.f; MakeFont(); ApplyTheme(true); BuildUi(); SetChkNow(g_btnDark, g_tTarget > 0.5f); ApplyTheme(true); DragAcceptFiles(h, TRUE); Layout(); ShowPage(0); UpdateTitle(); UpdateStatus(); return 0;
    case WM_DPICHANGED: { g_dpi = HIWORD(wp); MakeFont(); EnumChildWindows(h, FontEnum, 0); RECT* r = (RECT*)lp; SetWindowPos(h, 0, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); Layout(); return 0; }
    case WM_GETMINMAXINFO: { MINMAXINFO* mi = (MINMAXINFO*)lp; mi->ptMinTrackSize.x = S(1060); mi->ptMinTrackSize.y = S(800); return 0; }
    case WM_SIZE: if (wp != SIZE_MINIMIZED && g_tabQ) Layout(); return 0;
    case WM_DROPFILES: { wchar_t p[MAX_PATH * 2]; if (DragQueryFileW((HDROP)wp, 0, p, MAX_PATH * 2)) DoOpen(p); DragFinish((HDROP)wp); return 0; }
    case WM_ERASEBKGND: { RECT r; GetClientRect(h, &r); FillRect((HDC)wp, &r, g_brBg); return 1; }
    case WM_TIMER: if (wp == 1) AnimTick(); return 0;
    case WM_DRAWITEM: { DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp; if (d->CtlType == ODT_BUTTON) DrawBtn(d); else if (d->CtlType == ODT_STATIC) DrawGroup(d); return TRUE; }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp; HWND c = (HWND)lp; wchar_t cls[16]; GetClassNameW(c, cls, 16); LONG_PTR id = GetWindowLongPtrW(c, GWL_ID);
        COLORREF tc = (id == ID_STATUS || id == ID_PATH) ? cSub() : cText(); if (!IsWindowEnabled(c)) tc = cDis(); SetTextColor(dc, tc);
        if (!wcscmp(cls, L"Edit") && !(GetWindowLongPtrW(c, GWL_STYLE) & ES_READONLY)) { SetBkColor(dc, cEdit()); return (LRESULT)g_brEdit; }
        SetBkColor(dc, cBg()); return (LRESULT)g_brBg; }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: { HDC dc = (HDC)wp; SetTextColor(dc, cText()); SetBkColor(dc, cEdit()); return (LRESULT)g_brEdit; }
    case WM_CTLCOLORBTN: { HDC dc = (HDC)wp; SetBkColor(dc, cBg()); return (LRESULT)g_brBg; }
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->hwndFrom == g_carList) {
            if (n->code == LVN_ITEMCHANGED) { NMLISTVIEW* v = (NMLISTVIEW*)lp; if ((v->uChanged & LVIF_STATE) && (v->uNewState & LVIS_SELECTED) && v->iItem >= 0 && v->iItem < (int)g_parts.size()) { g_partSel = v->iItem; CarShowSel(); } return 0; }
            if (n->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) { int i = (int)cd->nmcd.dwItemSpec; if (i >= 0 && i < (int)g_parts.size()) { const PartRow& p = g_parts[i]; if (!p.installed) cd->clrText = Mix(RGB(150, 150, 150), RGB(125, 125, 125)); else if (PartLoose(p)) cd->clrText = Mix(RGB(192, 0, 0), RGB(255, 120, 120)); else if (p.cond >= 0 && p.cond < 0.5) cd->clrText = Mix(RGB(190, 100, 0), RGB(255, 170, 70)); else cd->clrText = cText();
                    bool mod = false; for (int li : p.bolts) if (g_m.Modified(li)) mod = true; if (mod) cd->clrTextBk = Mix(RGB(255, 243, 190), RGB(92, 78, 26)); } return CDRF_DODEFAULT; }
            }
            return 0;
        }
        if (n->hwndFrom == g_fluList) {
            if (n->code == LVN_ITEMCHANGED) { NMLISTVIEW* v = (NMLISTVIEW*)lp; if ((v->uChanged & LVIF_STATE) && (v->uNewState & LVIS_SELECTED) && v->iItem >= 0 && v->iItem < (int)g_fl.size()) { g_flSel = v->iItem; FluShowSel(); } return 0; }
            if (n->code == NM_DBLCLK) { if (IsWindowEnabled(g_fluVal)) { SetFocus(g_fluVal); SendMessageW(g_fluVal, EM_SETSEL, 0, -1); } return 0; }
            if (n->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) { int i = (int)cd->nmcd.dwItemSpec; if (i >= 0 && i < (int)g_fl.size()) { const FRow& r = g_fl[i]; cd->clrText = r.sev == 2 ? Mix(RGB(192, 0, 0), RGB(255, 120, 120)) : r.sev == 1 ? Mix(RGB(190, 100, 0), RGB(255, 170, 70)) : cText();
                    if (r.leaf >= 0 && g_m.Modified(r.leaf)) cd->clrTextBk = Mix(RGB(255, 243, 190), RGB(92, 78, 26)); } return CDRF_DODEFAULT; }
            }
            return 0;
        }
        if (n->hwndFrom == g_list) {
            if (n->code == LVN_GETDISPINFOW) {
                NMLVDISPINFOW* d = (NMLVDISPINFOW*)lp; if (!(d->item.mask & LVIF_TEXT) || d->item.iItem < 0 || d->item.iItem >= (int)g_view.size()) return 0;
                int li = g_view[d->item.iItem]; const Leaf& L = g_m.leaves[li];
                if (d->item.iSubItem == 0) g_cell = U8W(g_m.Name(li)); else if (d->item.iSubItem == 1) g_cell = U8W(g_m.TypeOf(li));
                else if ((L.flags & 1) && L.kind == 's') g_cell = L"(binary data)"; else { g_cell = U8W(g_m.Display(li)); if (g_cell.size() > 300) g_cell.resize(300); for (auto& ch : g_cell) if (ch == L'\n' || ch == L'\r' || ch == L'\t') ch = L' '; }
                d->item.pszText = (LPWSTR)g_cell.c_str(); return 0;
            }
            if (n->code == LVN_ITEMCHANGED) { NMLISTVIEW* v = (NMLISTVIEW*)lp; if ((v->uChanged & LVIF_STATE) && (v->uNewState & LVIS_SELECTED) && v->iItem >= 0 && v->iItem < (int)g_view.size()) { g_sel = g_view[v->iItem]; ShowSelection(); } return 0; }
            if (n->code == NM_DBLCLK) { if (IsWindowEnabled(g_value)) { SetFocus(g_value); SendMessageW(g_value, EM_SETSEL, 0, -1); } return 0; }
            if (n->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) { int i = (int)cd->nmcd.dwItemSpec; if (i >= 0 && i < (int)g_view.size() && g_m.Modified(g_view[i])) { cd->clrTextBk = Mix(RGB(255, 243, 190), RGB(92, 78, 26)); cd->clrText = cText(); } return CDRF_DODEFAULT; }
            }
        }
        return 0; }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (code == BN_CLICKED && lp) { Btn* bt = BtnOf((HWND)lp); if (bt && bt->kind == BK_CHECK) { bt->checked = !bt->checked; StartAnim(); if (id == ID_DARK) { g_tTarget = bt->checked ? 1.f : 0.f; SaveDarkPref(bt->checked); } } }
        switch (id) {
        case ID_DARK: return 0;
        case ID_OPEN: DoOpen(); return 0;
        case ID_SAVE: DoSave(); return 0;
        case ID_RELOAD: if (g_loaded && ConfirmDiscard()) { std::wstring p = g_file; g_m.edits.clear(); LoadFile(p); } return 0;
        case ID_TABQ: case ID_TABA: case ID_TABC: case ID_TABF: {
            int want = id == ID_TABA ? 1 : id == ID_TABC ? 2 : id == ID_TABF ? 3 : 0;
            if (want != g_page && !CollectAll()) { ShowPage(g_page); return 0; }
            ShowPage(want); if (want == 1) Refilter(); return 0; }
        case ID_CARCOMBO: if (code == CBN_SELCHANGE) { if (!CarCollect()) return 0; g_carSel = (int)SendMessageW(g_carCombo, CB_GETCURSEL, 0, 0); if (g_carSel < 0) g_carSel = 0; g_partSel = -1; CarRefresh(); } return 0;
        case ID_FIXBOLTS: if (CarCollect()) CarFixBolts(false); return 0;
        case ID_LOOSEN: if (CarCollect()) CarFixBolts(true); return 0;
        case ID_REPAIR: if (CarCollect()) CarRepairAll(); return 0;
        case ID_SELAPPLY: CarApplySel(); return 0;
        case ID_FLUAPPLY: FluApply(); return 0;
        case ID_FLUFILL: FluFillAll(); return 0;
        case ID_FLUFIX: FluFixLeaks(); return 0;
        case ID_SEARCH: if (code == EN_CHANGE) Refilter(); return 0;
        case ID_MODONLY: Refilter(); return 0;
        case ID_APPLY: ApplySelected(); return 0;
        case ID_REVERT: if (g_sel >= 0) { g_m.edits.erase(g_sel); std::string n = g_m.Name(g_sel); int o = n == "PlayerMoney" ? g_m.Find("PlayerMoneyExact") : n == "PlayerMoneyExact" ? g_m.Find("PlayerMoney") : -1; if (o >= 0) g_m.edits.erase(o); InvalidateRect(g_list, 0, FALSE); ShowSelection(); UpdateTitle(); UpdateStatus(); } return 0;
        case ID_SETMAX: if (g_loaded) SetWindowTextW(g_q[1].ctl, L"1000000"); return 0;
        case ID_ALLKEYS: case ID_NOKEYS: for (int i = 0; i < MAXKEYS; i++) if (g_q[g_keyBase + i].leaf >= 0) SetChk(g_q[g_keyBase + i].ctl, id == ID_ALLKEYS); return 0;
        case IDOK: if (GetFocus() == g_value || GetFocus() == g_apply) ApplySelected(); return 0;
        case IDCANCEL: return 0;
        }
        if (id >= ID_Q && (code == EN_CHANGE || code == BN_CLICKED)) { /* applied on Save / tab change */ }
        return 0; }
    case WM_CLOSE: if (!CollectAll()) return 0; if (!ConfirmDiscard()) return 0; DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmd, int show) {
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES }; InitCommonControlsEx(&ic);
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    { GdiplusStartupInput gi; GdiplusStartup(&g_gdipTok, &gi, nullptr); }
    WNDCLASSEXW wc = { sizeof wc }; wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.hCursor = LoadCursorW(0, IDC_ARROW); wc.hbrBackground = nullptr; wc.lpszClassName = L"RLSaveEditor";
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon; RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1200, 840, 0, 0, hi, 0);
    // size for DPI
    { int d = GetDpiForWindow(w); SetWindowPos(w, 0, 0, 0, MulDiv(1200, d, 96), MulDiv(840, d, 96), SWP_NOMOVE | SWP_NOZORDER); }
    ShowWindow(w, show); UpdateWindow(w);
    if (cmd && *cmd) { std::wstring a = cmd; if (a.size() > 1 && a.front() == L'"') { a.erase(0, 1); size_t q = a.find(L'"'); if (q != std::wstring::npos) a.resize(q); } LoadFile(a); }
    ACCEL ac[] = { { FCONTROL | FVIRTKEY, 'S', ID_SAVE }, { FCONTROL | FVIRTKEY, 'O', ID_OPEN } };
    HACCEL ha = CreateAcceleratorTableW(ac, 2);
    MSG m; while (GetMessageW(&m, 0, 0, 0) > 0) {
        if (TranslateAcceleratorW(w, ha, &m)) continue;
        if (IsDialogMessageW(w, &m)) continue;
        TranslateMessage(&m); DispatchMessageW(&m);
    }
    return (int)m.wParam;
}
