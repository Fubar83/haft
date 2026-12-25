// A starting point for an app that follows docs/UX.md: side panel, title strip, a list with a filter, status bar, commands.
// Replace the notes with what your app is about.
#include "haft.h"
#include <stdio.h>
using namespace haft;

constexpr int kDown = 0x28, kUp = 0x26, kEnter = 0x0D, kEsc = 0x1B, kF1 = 0x70, kDel = 0x2E;

struct Note { wchar_t text[64]; bool gone; };
static Note g_notes[] = {{L"Water the plants"}, {L"Call the dentist"}, {L"Return the book"}, {L"Buy a birthday present"}, {L"Fix the bicycle"}};
static int g_undo[64], g_undo_n;
static bool g_side = true;
static int g_cursor;
static wchar_t g_filter_text[64];
static TextBuf g_filter{g_filter_text, 64};
static PaletteState g_pal;
static Scroll g_scroll;
constexpr Id kCommands = 0xC0117, kFilter = 0xF117;

// Every action is one entry here. The list on F1, the keys and the buttons all come from it.
enum Cmd { cCommands, cFind, cDelete, cUndo, cSide, cBigger, cSmaller, cTheme };
struct CmdInfo { Cmd id; wchar_t icon; const wchar_t* name; const wchar_t* keys; int vk; u32 mods; };
static const CmdInfo kCmds[] = {
    {cCommands, icon::Bolt, L"Show all commands", L"F1", kF1, 0},
    {cFind, icon::Filter, L"Filter", L"Ctrl+F", 'F', ModCtrl},
    {cDelete, icon::Delete, L"Delete", L"Del", kDel, 0},
    {cUndo, icon::Undo, L"Undo", L"Ctrl+Z", 'Z', ModCtrl},
    {cSide, icon::Sidebar, L"Toggle side panel", L"Ctrl+B", 'B', ModCtrl},
    {cBigger, icon::ZoomIn, L"Larger interface", L"Ctrl +", 0xBB, ModCtrl},
    {cSmaller, icon::ZoomOut, L"Smaller interface", L"Ctrl -", 0xBD, ModCtrl},
    {cTheme, icon::Palette, L"Next theme", nullptr, 0, 0},
};

static Arr<int> Shown() {
    static Arr<int> v;
    v.Clear();
    for (int i = 0; i < (int)(sizeof g_notes / sizeof *g_notes); i++)
        if (!g_notes[i].gone && FuzzyMatch(g_notes[i].text, g_filter.View()) >= 0) v.Push(i);
    return v;
}

static void Exec(Ui& ui, Cmd c) {
    switch (c) {
    case cCommands: ui.OpenPalette(kCommands, g_pal); break;
    case cFind: ui.Focus(kFilter); break;
    case cDelete: {
        Arr<int> v = Shown();
        if (g_cursor >= v.n || g_undo_n == 64) break;
        g_notes[v[g_cursor]].gone = true;       // no question: it can be undone, and that it is gone can be seen
        g_undo[g_undo_n++] = v[g_cursor];
        break;
    }
    case cUndo: if (g_undo_n) g_notes[g_undo[--g_undo_n]].gone = false; else ui.Toast(L"Nothing to undo", icon::Info); break;
    case cSide: g_side = !g_side; break;
    case cBigger: ui.SetZoom(ui.GetZoom() + 0.1f); break;
    case cSmaller: ui.SetZoom(ui.GetZoom() - 0.1f); break;
    case cTheme: ui.SetTheme(ThemeMode(((int)ui.GetTheme() + 1) % (int)ThemeMode::Count)); break;
    }
    ui.Redraw();
}

static void Commands(Ui& ui) {
    if (!ui.IsOpen(kCommands)) return;
    static Arr<PaletteItem> items;
    static Arr<Cmd> ids;
    items.Clear();
    ids.Clear();
    for (const CmdInfo& c : kCmds) {
        u64 marks = 0;
        if (FuzzyMatch(c.name, g_pal.query.View(), &marks) < 0) continue;
        items.Push({c.icon, 0, c.name, {}, c.keys, marks});
        ids.Push(c.id);
    }
    int i = ui.Palette(kCommands, g_pal, L"Type a command", items.data, items.n);
    if (i >= 0) Exec(ui, ids[i]);
}

