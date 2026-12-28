// Keys that the user chooses: what they are called, which ones an app can have, and the field that takes them.
#include "internal.h"
#include <stdio.h>

namespace haft {

static const struct { u8 vk; const wchar_t* name; } kNamed[] = {
    {VK_RETURN, L"Enter"}, {VK_ESCAPE, L"Esc"}, {VK_TAB, L"Tab"}, {VK_SPACE, L"Space"}, {VK_BACK, L"Backspace"}, {VK_DELETE, L"Del"}, {VK_INSERT, L"Ins"},
    {VK_HOME, L"Home"}, {VK_END, L"End"}, {VK_PRIOR, L"PgUp"}, {VK_NEXT, L"PgDn"}, {VK_LEFT, L"Left"}, {VK_RIGHT, L"Right"}, {VK_UP, L"Up"}, {VK_DOWN, L"Down"},
    {VK_ADD, L"Num +"}, {VK_SUBTRACT, L"Num -"}, {VK_MULTIPLY, L"Num *"}, {VK_DIVIDE, L"Num /"}, {VK_DECIMAL, L"Num ."}, {VK_PAUSE, L"Pause"}, {VK_APPS, L"Menu"}};

static int Held(u32 mods, wchar_t (&buf)[48]) {
    return swprintf_s(buf, L"%s%s%s", mods & ModCtrl ? L"Ctrl+" : L"", mods & ModAlt ? L"Alt+" : L"", mods & ModShift ? L"Shift+" : L"");
}
static bool Plain(int vk) { return (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'); }

Str KeyText(Hotkey k, wchar_t (&buf)[48], bool stored) {
    int n = Held(k.mods, buf);
    wchar_t* at = buf + n;
    size_t cap = ARRAYSIZE(buf) - n;
    at[0] = 0;
    for (auto& x : kNamed) if (x.vk == k.vk) wcscpy_s(at, cap, x.name);
    if (at[0]) {}
    else if (k.vk >= VK_F1 && k.vk <= VK_F24) swprintf_s(at, cap, L"F%d", k.vk - VK_F1 + 1);
    else if (k.vk >= VK_NUMPAD0 && k.vk <= VK_NUMPAD9) swprintf_s(at, cap, L"Num %d", k.vk - VK_NUMPAD0);
    else {
        // What the others say depends on the keyboard, so that is no good for settings.
        wchar_t c = Plain(k.vk) ? (wchar_t)k.vk : (wchar_t)MapVirtualKeyW((UINT)k.vk, MAPVK_VK_TO_CHAR);
        if (c <= ' ') { buf[0] = 0; return {}; }
        if (stored && !Plain(k.vk)) swprintf_s(at, cap, L"Key%d", k.vk);
        else {
            at[0] = c == '|' ? L'\u00A6' : (wchar_t)(ULONG_PTR)CharUpperW((LPWSTR)(ULONG_PTR)c);       // a bar would separate two of them
            at[1] = 0;
            if (n && (c == '+' || c == '-')) at[-1] = ' ';
        }
    }
    return {buf, wcslen(buf)};
}

Hotkey KeyFrom(Str s) {
    Hotkey k;
    auto starts = [&](const wchar_t* w) {
        size_t i = 0;
        for (; w[i]; i++) if (i >= s.size() || FoldCase(s[i]) != FoldCase(w[i])) return false;
        return true;
    };
    auto held = [&](const wchar_t* w, u32 m) { if (!starts(w)) return false; s.remove_prefix(wcslen(w)); k.mods |= m; return true; };
    while (held(L"Ctrl+", ModCtrl) || held(L"Alt+", ModAlt) || held(L"Shift+", ModShift)) {}
    for (auto& x : kNamed) if (starts(x.name) && s.size() == wcslen(x.name)) k.vk = x.vk;
    if (k.vk || s.empty()) return k;
    if (s.size() == 1) {
        wchar_t c = s[0] >= 'a' && s[0] <= 'z' ? s[0] - 32 : s[0];
        if (Plain(c)) k.vk = c;
        return k;
    }
    auto number = [&](size_t at) { int n = 0; for (; at < s.size() && n < 1000; at++) { if (s[at] < '0' || s[at] > '9') return 0; n = n * 10 + s[at] - '0'; } return n; };
    if (starts(L"Key")) { if (int n = number(3); n < 255) k.vk = n; }
    else if (starts(L"Num ")) { if (s.size() == 5 && s[4] >= '0' && s[4] <= '9') k.vk = VK_NUMPAD0 + s[4] - '0'; }
    else if (starts(L"F")) { if (int n = number(1); n > 0 && n <= 24) k.vk = VK_F1 + n - 1; }
    return k;
}

Str KeyProblem(Hotkey k) {
    wchar_t b[48];
    bool ctrl = k.mods & ModCtrl, alt = k.mods & ModAlt;
    if (KeyText(k, b).empty()) return L"That key can't be used";
    if (!ctrl && !alt) {
        bool own = k.vk >= VK_F1 && k.vk <= VK_F24;
        for (int vk : {VK_DELETE, VK_INSERT, VK_PAUSE, VK_APPS, VK_ADD, VK_SUBTRACT, VK_MULTIPLY, VK_DIVIDE}) own |= k.vk == vk;
        if (!own && !(k.vk == VK_RETURN && k.mods)) return L"That one types or moves. Hold Ctrl or Alt with it";
    }
    if ((alt && !ctrl && (k.vk == VK_TAB || k.vk == VK_ESCAPE || k.vk == VK_SPACE || k.vk == VK_F4)) || (ctrl && k.vk == VK_ESCAPE)) return L"Windows needs those keys itself";
    if (ctrl && alt) {          // the same as AltGr, which many keyboards need for signs such as @ and {
        BYTE down[256]{};
        down[VK_CONTROL] = down[VK_MENU] = 0x80;
        if (k.mods & ModShift) down[VK_SHIFT] = 0x80;
        wchar_t c[8]{};
        if (ToUnicodeEx((UINT)k.vk, MapVirtualKeyW((UINT)k.vk, MAPVK_VK_TO_VSC), down, c, ARRAYSIZE(c), 4, GetKeyboardLayout(0)) && c[0] >= ' ') return L"That types a sign on this keyboard";
    }
    return {};
}

bool Ui::KeyField(Rect r, Id id, Hotkey& k, Str& why) {
    UiState& s = *st;
    if (s.focus == id) s.ring = false;      // Space and Enter are keys like any other here
    Hotkey was = k;
    Rect x = r;
    x = x.CutRight(24);
    Signal gone{};
    if (k.vk) gone = Interact(id ^ 0xC1EA, x);
    Signal sig = Interact(id, r, true);
    if (gone.clicked) { k = {}; why = {}; Focus(id); }
    bool focus = s.focus == id;
    if (focus) {
        for (int i = 0; i < s.in.keys.n; i++) {
            KeyPress p = s.in.keys[i];
            if (!(p.mods & (ModCtrl | ModAlt)) && (p.vk == VK_TAB || (!p.mods && (p.vk == VK_RETURN || p.vk == VK_ESCAPE)))) continue;     // for what the field is in
            s.in.keys.Remove(i--);
            if ((p.vk >= VK_SHIFT && p.vk <= VK_MENU) || p.vk == VK_LWIN || p.vk == VK_RWIN || p.vk == VK_CAPITAL) continue;
            if (p.vk == VK_BACK && !p.mods) { k = {}; why = {}; continue; }
            why = KeyProblem({p.vk, p.mods});
            if (why.empty()) k = {p.vk, p.mods};
        }
        s.in.chars.Clear();
    }

    float on = Animate(id, focus ? 1.0f : 0.0f, 24);
    Box(r, Mix(theme.hover, theme.panel, on), Mix(theme.border, theme.accent, on), 4);
    if (sig.hot && !focus) Fill(r, theme.hover, 4);
    wchar_t b[48];
    u32 held = focus ? ModsDown() : 0;
    Str text = held ? Str{b, (size_t)Held(held, b)} : k.vk ? KeyText(k, b) : Str{};
    if (held) WakeIn(0.05);                 // letting go of Ctrl alone is no key press, but should show
    Rect in = r.Inset(8, 0);
    if (k.vk && (sig.hot || gone.hot || focus)) {
        in.CutRight(14);
        Icon(x, icon::Close, 9, gone.hot ? theme.text : theme.faint);
        Tooltip(gone, id, L"No key here (Backspace)");
    }
    Text(in, !text.empty() ? text : focus ? Str{L"Press the keys"} : Str{L"None"}, {Font::Text, 12}, text.empty() ? theme.faint : held ? theme.muted : theme.text);
    if (!(k == was)) { Redraw(); return true; }
    return false;
}

}
