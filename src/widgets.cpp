#include "internal.h"

namespace haft {

static void FocusRing(Ui& ui, const Signal& s, Rect r, float radius) {
    if (s.focused) ui.Box(r.Inset(-2), {}, ui.theme.accent, radius + 2);
}

static Color ButtonTint(Ui& ui, Id id, const Signal& s) {
    float h = ui.Animate(id, s.hot || s.held ? 1.0f : 0.0f, 24);
    return Fade(s.held && s.hot ? ui.theme.press : ui.theme.hover, h);
}

bool Ui::Button(Rect r, Str label, ButtonKind kind, wchar_t glyph) {
    Id id = MakeId(label);
    Signal s = Interact(id, r, true);
    Color tint = ButtonTint(*this, id, s), fg = theme.text;
    if (kind == ButtonKind::Primary) {
        float h = Animate(id ^ 2, s.hot ? 1.0f : 0.0f, 24);
        Color c = Mix(theme.accent, theme.dark ? Rgb(0xFFFFFF) : Rgb(0x000000), s.held ? 0.18f : h * 0.10f);
        Gradient(r, Mix(c, Rgb(0xFFFFFF), 0.08f), c, 4);
        fg = theme.on_accent;
    } else {
        if (kind == ButtonKind::Normal) Box(r, theme.raised, theme.border, 4);
        Fill(r, tint, 4);
    }
    FocusRing(*this, s, r, 4);
    TextStyle ts{kind == ButtonKind::Primary ? Font::Semibold : Font::Text, 12.5f};
    if (glyph) {
        float w = TextWidth(label, ts) + 22;
        Rect in = r.Center(Min(w, r.W() - 12), r.H());
        Icon(in.CutLeft(14), glyph, 14, fg);
        in.CutLeft(8);
        Text(in, label, ts, fg);
    } else {
        Text(r.Inset(8, 0), label, ts, fg, Align::Center);
    }
    return s.clicked;
}

bool Ui::IconButton(Rect r, wchar_t glyph, Str tip, bool enabled, float size) {
    Id id = MakeId(tip);
    if (!enabled) { Icon(r, glyph, size, Fade(theme.faint, 0.5f)); return false; }
    Signal s = Interact(id, r, true);
    Fill(r, ButtonTint(*this, id, s), 4);
    FocusRing(*this, s, r, 4);
    Icon(r, glyph, size, s.hot ? theme.text : theme.muted);
    Tooltip(s, id, tip);
    return s.clicked;
}

bool Ui::Checkbox(Rect r, Str label, bool& v) {
    Id id = MakeId(label);
    Signal s = Interact(id, r, true);
    if (s.clicked) { v = !v; Redraw(); }
    float t = Animate(id, v ? 1.0f : 0.0f, 26);
    Rect b = r.CutLeft(16).Center(16, 16);
    Box(b, s.hot ? theme.press : theme.hover, Mix(theme.border, theme.faint, 0.6f), 3);
    Fill(b, Fade(theme.accent, t), 3);
    if (t > 0.05f) Icon(b, icon::Check, 10, Fade(theme.on_accent, t));
    FocusRing(*this, s, b, 3);
    r.CutLeft(10);
    Text(r, label, {}, theme.text);
    return s.clicked;
}

bool Ui::Toggle(Rect r, Str label, bool& v) {
    Id id = MakeId(label);
    Signal s = Interact(id, r, true);
    if (s.clicked) { v = !v; Redraw(); }
    float t = Animate(id, v ? 1.0f : 0.0f, 20);
    Rect b = r.CutLeft(38).Center(38, 20);
    Box(b, Mix(theme.hover, theme.accent, t), Mix(Mix(theme.border, theme.faint, 0.6f), theme.accent, t), 10);
    float k = Animate(id ^ 2, s.held ? 14.0f : s.hot ? 13.0f : 11.0f, 24);
    float cx = b.x0 + 10 + 18 * t, cy = (b.y0 + b.y1) * 0.5f;
    Fill({cx - k / 2, cy - k / 2, cx + k / 2, cy + k / 2}, Mix(theme.muted, theme.on_accent, t), k / 2);
    FocusRing(*this, s, b, 10);
    r.CutLeft(10);
    Text(r, label, {}, theme.text);
    return s.clicked;
}

bool Ui::Slider(Rect r, Id id, float& v, float lo, float hi) {
    Signal s = Interact(id, r, true);
    float old = v;
    Rect track = r.Inset(9, 0);
    if (s.held) v = lo + (hi - lo) * Clamp((mouse.x - track.x0) / Max(1.0f, track.W()), 0.0f, 1.0f);
    if (s.focused) {
        if (Key(VK_LEFT)) v = Max(lo, v - (hi - lo) * 0.05f);
        if (Key(VK_RIGHT)) v = Min(hi, v + (hi - lo) * 0.05f);
    }
    float x = track.x0 + track.W() * (hi > lo ? (v - lo) / (hi - lo) : 0);
    float cy = (r.y0 + r.y1) * 0.5f;
    Fill({track.x0, cy - 2, track.x1, cy + 2}, theme.press, 2);
    Fill({track.x0, cy - 2, x, cy + 2}, theme.accent, 2);
    float k = Animate(id, s.held ? 9.0f : s.hot ? 8.5f : 7.5f, 24);
    Rect knob{x - k, cy - k, x + k, cy + k};
    Shadow(knob.Offset(0, 1), k, 4, theme.shadow);
    Fill(knob, theme.dark ? Rgb(0xF4F5F8) : Rgb(0xFFFFFF), k);
    Fill(knob.Inset(4), theme.accent, k);
    FocusRing(*this, s, knob, k);
    if (v != old) Redraw();
    return v != old;
}

bool Ui::Segmented(Rect r, Id id, const Str* items, int count, int& selected) {
    Box(r, theme.hover, theme.border, 5);
    Rect in = r.Inset(2);
    float w = in.W() / Max(count, 1);
    float x = Animate(id, (float)selected, 20) * w + in.x0;
    Rect pill{x, in.y0, x + w, in.y1};
    Shadow(pill.Offset(0, 1), 4, 3, Fade(theme.shadow, 0.5f));
    Box(pill, theme.dark ? Mix(theme.raised, Rgb(0xFFFFFF), 0.08f) : theme.raised, theme.border, 4);
    bool changed = false;
    for (int i = 0; i < count; i++) {
        Rect c{in.x0 + w * i, in.y0, in.x0 + w * (i + 1), in.y1};
        Signal s = Interact(id + 2 + (u64)i * 2, c, true);
        if (s.clicked && selected != i) { selected = i; changed = true; Redraw(); }
        FocusRing(*this, s, c.Inset(2), 5);
        Text(c.Inset(6, 0), items[i], {i == selected ? Font::Semibold : Font::Text, 12.5f},
             i == selected || s.hot ? theme.text : theme.muted, Align::Center);
    }
    return changed;
}

void Ui::Progress(Rect r, float t, Color c) {
    float rad = r.H() * 0.5f;
    Fill(r, theme.press, rad);
    float w = r.W() * Clamp(t, 0.0f, 1.0f);
    if (w > 0) Fill({r.x0, r.y0, r.x0 + Max(w, r.H()), r.y1}, c, rad);
}

void Ui::Tooltip(const Signal& s, Id, Str text) {
    if (!s.hot || text.empty()) return;
    st->tip_len = Min((int)text.size(), (int)ARRAYSIZE(st->tip));
    memcpy(st->tip, text.data(), st->tip_len * sizeof(wchar_t));
}

Rect Ui::TitleBar(Rect& r, wchar_t glyph, Str title) {
    Rect bar = r.CutTop(ux::Title);
    Fill(bar, theme.window);
    Fill({bar.x0, bar.y1 - 1, bar.x1, bar.y1}, theme.border);
    CaptionArea(bar);
    CaptionButtons(bar);
    bar.CutLeft(ux::Pad);
    Icon(bar.CutLeft(16), glyph, 13, theme.accent);
    bar.CutLeft(ux::Gap);
    Text(bar.CutLeft(Min(TextWidth(title, ux::Strong) + 1, bar.W())), title, ux::Strong, theme.text);
    return bar;
}

Rect Ui::StatusBar(Rect& r) {
    Rect bar = r.CutBottom(ux::Status);
    Fill(bar, theme.window);
    Fill({bar.x0, bar.y0, bar.x1, bar.y0 + 1}, theme.border);
    return bar.Inset(ux::Pad, 0);
}

void Ui::Empty(Rect r, wchar_t glyph, Str title, Str detail) {
    Rect c = r.Center(Min(r.W() - 20, 420.0f), 90);
    Icon(c.CutTop(42), glyph, 26, theme.faint);
    Text(c.CutTop(24), title, {Font::Semibold, 13}, theme.text, Align::Center);
    Text(c.CutTop(20), detail, ux::Note, theme.muted, Align::Center);
}

bool Ui::Splitter(Rect h, Id id, float& value, float lo, float hi, bool vertical) {
    Signal s = Interact(id, h);
    if (s.pressed) st->grab = value;
    if (s.hot || s.held) SetCursor(vertical ? Cursor::SizeNS : Cursor::SizeWE);
    float old = value;
    if (s.held) value = Clamp(st->grab + (vertical ? mouse.y - st->press_pos.y : mouse.x - st->press_pos.x), lo, hi);
    float t = Animate(id, s.held ? 1.0f : s.hot ? 0.6f : 0.0f, 20);
    if (t > 0.01f) Fill(vertical ? h.Center(h.W(), 2) : h.Center(2, h.H()), Fade(theme.accent, t));
    if (value != old) Redraw();
    return value != old;
}

bool Ui::Section(Rect r, Str title, wchar_t glyph, bool& open) {
    Id id = MakeId(title);
    Signal s = Interact(id, r, true);
    if (s.clicked) { open = !open; Redraw(); }
    if (s.hot) Fill(r, theme.hover);
    FocusRing(*this, s, r.Inset(2), 2);
    Color fg = s.hot ? theme.text : theme.muted;
    Rect in = r.Inset(8, 0);
    Icon(in.CutLeft(14), glyph, 13, fg);
    in.CutLeft(8);
    Icon(in.CutRight(12), open ? icon::ChevronDown : icon::ChevronRight, 8, theme.faint);
    Text(in, title, {Font::Text, 12}, fg);
    return s.clicked;
}

float Ui::KeyCaps(Rect r, Str keys) {
    float start = r.x1;
    while (!keys.empty()) {     // right to left
        size_t bar = keys.rfind(L'|');
        Str k = bar == Str::npos ? keys : keys.substr(bar + 1);
        keys = bar == Str::npos ? Str{} : keys.substr(0, bar);
        float w = TextWidth(k, {Font::Text, 11}) + 10;
        Rect cap = r.CutRight(w).Center(w, 17);
        r.CutRight(4);
        Fill(cap, theme.press, 3);
        Text(cap, k, {Font::Text, 11}, theme.muted, Align::Center);
    }
    return start - r.x1;
}

// ----------------------------------------------------------------- scrolling
static Rect ThumbRect(Rect view, double content, double pos, double& range, float& travel) {
    float h = view.H() - 8;
    float th = Clamp((float)(h * (view.H() / content)), 28.0f, h);
    range = content - view.H();
    travel = h - th;
    float y = view.y0 + 4 + (float)(pos / range) * travel;
    return {view.x1 - 14, y, view.x1, y + th};
}

void Ui::BeginScroll(Rect view, Id id, double content, Scroll& s) {
    double maxp = Max(0.0, content - view.H());
    Input& in = st->in;
    if (view.Contains(mouse) && !LayerBlocked(*this) && in.wheel != 0) {
        s.target -= in.wheel * 84;
        if (in.wheel_precise) s.pos = s.target;     // touchpads already send smooth deltas
        in.wheel = 0;
    }
    if (maxp > 0) {
        // The bar interacts before the content so it wins overlapping clicks; it is drawn in EndScroll.
        double range;
        float travel;
        Rect thumb = ThumbRect(view, content, Clamp(s.pos, 0.0, maxp), range, travel);
        Rect bar{view.x1 - 14, view.y0, view.x1, view.y1};
        Signal sig = Interact(id, bar);
        if (sig.pressed) {
            bool on = mouse.y >= thumb.y0 && mouse.y < thumb.y1;
            s.grab = on ? mouse.y - thumb.y0 : thumb.H() * 0.5f;
        }
        if (sig.held && travel > 0) s.pos = s.target = (double)((mouse.y - s.grab - view.y0 - 4) / travel) * range;
        Animate(id, sig.held || sig.hot ? 1.0f : 0.0f, 20);
    }
    s.target = Clamp(s.target, 0.0, maxp);
    s.pos = Clamp(s.pos, 0.0, maxp);
    double d = s.target - s.pos;
    if (fabs(d) < 0.4 || !animations) s.pos = s.target;
    else {
        s.pos += d * (1 - exp(-26.0 * dt));
        st->animating = true;
    }
    PushClip(view);
}

void Ui::EndScroll(Rect view, Id id, double content, Scroll& s) {
    if (content > view.H()) {
        double range;
        float travel;
        Rect t = ThumbRect(view, content, s.pos, range, travel);
        AnimVal* a = st->anims.Find(id);
        float wide = a ? a->v : 0;
        float w = 3 + 4 * wide;
        Fill({view.x1 - 4 - w, t.y0, view.x1 - 4, t.y1}, Fade(theme.muted, 0.45f + 0.35f * wide), w * 0.5f);
    }
    PopClip();
}

void Ui::ScrollTo(Scroll& s, double top, double bottom, float view_h) {
    if (top < s.target) s.target = top;
    if (bottom > s.target + view_h) s.target = bottom - view_h;
    Redraw();
}

// -------------------------------------------------------------- table header
int Ui::TableHeader(Rect r, Id id, Column* cols, int count, int sort_col, bool asc) {
    int clicked = -1;
    float rest = 0;
    for (int i = 1; i < count; i++) rest += cols[i].width;
    cols[0].width = Max(cols[0].min_width, r.W() - rest);
    float x = r.x0;
    for (int i = 0; i < count; i++) {
        Rect c{x, r.y0, x + cols[i].width, r.y1};
        x = c.x1;
        if (i + 1 < count) {
            // Dragging the line left of a fixed column resizes that column; the first absorbs the change.
            Column& next = cols[i + 1];
            float inv = -next.width;
            Id sid = id + 100 + (u64)i * 2;
            if (Splitter({c.x1 - 4, c.y0 + 6, c.x1 + 4, c.y1 - 6}, sid, inv, -480, -next.min_width)) next.width = -inv;
            Fill({c.x1 - 0.5f, c.y0 + 5, c.x1 + 0.5f, c.y1 - 5}, theme.border);
        }
        Signal s = Interact(id + 2 + (u64)i * 2, c);
        if (s.hot) Fill(c, theme.hover);
        if (s.clicked) clicked = i;
        Rect t = c.Inset(8, 0);
        Color fg = i == sort_col ? theme.text : theme.muted;
        if (i == sort_col) {
            float tw = Min(TextWidth(cols[i].title, {Font::Text, 11.5f}), t.W() - 14);
            Rect ic = cols[i].align == Align::Right ? Rect{t.x1 - tw - 16, t.y0, t.x1 - tw - 4, t.y1}
                                                    : Rect{t.x0 + tw + 4, t.y0, t.x0 + tw + 16, t.y1};
            Icon(ic, asc ? icon::ChevronUp : icon::ChevronDown, 8, theme.accent);
        }
        Text(t, cols[i].title, {Font::Text, 11.5f}, fg, cols[i].align);
    }
    return clicked;
}

// ---------------------------------------------------------------- text field
bool ClipboardOpen(HWND owner) {
    for (int i = 0; i < 12; i++) { if (OpenClipboard(owner)) return true; Sleep(10); }
    return false;
}
static const wchar_t kClipBusy[] = L"Another program is using the clipboard. Try again";

bool Ui::SetClipboard(Str s) {
    if (!ClipboardOpen(hwnd)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t))) {
        wchar_t* p = (wchar_t*)GlobalLock(h);
        memcpy(p, s.data(), s.size() * sizeof(wchar_t));
        p[s.size()] = 0;
        GlobalUnlock(h);
        ok = SetClipboardData(CF_UNICODETEXT, h);
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

static void PushUndo(UiState& s, const TextBuf& b, bool typing) {
    if (b.secret) return;
    if (typing && s.undo_typing && s.undo_at == s.undo.n) return;   // one step per run of typing
    s.undo_typing = typing;
    while (s.undo.n > s.undo_at) free(s.undo[--s.undo.n].text);
    if (s.undo.n == 64) { free(s.undo[0].text); s.undo.Remove(0); }
    Undo u{(wchar_t*)malloc((b.len + 1) * sizeof(wchar_t)), b.len, s.caret};
    if (!u.text) return;
    memcpy(u.text, b.data, b.len * sizeof(wchar_t));
    s.undo.Push(u);
    s.undo_at = s.undo.n;
}

static bool ReplaceSel(UiState& s, TextBuf& b, Str ins, bool typing) {
    int a = Min(s.caret, s.anchor), z = Max(s.caret, s.anchor);
    int n = Min((int)ins.size(), b.cap - 1 - (b.len - (z - a)));
    if (a == z && n <= 0) return false;
    PushUndo(s, b, typing);
    memmove(b.data + a + n, b.data + z, (b.len - z) * sizeof(wchar_t));
    memcpy(b.data + a, ins.data(), n * sizeof(wchar_t));
    b.len += n - (z - a);
    b.data[b.len] = 0;
    s.caret = s.anchor = a + n;
    return true;
}

static bool IsWord(wchar_t c) { return c == L'_' || IsCharAlphaNumericW(c); }
static int StepChar(const TextBuf& b, int i, int dir) {
    i = Clamp(i + dir, 0, b.len);
    if (i > 0 && i < b.len && (b.data[i] & 0xFC00) == 0xDC00 && (b.data[i - 1] & 0xFC00) == 0xD800) i += dir;
    return i;
}
static int StepWord(const TextBuf& b, int i, int dir) {
    if (dir > 0) {
        while (i < b.len && IsWord(b.data[i])) i++;
        while (i < b.len && !IsWord(b.data[i])) i++;
    } else {
        while (i > 0 && !IsWord(b.data[i - 1])) i--;
        while (i > 0 && IsWord(b.data[i - 1])) i--;
    }
    return i;
}

void Ui::Insert(Id field, TextBuf& b, Str text) {
    UiState& s = *st;
    if (s.edited != field) s.caret = s.anchor = b.len;
    s.caret = Clamp(s.caret, 0, b.len);
    s.anchor = Clamp(s.anchor, 0, b.len);
    ReplaceSel(s, b, text, false);
    Focus(field, s.caret, s.caret);
    Redraw();
}

bool Ui::TextField(Rect r, Id id, TextBuf& b, Str placeholder, wchar_t glyph, bool flat) {
    UiState& s = *st;
    TextStyle ts{};
    if (s.focus == id) s.ring = false;     // Enter and Space belong to the text, not to a "press" of the field
    Signal sig = Interact(id, r, true);
    bool focus = s.focus == id, changed = false;
    if (sig.hot || sig.held) SetCursor(Cursor::Text);

    // What it looks like, which for a password says no more than how long it is.
    wchar_t dots[256];
    if (b.secret) for (int i = 0; i < Min(b.len, 256); i++) dots[i] = L'\u25CF';
    auto look = [&](int n) { return b.secret ? Str{dots, (size_t)Min(n, 256)} : Str{b.data, (size_t)n}; };
    Rect in = r.Inset(10, 0);
    Rect ic{};
    if (glyph) { ic = in.CutLeft(14); in.CutLeft(8); }

    if (focus && s.edit != id) {        // just gained focus: select everything
        s.edit = s.edited = id;
        s.anchor = Min(s.sel_from, b.len);
        s.caret = s.sel_to < 0 ? b.len : Min(s.sel_to, b.len);
        s.sel_from = 0;
        s.sel_to = -1;
        s.edit_scroll = 0;
        s.caret_time = time;
        while (s.undo.n) free(s.undo[--s.undo.n].text);
        s.undo_at = 0;
        s.undo_typing = false;
    }
    if (!focus && s.edit == id) s.edit = 0;

    if (focus) {
        s.typing_next = true;
        s.caret = Clamp(s.caret, 0, b.len);
        s.anchor = Clamp(s.anchor, 0, b.len);
        int old_caret = s.caret, old_anchor = s.anchor;

        if (sig.held) {
            float px = mouse.x - in.x0 + s.edit_scroll, x = 0;
            int at = b.len;
            FontInst* f = GetFont(ts.font, ts.size * scale);
            for (size_t i = 0; i < look(b.len).size();) {
                int start = (int)i;
                float adv = GetChar(f, NextCp(look(b.len), i)).advance / scale;
                if (px < x + adv * 0.5f) { at = start; break; }
                x += adv;
            }
            if (sig.pressed && sig.double_clicked) {
                s.anchor = at;
                while (s.anchor > 0 && IsWord(b.data[s.anchor - 1])) s.anchor--;
                s.caret = at;
                while (s.caret < b.len && IsWord(b.data[s.caret])) s.caret++;
                s.latched = true;      // keep the word selected until the button is released
            } else if (!s.latched) {
                s.caret = at;
                if (sig.pressed && !(ModsDown() & ModShift)) s.anchor = at;
            }
        }

        for (int i = 0; i < s.in.keys.n; i++) {
            KeyPress k = s.in.keys[i];
            bool shift = k.mods & ModShift, ctrl = k.mods & ModCtrl, used = true;
            if (k.mods & ModAlt) continue;
            auto move = [&](int to) { s.caret = to; if (!shift) s.anchor = to; s.undo_typing = false; };
            switch (k.vk) {
            case VK_LEFT:
                if (!shift && !ctrl && s.caret != s.anchor) move(Min(s.caret, s.anchor));
                else move(ctrl ? StepWord(b, s.caret, -1) : StepChar(b, s.caret, -1));
                break;
            case VK_RIGHT:
                if (!shift && !ctrl && s.caret != s.anchor) move(Max(s.caret, s.anchor));
                else move(ctrl ? StepWord(b, s.caret, 1) : StepChar(b, s.caret, 1));
                break;
            case VK_HOME: move(0); break;
            case VK_END: move(b.len); break;
            case VK_BACK:
                if (s.caret == s.anchor) s.anchor = ctrl ? StepWord(b, s.caret, -1) : StepChar(b, s.caret, -1);
                changed |= ReplaceSel(s, b, {}, false);
                break;
            case VK_DELETE:
                if (s.caret == s.anchor) s.anchor = ctrl ? StepWord(b, s.caret, 1) : StepChar(b, s.caret, 1);
                changed |= ReplaceSel(s, b, {}, false);
                break;
            case 'A': if (ctrl) { s.anchor = 0; s.caret = b.len; } else used = false; break;
            case 'C': case 'X':
                if (!ctrl) { used = false; break; }
                if (s.caret != s.anchor && !b.secret) {
                    int a = Min(s.caret, s.anchor), z = Max(s.caret, s.anchor);
                    if (!SetClipboard(b.View().substr(a, z - a))) Toast(kClipBusy, icon::Info);
                    else if (k.vk == 'X') changed |= ReplaceSel(s, b, {}, false);
                }
                break;
            case 'V':
                if (!ctrl) { used = false; break; }
                if (!ClipboardOpen(hwnd)) Toast(kClipBusy, icon::Info);
                else {
                    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                        if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) {
                            size_t n = 0, max = GlobalSize(h) / sizeof(wchar_t);
                            while (n < max && p[n] >= 32) n++;      // single line: stop at the first control character
                            changed |= ReplaceSel(s, b, {p, n}, false);
                            GlobalUnlock(h);
                        }
                    }
                    CloseClipboard();
                }
                break;
            case 'Z': case 'Y': {
                if (!ctrl) { used = false; break; }
                bool redo = k.vk == 'Y' || shift;
                if (!redo && s.undo_at > 0) {
                    if (s.undo_at == s.undo.n) { s.undo_typing = false; PushUndo(s, b, false); s.undo_at--; }
                    s.undo_at--;
                } else if (redo && s.undo_at + 1 < s.undo.n) s.undo_at++;
                else break;
                Undo u = s.undo[s.undo_at];
                b.Set({u.text, (size_t)u.len});
                s.caret = s.anchor = u.caret;
                s.undo_typing = false;
                changed = true;
                break;
            }
            default: used = false;
            }
            if (used) s.in.keys.Remove(i--);
        }
        for (wchar_t c : s.in.chars) if (c >= 32 && c != 127) changed |= ReplaceSel(s, b, {&c, 1}, true);
        s.in.chars.Clear();
        if (s.caret != old_caret || s.anchor != old_anchor || changed) { s.caret_time = time; Redraw(); }
    }

    float on = Animate(id, focus ? 1.0f : 0.0f, 24);
    if (!flat) Box(r, Mix(theme.hover, theme.panel, on), Mix(theme.border, theme.accent, on), 4);
    else if (on > 0.01f) Fill({r.x0, r.y1 - 1, r.x1, r.y1}, Fade(theme.accent, on));
    if (sig.hot && !focus) Fill(r, theme.hover, flat ? 0.0f : 4.0f);
    if (glyph) Icon(ic, glyph, 13, focus ? theme.accent : theme.muted);

    PushClip(in.Inset(-1, 0));
    if (!b.len) Text(in, placeholder, ts, theme.faint);
    float scroll = 0;
    if (focus) {
        float cx = TextWidth(look(s.caret), ts), full = TextWidth(look(b.len), ts);
        if (cx - s.edit_scroll > in.W() - 2) s.edit_scroll = cx - in.W() + 2;
        if (cx < s.edit_scroll) s.edit_scroll = cx;
        s.edit_scroll = Clamp(s.edit_scroll, 0.0f, Max(0.0f, full - in.W() + 2));
        scroll = s.edit_scroll;
        float cy = (r.y0 + r.y1) * 0.5f;
        if (s.caret != s.anchor) {
            float ax = TextWidth(look(s.anchor), ts);
            Fill({in.x0 + Min(ax, cx) - scroll, cy - 9, in.x0 + Max(ax, cx) - scroll, cy + 9}, Fade(theme.accent, 0.35f), 3);
        }
        UINT blink = GetCaretBlinkTime();
        double phase = blink == INFINITE ? 0 : (time - s.caret_time) / (blink / 1000.0);
        if (((long long)phase & 1) == 0 && s.window_active)
            Fill({in.x0 + cx - scroll, cy - 8, in.x0 + cx - scroll + 1.5f, cy + 8}, theme.accent);
        if (blink != INFINITE && s.window_active) WakeIn((1 - (phase - floor(phase))) * blink / 1000.0 + 0.001);
        s.ime_pos = {in.x0 + cx - scroll, cy - 8};
    }
    float tw = b.len ? TextWidth(look(b.len), ts) + 1 : 0;
    // Scroll the text when editing; ellipsize it when not.
    Text(focus ? Rect{in.x0 - scroll, in.y0, in.x0 - scroll + tw, in.y1} : in, look(b.len), ts, theme.text);
    PopClip();
    return changed;
}