static void List(Ui& ui, Rect r) {
    const Theme& th = ui.theme;
    Arr<int> v = Shown();
    if (ui.Key(kDown)) { g_cursor++; ui.ScrollTo(g_scroll, g_cursor * ux::Row, (g_cursor + 1) * ux::Row, r.H()); }
    if (ui.Key(kUp)) { g_cursor--; ui.ScrollTo(g_scroll, g_cursor * ux::Row, (g_cursor + 1) * ux::Row, r.H()); }
    g_cursor = Clamp(g_cursor, 0, Max(0, v.n - 1));
    if (!v.n) {
        if (g_filter.len) ui.Empty(r, icon::Filter, L"Nothing fits the filter", L"Press Esc to show everything.");
        else ui.Empty(r, icon::Check, L"All done", L"Ctrl+Z brings back what was deleted.");
        return;
    }
    Id id = ui.MakeId(L"list");
    double h = v.n * (double)ux::Row;
    ui.BeginScroll(r, id, h, g_scroll);
    for (int i = Max(0, (int)(g_scroll.pos / ux::Row)); i < v.n; i++) {     // only what is in view
        float y = r.y0 + (float)(i * (double)ux::Row - g_scroll.pos);
        if (y > r.y1) break;
        Rect row{r.x0, y, r.x1, y + ux::Row};
        Signal s = ui.Interact(id + 2 + (u64)v[i] * 2, row);
        if (s.pressed) { g_cursor = i; ui.Focus(0); }
        if (i == g_cursor) ui.Fill(row, th.selection); else if (s.hot) ui.Fill(row, th.hover);
        Rect in = row.Inset(ux::Pad, 0);
        ui.Icon(in.CutLeft(16), icon::Page, 13, th.muted);
        in.CutLeft(ux::Gap);
        ui.Text(in, g_notes[v[i]].text, ux::Body, th.text);
    }
    ui.EndScroll(r, id, h, g_scroll);
}

static void Frame(Ui& ui) {
    const Theme& th = ui.theme;
    if (!ui.AnyOpen()) for (const CmdInfo& c : kCmds) {
        if (c.vk && !(c.id == cDelete && ui.Typing()) && !(c.id == cUndo && ui.Typing()) && ui.Key(c.vk, c.mods)) Exec(ui, c.id);
    }
    Rect all = ui.window;
    ui.Fill(all, th.panel);
    Rect title = ui.TitleBar(all, icon::Check, L"Notes");
    if (ui.IconButton(title.CutRight(28).Center(26, 26), icon::Bolt, L"All commands (F1)")) Exec(ui, cCommands);
    if (g_side && ui.window.W() > ux::Narrow) {
        Rect side = all.CutLeft(200);
        ui.Fill(all.CutLeft(1), th.border);
        ui.Fill(side, th.side);
        static bool open = true;
        ui.Section(side.CutTop(ux::Row), L"Places", icon::Home, open);
        if (open) {
            Rect row = side.CutTop(ux::Row);
            ui.Fill(row, th.selection);         // where the user is
            ui.Text(row.Inset(30, 0), L"All notes", ux::Body, th.text);
        }
    }
    Rect bar = all.CutTop(ux::Bar);
    ui.Fill({bar.x0, bar.y1 - 1, bar.x1, bar.y1}, th.border);
    Str typed = ui.Typed();             // typing filters; the field picks the letters up in this frame
    if (typed.size() && typed[0] > ' ') ui.Focus(kFilter, g_filter.len, -1);
    if (ui.TextField(bar.Inset(4, 3), kFilter, g_filter, L"Filter (Ctrl+F)", icon::Search, true)) g_cursor = 0;
    if (ui.IsFocused(kFilter) && ui.Key(kEnter)) ui.Focus(0);
    if (!ui.AnyOpen() && ui.Key(kEsc)) { g_filter.Set({}); ui.Focus(0); }

    Rect status = ui.StatusBar(all);
    wchar_t b[64];
    int n = Shown().n;
    swprintf_s(b, n == 1 ? L"%d note" : L"%d notes", n);
    ui.Text(status, b, ux::Small, th.muted);
    List(ui, all);
    Commands(ui);
}

int __stdcall wWinMain(struct HINSTANCE__*, struct HINSTANCE__*, wchar_t*, int) {
    AppDesc app;
    app.title = L"Notes";
    app.width = 900;
    app.height = 600;
    app.frame = Frame;
    return Run(app);
}
