// Searchable menus, command palette, dialogs, toasts, fuzzy matching. All keyboard first.
#include "internal.h"

namespace haft {

// ------------------------------------------------------------ fuzzy matching
wchar_t FoldCase(wchar_t c) {
    if (c < 128) return c >= 'A' && c <= 'Z' ? wchar_t(c + 32) : c;
    return (wchar_t)(ULONG_PTR)CharLowerW((LPWSTR)(ULONG_PTR)c);
}

static bool WordStart(Str t, size_t i) {
    if (!i) return true;
    wchar_t p = t[i - 1], c = t[i];
    return p == ' ' || p == '\\' || p == '/' || p == '_' || p == '-' || p == '.' || p == '(' ||
           (p >= 'a' && p <= 'z' && c >= 'A' && c <= 'Z');
}

static int MatchFrom(Str t, Str q, size_t start, u64& marks) {
    int score = 0, run = 0;
    size_t j = start;
    marks = 0;
    for (size_t i = 0; i < q.size(); i++) {
        if (q[i] == ' ') { run = 0; continue; }
        wchar_t c = FoldCase(q[i]);
        size_t from = j;
        while (j < t.size() && FoldCase(t[j]) != c) j++;
        if (j == t.size()) return -1;
        run = j == from && i ? run + 1 : 0;
        score += 4 + run * 6 + (WordStart(t, j) ? 10 : 0);
        if (i) score -= Min((int)(j - from), 6);
        if (j < 64) marks |= 1ull << j;
        j++;
    }
    return Max(0, score * 4 - Min((int)t.size(), 100));    // prefer shorter names on ties
}

int FuzzyMatch(Str t, Str q, u64* out) {
    while (!q.empty() && q[0] == ' ') q.remove_prefix(1);
    if (out) *out = 0;
    if (q.empty()) return 0;
    wchar_t c = FoldCase(q[0]);
    int best = -1;
    for (size_t s = 0; s < t.size(); s++) {     // the greedy match from each possible start; keep the best
        if (FoldCase(t[s]) != c) continue;
        u64 m;
        int v = MatchFrom(t, q, s, m);
        if (v < 0) break;                       // later starts have even less text to work with
        if (v > best) { best = v; if (out) *out = m; }
    }
    return best;
}

// -------------------------------------------------------------- popup basics
bool Ui::IsOpen(Id id) const { return st->menu == id; }
bool Ui::AnyOpen() const { return st->menu != 0; }
void Ui::ClosePopup() { st->menu = 0; st->focus = 0; Redraw(); }

void Ui::OpenMenu(Id id, Vec2 at) {
    st->in.chars.Clear();       // the character of the key that opened it is not input for it
    st->in.skip_char = st->in.char_due;
    st->menu = id;
    st->menu_at = at;
    st->menu_sel = -1;
    st->menu_time = time;
    st->menu_fresh = true;
    st->modal = false;
    st->menu_scroll = {};
    st->menu_query.Set({});
    Focus(id ^ 0x5EA);
}

// Moves drawing to the popup layer and returns the opening animation's progress.
struct PopupScope {
    Ui& ui;
    int layer;
    Arr<Rect> clips;
    float t;
    PopupScope(Ui& u) : ui(u), layer(u.st->layer), clips(u.st->clips) {
        ui.st->clips = {};
        ui.st->layer = 1;
        t = ui.animations ? Clamp((float)((ui.time - ui.st->menu_time) / 0.09), 0.0f, 1.0f) : 1;
        if (t < 1) ui.st->animating = true;
        t = 1 - (1 - t) * (1 - t);
        ui.st->opacity = t;
    }
    // Also closes the popup when the user presses Escape, or clicks elsewhere unless it is a dialog. Returns true if dismissed.
    bool Finish(Rect r, bool done, bool ready = true) {
        UiState& s = *ui.st;
        bool outside = (s.in.pressed[0] || s.in.pressed[1]) && !r.Contains(ui.mouse) && !s.menu_fresh && !s.modal;
        bool dismissed = !done && ready && (ui.Key(VK_ESCAPE) || outside);
        s.menu_fresh = false;
        if (done || dismissed) ui.ClosePopup();
        s.opacity = 1;
        s.clips.Free();
        s.clips = clips;
        s.layer = layer;
        return dismissed;
    }
};

static void Panel(Ui& ui, Rect r) {
    ui.Shadow(r.Offset(0, 6), 6, 20, ui.theme.shadow);
    ui.Box(r, ui.theme.raised, ui.theme.dark ? Rgb(0xFFFFFF, 0.13f) : ui.theme.border, 5);
}

// ---------------------------------------------------------------------- menu
int Ui::Menu(Id id, const MenuItem* items, int count) {
    if (st->menu != id) return -1;
    PopupScope p(*this);
    constexpr float kRowH = 25, kSep = 7;
    bool search = count > 6;
    Str query = st->menu_query.View();

    float w = 200, h = search ? 38.0f : 8.0f;
    int shown = 0;
    for (int i = 0; i < count; i++) {
        float tw = TextWidth(items[i].text) + 62;
        for (Str k = items[i].shortcut; !k.empty();) {
            size_t bar = k.find(L'|');
            tw += TextWidth(k.substr(0, bar), {Font::Text, 11}) + 14;
            k = bar == Str::npos ? Str{} : k.substr(bar + 1);
        }
        w = Max(w, tw);
        bool vis = query.empty() || (!items[i].separator && FuzzyMatch(items[i].text, query) >= 0);
        if (vis) { h += items[i].separator ? kSep : kRowH; shown++; }
    }
    if (!shown) h += kRowH;
    float x = st->menu_at.x, y = st->menu_at.y;
    float all = h - (search ? 38.0f : 8.0f);        // of the list
    h = Min(h, window.H() - 12);
    if (x + w > window.x1 - 6) x = Max(6.0f, x - w);
    if (y + h > window.y1 - 6) y = Max(6.0f, window.y1 - 6 - h);
    Rect r = Rect{x, y, x + w, y + h}.Offset(0, -5 * (1 - p.t));
    Panel(*this, r);
    Rect in = r.Inset(4);

    if (search) {
        if (TextField(in.CutTop(26), id ^ 0x5EA, st->menu_query, L"Search\u2026", icon::Search, true)) { st->menu_sel = -1; Redraw(); }
        in.CutTop(4);
        query = st->menu_query.View();
    }
    auto usable = [&](int i) {
        return !items[i].separator && !items[i].disabled && (query.empty() || FuzzyMatch(items[i].text, query) >= 0);
    };
    if (st->menu_sel < 0 && !query.empty())
        for (int i = 0; i < count && st->menu_sel < 0; i++) if (usable(i)) st->menu_sel = i;
    int step = Key(VK_DOWN) ? 1 : Key(VK_UP) ? -1 : 0;
    if (step) {
        int at = st->menu_sel < 0 && step < 0 ? 0 : st->menu_sel;
        for (int k = 0; k < count; k++) {
            at = (at + step + count) % count;
            if (usable(at)) { st->menu_sel = at; break; }
        }
        double top = 0;
        for (int i = 0; i < st->menu_sel; i++) if (query.empty() || (!items[i].separator && FuzzyMatch(items[i].text, query) >= 0)) top += items[i].separator ? kSep : kRowH;
        ScrollTo(st->menu_scroll, top, top + kRowH, in.H());
    }
    int chosen = -1;
    if (Key(VK_RETURN) && st->menu_sel >= 0) chosen = st->menu_sel;

    Rect view = in;
    BeginScroll(view, id ^ 0x5C0, all, st->menu_scroll);
    in = Rect{in.x0, in.y0 - (float)st->menu_scroll.pos, all > view.H() + 1 ? in.x1 - 10 : in.x1, in.y0 - (float)st->menu_scroll.pos + all};
    if (!shown) Text(in.CutTop(kRowH).Inset(10, 0), L"No matching commands", {}, theme.faint);
    for (int i = 0; i < count; i++) {
        const MenuItem& m = items[i];
        u64 marks = 0;
        if (!query.empty() && (m.separator || FuzzyMatch(m.text, query, &marks) < 0)) continue;
        if (m.separator) {
            Fill(in.CutTop(kSep).Center(w - 16, 1), theme.border);
            continue;
        }
        Rect row = in.CutTop(kRowH);
        Signal s = Interact(id + 2 + (u64)i * 2, row);
        if (s.hot && st->moved && st->menu_sel != i && !m.disabled) { st->menu_sel = i; Redraw(); }
        if (s.clicked && !m.disabled) chosen = i;
        bool sel = st->menu_sel == i;
        if (sel) Fill(row, theme.selection, 3);
        Color fg = m.disabled ? Fade(theme.faint, 0.6f) : theme.text;
        Rect c = row.Inset(8, 0);
        Rect ic = c.CutLeft(15);
        if (m.icon) Icon(ic, m.icon, 13, m.disabled ? fg : sel ? theme.text : theme.muted);
        c.CutLeft(9);
        if (!m.disabled) KeyCaps(c, m.shortcut);
        TextMarked(c, m.text, {}, fg, marks, theme.accent);
    }
    EndScroll(view, id ^ 0x5C0, all, st->menu_scroll);
    p.Finish(r, chosen >= 0);
    return chosen;
}

// ------------------------------------------------------------------- palette
void Ui::OpenPalette(Id id, PaletteState& p, Str query) {
    p.query = {p.text, (int)ARRAYSIZE(p.text)};
    p.query.Set(query);
    p.scroll = {};
    p.sel = 0;
    p.changed = true;
    p.complete = p.stay = false;
    double since = st->menu == id ? st->menu_time : time;       // one that is open already does not fade in again
    OpenMenu(id, {});
    st->menu_time = since;
    Focus(id ^ 0x5EA, (int)query.size(), -1);
}

int Ui::Palette(Id id, PaletteState& p, Str placeholder, const PaletteItem* items, int count) {
    if (st->menu != id) return -1;
    PopupScope pop(*this);
    constexpr float kRowH = 27;
    float w = Min(620.0f, window.W() - 32);
    int rows = Clamp((int)((window.H() * 0.65f - 60) / kRowH), 3, 14);
    float list_h = Max(1, Min(count, rows)) * kRowH;
    float y = Max(40.0f, window.H() * 0.13f) - 8 * (1 - pop.t);
    Rect r{(window.W() - w) * 0.5f, y, (window.W() + w) * 0.5f, y + 46 + list_h};
    Fill(window, Rgb(0x000000, theme.dark ? 0.28f : 0.12f));
    Panel(*this, r);

    Rect in = r.Inset(5);
    p.changed = TextField(in.CutTop(32), id ^ 0x5EA, p.query, placeholder, icon::Search, true);
    in.CutTop(4);
    p.complete = Key(VK_TAB);
    if (p.changed) { p.sel = 0; p.scroll = {}; Redraw(); }

    int step = Key(VK_DOWN) ? 1 : Key(VK_UP) ? -1 : Key(VK_NEXT) ? rows - 1 : Key(VK_PRIOR) ? 1 - rows : 0;
    if (step && count) {
        bool one = step == 1 || step == -1;
        p.sel = one ? (p.sel + step + count) % count : Clamp(p.sel + step, 0, count - 1);
        ScrollTo(p.scroll, p.sel * (double)kRowH, (p.sel + 1) * (double)kRowH, list_h);
    }
    p.sel = Clamp(p.sel, 0, Max(0, count - 1));
    int chosen = Key(VK_RETURN) && count && !p.changed ? p.sel : -1;

    if (!count) Text(in.Inset(12, 0), L"Nothing found", {}, theme.faint);
    Rect view = in;
    double content = count * (double)kRowH;
    BeginScroll(view, id ^ 0x5C0, content, p.scroll);
    int first = Max(0, (int)(p.scroll.pos / kRowH)), last = Min(count, first + rows + 2);
    for (int i = first; i < last; i++) {
        const PaletteItem& m = items[i];
        float ry = view.y0 + (float)(i * (double)kRowH - p.scroll.pos);
        Rect row{view.x0, ry, view.x1, ry + kRowH};
        Signal s = Interact(id + 2 + (u64)i * 2, row);
        if (s.hot && st->moved && p.sel != i) { p.sel = i; Redraw(); }
        if (s.clicked) chosen = i;
        if (p.sel == i) Fill(row, theme.selection, 3);
        Rect c = row.Inset(10, 0);
        Rect ic = c.CutLeft(16);
        if (!m.image || Image(ic, m.image) != Img::Ready) if (m.icon) Icon(ic, m.icon, 13, p.sel == i ? theme.text : theme.muted);
        c.CutLeft(10);
        c.CutRight(KeyCaps(c, m.shortcut));
        float tw = Min(TextWidth(m.text) + 1, c.W());
        TextMarked(c.CutLeft(tw), m.text, {}, theme.text, m.marks, theme.accent);
        c.CutLeft(12);
        if (c.W() > 30) Text(c, m.detail, {Font::Text, 11.5f}, theme.faint, Align::Right);
    }
    EndScroll(view, id ^ 0x5C0, content, p.scroll);
    pop.Finish(r, chosen >= 0 && !p.stay);
    return chosen;
}

// -------------------------------------------------------------------- dialog
struct FormBody { float height; bool (*draw)(Ui& ui, Rect r, void* ctx); void* ctx; bool ready; };
// Draws any dialog and says what was answered.
static int Ask(Ui& ui, Id id, Str title, Str detail, Str confirm, TextBuf* field, bool danger, const Str* more, int more_n, Str no, Str problem, const FormBody* body = nullptr) {
    UiState& st = *ui.st;
    Theme& theme = ui.theme;
    const Rect window = ui.window;
    PopupScope pop(ui);
    int first = st.focusables.n;
    float w = Min(500.0f, window.W() - 32), h = 104 + (body ? body->height + 8 : field ? 40.0f : 0.0f);
    float y = Max(8.0f, Min(Max(40.0f, window.H() * 0.24f), window.H() - h - 8)) - 8 * (1 - pop.t);
    Rect r{(window.W() - w) * 0.5f, y, (window.W() + w) * 0.5f, y + h};
    ui.Fill(window, Rgb(0x000000, theme.dark ? 0.28f : 0.12f));
    Panel(ui, r);
    Rect in = r.Inset(16, 12);
    ui.Text(in.CutTop(22), title, {Font::Semibold, 13.5f}, theme.text);
    bool wrong = !problem.empty();
    ui.Text(in.CutTop(20), wrong ? problem : detail, {Font::Text, 12}, wrong ? theme.danger : theme.muted);
    if (field && !st.focus) { st.focus = id ^ 0x5EA; st.focus_set = true; }        // after a click beside it, typing goes on where it was
    if (field) {
        in.CutTop(8);
        ui.TextField(in.CutTop(30), id ^ 0x5EA, *field, {});
    }
    bool ok = false, cancel = false;
    if (body) { in.CutTop(8); ok = body->draw(ui, in.CutTop(body->height), body->ctx); }
    Rect row = in.CutBottom(28);
    ui.PushId(id);
    float bw = ui.TextWidth(confirm, {Font::Semibold, 12.5f}) + 34;
    if (danger) {
        Color keep = theme.accent, on = theme.on_accent;
        theme.accent = Rgb(0xC9303C);
        theme.on_accent = Rgb(0xFFFFFF);
        ok |= ui.Button(row.CutRight(Max(bw, 90.0f)), confirm, ButtonKind::Primary);
        theme.accent = keep;
        theme.on_accent = on;
    } else ok |= ui.Button(row.CutRight(Max(bw, 90.0f)), confirm, body && !body->ready ? ButtonKind::Normal : ButtonKind::Primary);
    row.CutRight(8);
    bool plain = no.empty() && !more_n;
    if (no.empty()) no = L"Cancel";
    cancel = ui.Button(row.CutRight(90), no);
    int other = 0;
    for (int i = 0; i < more_n; i++) {
        row.CutRight(8);
        if (ui.Button(row.CutRight(Max(ui.TextWidth(more[i], {Font::Semibold, 12.5f}) + 34, 90.0f)), more[i])) other = i + 2;
    }
    // A question may turn up by itself while the user is typing or clicking, so for a moment nothing counts.
    bool ready = !st.by_itself || ui.time - st.menu_time > 0.6;
    if (!ready) ui.WakeIn(0.6);
    bool letters = (more_n || !plain) && !field && !danger && !body;     // nothing is lost by one letter
    if (letters && ready) for (int k = 0; k < st.in.chars.n; k++) {
        wchar_t c = st.in.chars[k];
        c = FoldCase(c);
        for (int i = 0; i < more_n; i++) if (c == FoldCase(more[i][0])) other = i + 2;
        if (c == FoldCase(confirm[0])) ok = true;
        if (c == FoldCase(no[0])) cancel = true;
    }
    if (plain) ui.Text(row, L"Enter to confirm, Esc to cancel", {Font::Text, 11.5f}, theme.faint);
    ui.PopId();
    if (ui.Key(VK_RETURN)) ok = true;
    MoveFocus(ui, first);
    if (!ready) ok = cancel = other = 0;
    if (wrong) { ok = false; if (!body) other = 0; }
    if (body && !body->ready) ok = false;
    if (pop.Finish(r, ok || cancel || other, ready)) cancel = true;
    return other ? other : ok ? 1 : cancel ? 0 : -1;
}

void Ui::OpenDialog(Id id, TextBuf* field, int sel_to, bool by_itself) {
    OpenMenu(id, {});
    st->modal = true;
    st->edited = 0;
    st->by_itself = by_itself;
    if (by_itself) Attention();
    if (field) Focus(id ^ 0x5EA, 0, sel_to);
    else st->focus = 0;
}

int Ui::Dialog(Id id, Str title, Str detail, Str confirm, TextBuf* field, bool danger, const Str* more, int more_n, Str no, Str problem) {
    return st->menu == id ? Ask(*this, id, title, detail, confirm, field, danger, more, more_n, no, problem) : -1;
}

int Ui::Form(Id id, Str title, Str detail, Str confirm, float height, bool (*draw)(Ui&, Rect, void*), void* ctx, const Str* more, int more_n, Str problem, bool good) {
    FormBody body{height, draw, ctx, good};
    return st->menu == id ? Ask(*this, id, title, detail, confirm, nullptr, false, more, more_n, {}, problem, &body) : -1;
}

void Ui::OpenSignIn(Id id, TextBuf& name, TextBuf& word, bool by_itself) {
    word.secret = true;
    OpenDialog(id, &name, -1, by_itself);
    if (name.len) Focus(id ^ 0x5EB);
}

int Ui::SignIn(Id id, Str title, Str detail, TextBuf& name, TextBuf& word, bool& keep, Str confirm, Str keep_label) {
    struct Parts { Id id; TextBuf &name, &word; bool& keep; Str label; } parts{id, name, word, keep, keep_label};
    if (st->menu == id && !st->focus) Focus(id ^ 0x5EA, name.len);      // after a click beside it, typing goes on
    return Form(id, title, detail, confirm, 104, [](Ui& ui, Rect in, void* ctx) {
        Parts& p = *(Parts*)ctx;
        const Theme& th = ui.theme;
        TextStyle ts{Font::Text, 12};
        Rect line = in.CutTop(30);
        ui.Text(line.CutLeft(78), L"User name", ts, th.muted);
        ui.TextField(line, p.id ^ 0x5EA, p.name, {});
        in.CutTop(6);
        line = in.CutTop(30);
        ui.Text(line.CutLeft(78), L"Password", ts, th.muted);
        ui.TextField(line, p.id ^ 0x5EB, p.word, {});
        in.CutTop(8);
        line = in.CutTop(22);
        line.CutLeft(78);
        if (GetKeyState(VK_CAPITAL) & 1) ui.Text(line.CutRight(96), L"Caps Lock is on", ts, th.text, Align::Right);
        bool ok = ui.IsFocused(ui.MakeId(p.label)) && ui.Key(VK_RETURN);       // Space is for the box, Enter for all of it
        ui.Checkbox(line.CutLeft(Min(ui.TextWidth(p.label) + 30, line.W())), p.label, p.keep);
        if (ui.IsFocused(p.id ^ 0x5EA) && !p.word.len && ui.Key(VK_RETURN)) ui.Focus(p.id ^ 0x5EB);        // the name is only half of it
        return ok;
    }, &parts);
}

// --------------------------------------------------------------------- toast
void Ui::Toast(Str text, wchar_t glyph) {
    st->toast_len = Min((int)text.size(), (int)ARRAYSIZE(st->toast));
    memcpy(st->toast, text.data(), st->toast_len * sizeof(wchar_t));
    st->toast_icon = glyph;
    st->toast_time = time;
    Redraw();
}

void DrawToast(Ui& ui) {
    UiState& s = *ui.st;
    if (!s.toast_len) return;
    double age = ui.time - s.toast_time;
    double stay = 2.6 + Max(0, s.toast_len - 40) * 0.04;        // long ones take longer to read
    if (age > stay + 0.2) { s.toast_len = 0; return; }
    if (age < stay) ui.WakeIn(stay - age);
    float t = ui.Animate(0x70A57, age < stay ? 1.0f : 0.0f, 22, 0);
    if (age >= stay) s.animating = true;
    ui.BeginOverlay();
    s.opacity = t;
    Str text{s.toast, (size_t)s.toast_len};
    float w = Min(ui.TextWidth(text) + (s.toast_icon ? 48 : 28), ui.window.W() - 40);
    float cx = ui.window.W() * 0.5f, y = ui.window.y1 - 84 + 8 * (1 - t);
    Rect r{cx - w * 0.5f, y, cx + w * 0.5f, y + 32};
    Panel(ui, r);
    Rect in = r.Inset(13, 0);
    if (s.toast_icon) { ui.Icon(in.CutLeft(14), s.toast_icon, 13, ui.theme.accent); in.CutLeft(8); }
    ui.Text(in, text, {}, ui.theme.text);
    s.opacity = 1;
    ui.EndOverlay();
}

} // namespace haft