// ----------------------------------------------------------------- title bar
void Ui::CaptionArea(Rect r) { st->caption = r; }

void Ui::CaptionButtons(Rect& bar) {
    bool zoomed = IsZoomed(hwnd);
    Color fg = st->window_active ? theme.text : theme.faint;
    PushId(0xCA97);
    int layer = st->layer;
    if (st->menu && st->modal) st->layer = 1;       // these also work while a question is open
    st->buttons = bar;
    for (int i = 0; i < 3; i++) {
        Rect r = bar.CutRight(42);
        Id id = MakeId((u64)i);
        Signal s = Interact(id, r);
        float h = Animate(id, s.hot ? 1.0f : 0.0f, 26);
        Color c = fg;
        if (i == 0) {
            Fill(r, Fade(s.held ? Rgb(0xB3271E) : Rgb(0xC42B1C), h));
            c = Mix(fg, Rgb(0xFFFFFF), h);
        } else Fill(r, Fade(s.held ? theme.press : theme.hover, h));
        Icon(r, i == 0 ? icon::Close : i == 1 ? (zoomed ? icon::Restore : icon::Maximize) : icon::Minimize, 10, c);
        if (i == 1) st->max_button = r;
        if (s.clicked) {
            if (i == 0) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            else PostMessageW(hwnd, WM_SYSCOMMAND, i == 2 ? SC_MINIMIZE : zoomed ? SC_RESTORE : SC_MAXIMIZE, 0);
        }
    }
    st->buttons.x0 = bar.x1;
    st->layer = layer;
    PopId();
}

} // namespace haft
