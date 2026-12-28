// haft - a small, fast, immediate-mode UI library for Windows.
// All coordinates are DIPs (1/96 inch); drawing snaps to physical pixels.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

struct HWND__;

struct _ITEMIDLIST;

namespace haft {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using Id = u64;

// ---------------------------------------------------------------- containers
template <class T> T Min(T a, T b) { return a < b ? a : b; }
template <class T> T Max(T a, T b) { return a > b ? a : b; }
template <class T> T Clamp(T v, T lo, T hi) { return v < lo ? lo : v > hi ? hi : v; }
// Growable array for trivially copyable types. Call Free() when done.
template <class T> struct Arr {
    T* data = nullptr;
    int n = 0, cap = 0;
    T& operator[](int i) { return data[i]; }
    const T& operator[](int i) const { return data[i]; }
    T* begin() { return data; }
    T* end() { return data + n; }
    const T* begin() const { return data; }
    const T* end() const { return data + n; }
    void Reserve(int want) {
        if (want <= cap) return;
        int c = cap ? cap : 16;
        while (c < want) c += c / 2;
        T* p = (T*)realloc(data, sizeof(T) * c);
        if (!p) abort();
        data = p;
        cap = c;
    }
    T* Grow(int count) { Reserve(n + count); T* p = data + n; n += count; return p; }
    void Push(const T& v) { T copy = v; *Grow(1) = copy; }
    void Insert(int i, const T& v) { T copy = v; Grow(1); memmove(data + i + 1, data + i, sizeof(T) * (n - 1 - i)); data[i] = copy; }
    void Remove(int i) { memmove(data + i, data + i + 1, sizeof(T) * (n - i - 1)); n--; }
    void Clear() { n = 0; }
    void Free() { free(data); data = nullptr; n = cap = 0; }
};

// One shared sort for every element type, instead of a copy of std::sort for each. less(a, b) as usual; not stable.
template <class T, class F> void Sort(T* data, int n, F less) {
    qsort_s(data, n, sizeof(T), [](void* f, const void* a, const void* b) {
        F& lt = *(F*)f;
        return lt(*(const T*)a, *(const T*)b) ? -1 : lt(*(const T*)b, *(const T*)a) ? 1 : 0;
    }, &less);
}

// Non-owning UTF-16 text. Like std::wstring_view, but out-of-range substr clamps instead of throwing,
// which keeps the C++ exception runtime out of the binary.
struct Str {
    static constexpr size_t npos = ~(size_t)0;
    const wchar_t* p = nullptr;
    size_t n = 0;
    constexpr Str() = default;
    constexpr Str(const wchar_t* s, size_t len) : p(s), n(len) {}
    constexpr Str(const wchar_t* s) : p(s) { if (s) while (s[n]) n++; }
    constexpr const wchar_t* data() const { return p; }
    constexpr size_t size() const { return n; }
    constexpr bool empty() const { return !n; }
    constexpr wchar_t operator[](size_t i) const { return p[i]; }
    constexpr const wchar_t* begin() const { return p; }
    constexpr const wchar_t* end() const { return p + n; }
    constexpr void remove_prefix(size_t k) { p += k; n -= k; }
    Str substr(size_t at, size_t len = npos) const {
        if (at > n) at = n;
        return {p + at, len < n - at ? len : n - at};
    }
    size_t find(wchar_t c) const { for (size_t i = 0; i < n; i++) if (p[i] == c) return i; return npos; }
    size_t rfind(wchar_t c) const { for (size_t i = n; i--;) if (p[i] == c) return i; return npos; }
    friend bool operator==(Str a, Str b) { return a.n == b.n && !memcmp(a.p, b.p, a.n * sizeof(wchar_t)); }
};

// ------------------------------------------------------------------ geometry
struct Vec2 { float x = 0, y = 0; };

// Layout is "rect cut": carve pieces off a rectangle until nothing is left.
struct Rect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float W() const { return x1 - x0; }
    float H() const { return y1 - y0; }
    bool Contains(Vec2 p) const { return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1; }
    Rect CutLeft(float a) { Rect r{x0, y0, x0 + a, y1}; x0 += a; return r; }
    Rect CutRight(float a) { Rect r{x1 - a, y0, x1, y1}; x1 -= a; return r; }
    Rect CutTop(float a) { Rect r{x0, y0, x1, y0 + a}; y0 += a; return r; }
    Rect CutBottom(float a) { Rect r{x0, y1 - a, x1, y1}; y1 -= a; return r; }
    Rect Inset(float a) const { return {x0 + a, y0 + a, x1 - a, y1 - a}; }
    Rect Inset(float x, float y) const { return {x0 + x, y0 + y, x1 - x, y1 - y}; }
    Rect Offset(float x, float y) const { return {x0 + x, y0 + y, x1 + x, y1 + y}; }
    Rect Center(float w, float h) const {
        float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
        return {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f};
    }
    Rect Intersect(Rect b) const {
        Rect r{x0 > b.x0 ? x0 : b.x0, y0 > b.y0 ? y0 : b.y0, x1 < b.x1 ? x1 : b.x1, y1 < b.y1 ? y1 : b.y1};
        if (r.x1 < r.x0) r.x1 = r.x0;
        if (r.y1 < r.y0) r.y1 = r.y0;
        return r;
    }
};

struct Color { u8 r = 0, g = 0, b = 0, a = 0; };
constexpr Color Rgb(u32 hex, float a = 1) { return {u8(hex >> 16), u8(hex >> 8), u8(hex), u8(a * 255 + 0.5f)}; }
constexpr Color Fade(Color c, float a) { c.a = u8(c.a * a + 0.5f); return c; }
constexpr Color Mix(Color a, Color b, float t) {        // the fainter one gives less of its colour, or white at 5% would turn everything grey halfway
    float x = a.a * (1 - t), y = b.a * t, k = x + y > 0 ? y / (x + y) : t;
    auto m = [](u8 x, u8 y, float t) { return u8(x + (y - x) * t + 0.5f); };
    return {m(a.r, b.r, k), m(a.g, b.g, k), m(a.b, b.b, k), m(a.a, b.a, t)};
}

// --------------------------------------------------------------------- style
enum class Font : u8 { Text, Semibold, Mono, Icons, Count };
enum class Align : u8 { Left, Center, Right };
struct TextStyle { Font font = Font::Text; float size = 12.5f; };

// Sizes and text styles that all apps share, so that they look alike. What they are for is in docs/UX.md.
namespace ux {
constexpr float Title = 32, Bar = 30, Status = 25;              // the strips of a window
constexpr float RowSmall = 22, Row = 26, RowLarge = 32;
constexpr float Control = 30, Button = 28;
constexpr float Gap = 8, GapGroup = 20, Pad = 12;
constexpr float Narrow = 640;                                   // below this width side panels fold away
constexpr TextStyle Body{}, Strong{Font::Semibold, 12.5f}, Heading{Font::Semibold, 14}, Note{Font::Text, 12}, Small{Font::Text, 11.5f};
}

enum class ThemeMode : u8 { System, Light, Dark, Midnight, Ember, Count };
struct Theme {
    bool dark;
    Color window, side, panel, raised;  // title bar, side panels, content, popups
    Color border;
    Color hover, press;
    Color text, muted, faint;
    Color accent, on_accent, selection;
    Color danger, shadow;
};

// Glyphs from Segoe Fluent Icons / Segoe MDL2 Assets.
namespace icon {
constexpr wchar_t Add = 0xE710, Close = 0xE8BB, Minimize = 0xE921, Maximize = 0xE922, Restore = 0xE923;
constexpr wchar_t Back = 0xE72B, Forward = 0xE72A, Up = 0xE74A, Refresh = 0xE72C, Search = 0xE721;
constexpr wchar_t ChevronLeft = 0xE76B, ChevronRight = 0xE76C, ChevronDown = 0xE70D, ChevronUp = 0xE70E, Check = 0xE73E;
constexpr wchar_t Copy = 0xE8C8, OpenNew = 0xE8A7, Home = 0xE80F, Desktop = 0xE7F4, Download = 0xE896;
constexpr wchar_t Folder = 0xE8D5, Document = 0xE8A5, Page = 0xE7C3, Photo = 0xE8B9, Music = 0xE8D6;
constexpr wchar_t Video = 0xE714, Code = 0xE943, Zip = 0xF012, Settings = 0xE713, Drive = 0xEDA2;
constexpr wchar_t App = 0xECAA, List = 0xEA37, Palette = 0xE790, Speed = 0xEC4A, Lock = 0xE72E;
constexpr wchar_t Star = 0xE734, StarFill = 0xE735, More = 0xE712, Rename = 0xE8AC, Eject = 0xF847, Delete = 0xE74D, Cut = 0xE8C6;
constexpr wchar_t Paste = 0xE77F, Grid = 0xF0E2, Filter = 0xE71C, Info = 0xE946, Terminal = 0xE756, Eye = 0xE7B3;
constexpr wchar_t NewFolder = 0xE8F4, Sidebar = 0xE90C, SplitRight = 0xE90D, SplitDown = 0xE90E, History = 0xE81C;
constexpr wchar_t Network = 0xE968, Pc = 0xE977, NetDrive = 0xE8CE, Cloud = 0xE753;
constexpr wchar_t Layers = 0xE81E, ZoomIn = 0xE8A3, ZoomOut = 0xE71F, Bolt = 0xE945, FontSize = 0xE8E9, Undo = 0xE7A7;
}

// -------------------------------------------------------------------- widgets
struct Signal {
    bool hot, held, pressed, released, clicked, double_clicked, right_clicked, middle_clicked, focused;
};

struct Scroll { double pos = 0, target = 0; float grab = 0; };

// Caller-owned, fixed-capacity, null-terminated text.
struct TextBuf {
    wchar_t* data;
    int cap;
    int len = 0;
    bool secret = false;            // shown as dots, and never copied to the clipboard
    Str View() const { return {data, (size_t)len}; }
    void Set(Str s) {
        len = (int)s.size() < cap - 1 ? (int)s.size() : cap - 1;
        memmove(data, s.data(), len * sizeof(wchar_t));
        data[len] = 0;
    }
};

struct TabItem { u32 id; Str title; wchar_t icon; u64 image = 0; };
struct TabEvent {
    // Drag repeats while a tab is held outside its bar, then Drop fires once: dock it wherever the mouse is.
    enum Kind { None, Select, Close, New, Move, Drag, Drop } kind = None;
    int index = -1, to = -1;
};

// Shortcuts are drawn as key caps; separate alternatives with '|'.
struct MenuItem { wchar_t icon; Str text; Str shortcut; bool separator = false; bool disabled = false; };

struct PaletteItem { wchar_t icon; u64 image; Str text, detail, shortcut; u64 marks; };
struct PaletteState {
    wchar_t text[512];
    TextBuf query;
    Scroll scroll;
    int sel;
    bool changed;       // the query was edited this frame: rebuild the items
    bool complete;      // Tab was pressed
    bool stay;          // set to keep it open after choosing; cleared when it opens
};

enum class TabSpot : u8 { Here, Window, Outside };
struct WindowPlace { int x, y, w, h; bool max; };       // in pixels of the screen
enum class Img : u8 { Missing, Pending, Ready, Failed };

struct Column { Str title; float width; float min_width; Align align = Align::Left; };

enum class ButtonKind : u8 { Normal, Primary, Ghost };
enum Mods : u32 { ModNone = 0, ModCtrl = 1, ModShift = 2, ModAlt = 4 };

// A key with what is held down, for apps that let the user choose. vk 0 is none.
struct Hotkey { int vk = 0; u32 mods = 0; bool operator==(const Hotkey& o) const { return vk == o.vk && mods == o.mods; } };
Str KeyText(Hotkey k, wchar_t (&buf)[48], bool stored = false);     // as on the key caps: Ctrl+Shift+N. stored: the same on every keyboard, for settings
Hotkey KeyFrom(Str s);                          // back from what was stored
Str KeyProblem(Hotkey k);                       // why an app can't have it, such as a letter alone. Empty if it can
enum class Cursor : u8 { Arrow, Text, SizeWE, SizeNS, Hand };

struct Stats {
    float cpu_ms = 0;       // building the UI and submitting it to the GPU, excluding vsync wait
    float startup_ms = 0;   // process creation to first presented frame
    int quads = 0, draw_calls = 0;
    u32 frames = 0;
};

struct UiState;

// Files dragged over the window, from any program. While over is set, say each frame what dropping at ui.mouse would do.
enum class Effect : u8 { None, Copy, Move };
struct FileDrop {
    bool over;
    bool dropped;               // true for one frame, together with over
    bool own;                   // DragFiles is running
    bool right;                 // dragged with the right button
    bool copy_ok, move_ok;      // what the source allows
    Effect preferred;           // what it suggests, or None
    u32 mods;
    const wchar_t* paths;       // null-separated, ending with an empty string
    int count;                  // 0: content that is no file yet, such as a mail attachment. Pass it to SaveDrop
    Effect effect;              // yours to set
    wchar_t folder[1024];       // yours to set, for the text beside the pointer
    bool open;                  // yours to set: folder is a program, which DropInto starts with the files
};
int PathsToIds(const wchar_t* paths, Arr<_ITEMIDLIST*>& ids);     // shell ids, freed with ILFree; returns how many folders they span

struct Ui {
    Rect window;
    float scale = 1, dt = 0;
    double time = 0;
    Vec2 mouse;
    Theme theme;
    Stats stats;
    HWND__* hwnd = nullptr;

    // Ids: hash a string or number into the current id scope.
    Id MakeId(Str s) const;
    Id MakeId(u64 n) const;
    void PushId(u64 n);
    void PopId();

    // Drawing
    void Fill(Rect r, Color c, float radius = 0);
    void Gradient(Rect r, Color top, Color bottom, float radius = 0);
    void Box(Rect r, Color fill, Color border, float radius = 0);
    void Shadow(Rect r, float radius, float blur, Color c);
    void Text(Rect r, Str s, TextStyle st, Color c, Align al = Align::Left);
    void TextMarked(Rect r, Str s, TextStyle st, Color c, u64 marks, Color mark);  // bit i highlights character i
    void Icon(Rect r, wchar_t glyph, float size, Color c);
    float KeyCaps(Rect r, Str shortcut);        // right-aligned key caps; returns the width used
    float TextWidth(Str s, TextStyle st = {});
    void PushClip(Rect r);
    void PopClip();
    void BeginOverlay();                        // draw above everything, e.g. drag previews
    void EndOverlay();

    // Images live in a GPU cache owned by the library, addressed by any 64-bit key.
    // Missing is returned once per key: load it on a worker, then call SetImage on the UI thread.
    Img Image(Rect r, u64 key, float radius = 0, float alpha = 1);     // centred, shrunk to fit, never enlarged
    void SetImage(u64 key, const u32* premultiplied_bgra, int w, int h); // up to 512x512; null marks a failure
    void DropImage(u64 key);                    // forget it, so Image reports Missing again

    // Input
    bool Key(int vk, u32 mods = ModNone);       // consumes a key press
    bool MouseButton(int button);               // consumes a press: 3 = back, 4 = forward
    u32 ModsDown() const;
    bool Typing() const;                        // a text field has keyboard focus
    Str Typed() const;                          // characters typed this frame that no field has taken
    bool Pressed(Rect r) const;                 // any button went down here; does not consume it
    float Wheel(Rect r);                        // consumes wheel movement over r
    bool Moved() const;                         // the mouse moved since the last frame
    Vec2 DragStart() const;                     // where the left button last went down on a widget
    void Focus(Id id, int sel_from = 0, int sel_to = -1);
    bool IsFocused(Id id) const;
    void SetCursor(Cursor c);
    Signal Interact(Id id, Rect r, bool focusable = false);

    // Animation. Returns a value easing towards target, and keeps frames coming until it settles.
    float Animate(Id id, float target, float speed = 18, float initial = -1e9f);
    void Redraw();                              // request another frame
    void WakeIn(double seconds);

    // Widgets
    bool Button(Rect r, Str label, ButtonKind kind = ButtonKind::Normal, wchar_t glyph = 0);
    bool IconButton(Rect r, wchar_t glyph, Str tooltip, bool enabled = true, float size = 14);
    bool Checkbox(Rect r, Str label, bool& v);
    bool Toggle(Rect r, Str label, bool& v);
    bool Slider(Rect r, Id id, float& v, float lo, float hi);
    bool Segmented(Rect r, Id id, const Str* items, int count, int& selected);
    void Progress(Rect r, float t, Color c);
    bool TextField(Rect r, Id id, TextBuf& buf, Str placeholder, wchar_t glyph = 0, bool flat = false);
    void Insert(Id field, TextBuf& buf, Str text);      // where the caret is in that field, or was last. Goes back to it
    // Takes the next keys that are pressed. Backspace clears it; Tab, Enter and Esc are for what it is in. why: what was wrong with
    // those pressed last. It is kept by the app, which should show it. Returns true if k changed.
    bool KeyField(Rect r, Id id, Hotkey& k, Str& why);
    bool Splitter(Rect handle, Id id, float& value, float lo, float hi, bool vertical = false);
    bool Section(Rect r, Str title, wchar_t glyph, bool& open);     // collapsible heading
    void Toast(Str text, wchar_t glyph = 0);
    void Tooltip(const Signal& s, Id id, Str text);

    // Parts of a window that look the same in every app. The bars are cut off r, and what is left of the bar is returned.
    Rect TitleBar(Rect& r, wchar_t glyph, Str title);   // for windows without tabs. Drags the window, and has its buttons
    Rect StatusBar(Rect& r);
    void Empty(Rect r, wchar_t glyph, Str title, Str detail);       // instead of content: why there is none, and what to do

    // Tabs: draggable to reorder or out of the bar, middle-click to close, animated.
    // Drag and Drop can also end outside this window: TabPlace says where the mouse is. Esc calls the drag off.
    TabEvent TabBar(Rect r, const TabItem* tabs, int count, int active, bool focused = true);

    // While TabBar reports Drag or Drop. Window: over another window of this app, which is told and can show where the tab would go.
    TabSpot TabPlace();
    bool GiveTab(Str tab);                      // to that window. False if it did not take it: then keep the tab
    bool TabOver(Vec2& at) const;               // a tab from another window is held over this one

    // Scrolling region. Only lay out rows between scroll.pos and scroll.pos + view height.
    void BeginScroll(Rect view, Id id, double content_h, Scroll& s);
    void EndScroll(Rect view, Id id, double content_h, Scroll& s);
    void ScrollTo(Scroll& s, double top, double bottom, float view_h);

    // Resizable, sortable header. The first column fills the leftover width. Returns the clicked column or -1.
    int TableHeader(Rect r, Id id, Column* cols, int count, int sort_col, bool ascending);

    // Popups. While one is open, content underneath gets no mouse or keyboard input.
    void OpenMenu(Id id, Vec2 at);
    int Menu(Id id, const MenuItem* items, int count);  // type to search; returns the chosen index or -1
    void OpenPalette(Id id, PaletteState& p, Str query = {});
    int Palette(Id id, PaletteState& p, Str placeholder, const PaletteItem* items, int count);
    // Modal prompt. Enter confirms, Esc cancels. Pass a field to ask for text. Returns 1 confirmed, 0 cancelled, -1 otherwise.
    // It stays until it is answered: neither a click beside it nor a visit to another program closes it.
    // More answers get a button each and return 2, 3 and so on; the first letter of any button works as well.
    // by_itself: not right after something the user did, so for a moment nothing answers it.
    // problem: what is wrong with what is typed so far. It takes the place of detail, and only Cancel works until it is gone.
    void OpenDialog(Id id, TextBuf* field = nullptr, int sel_to = -1, bool by_itself = false);
    int Dialog(Id id, Str title, Str detail, Str confirm, TextBuf* field = nullptr, bool danger = false,
               const Str* more = nullptr, int more_n = 0, Str cancel = {}, Str problem = {});
    // The same with the app's own fields in it. body draws them in a place of that height, and returns true if that answers the question.
    // Open it with OpenDialog and then Focus the first field. With a problem, or while it isn't ready (something is still empty, which
    // detail should say), it can't be confirmed; more answers still work.
    int Form(Id id, Str title, Str detail, Str confirm, float height, bool (*body)(Ui& ui, Rect r, void* ctx), void* ctx,
             const Str* more = nullptr, int more_n = 0, Str problem = {}, bool ready = true);
    // Modal question for a name and a password, and whether to remember them. Answers like Dialog. Clear the password after use.
    void OpenSignIn(Id id, TextBuf& name, TextBuf& word, bool by_itself = false);
    int SignIn(Id id, Str title, Str detail, TextBuf& name, TextBuf& word, bool& keep, Str confirm = L"Sign in", Str keep_label = L"Remember it on this PC");
    bool IsOpen(Id id) const;
    bool AnyOpen() const;
    void ClosePopup();

    // Custom title bar
    void CaptionArea(Rect r);                   // empty space here drags the window
    void CaptionButtons(Rect& bar);             // cuts minimize / maximize / close off the right

    void SetTheme(ThemeMode mode);
    ThemeMode GetTheme() const;
    void SetAccent(Color c);                    // alpha 0 = the theme's own accent
    Color SystemAccent() const;
    void SetZoom(float z);                      // scales the whole interface; applies next frame
    float GetZoom() const;
    bool animations = true;
    bool SetClipboard(Str s);                   // false if another program keeps the clipboard to itself: say so
    void Quit();
    void WindowTitle(Str s);                    // for the taskbar and Alt+Tab: what is open, then the app
    WindowPlace GetPlace() const;               // to be remembered, and given to AppDesc the next time. Also works after Run
    void Attention();                           // the taskbar button flashes until the user comes back. Not while they are here
    void Later(void (*fn)(Ui& ui));             // runs after this frame. The place for anything with its own message loop

    // Drag and drop with other programs
    FileDrop& Drop();
    void DragFiles(Arr<wchar_t> paths);         // null-separated; call while the left button is down. Takes over paths
    // The same for what is no file yet. Over this window Drop() gives the paths as they are. When it goes to another
    // program, fetch makes the files and puts the paths of those in; false calls it off. They can only be copied.
    void DragFiles(Arr<wchar_t> paths, bool (*fetch)(Ui& ui, Arr<wchar_t>& paths));
    // In the frame that has dropped set: starts a program with the files, or
    void DropInto(const wchar_t* program);
    // writes content that is no file yet into an empty folder. Goes on in the background if the source allows it, and calls done at the end.
    void SaveDrop(const wchar_t* folder, void (*done)(Ui& ui, const wchar_t* folder, int saved, int failed));
    // Copying in the background after a drop? Take a token in that frame, and hand it back when the files are no longer needed.
    void* TakeDrop();
    void DropDone(void* token, bool ok);

    UiState* st = nullptr;
};

struct AppDesc {
    const wchar_t* title = L"haft";
    int width = 1180, height = 760;
    WindowPlace place{};                            // where the window was, from GetPlace. Used if that screen is still there
    bool mica = false;                              // let the wallpaper tint the title bar (Windows 11)
    // Once, before the first frame and while the graphics driver is still loading, which takes longer than anything else. What
    // is started here and posts its result within that time is in the first picture.
    void (*on_start)(Ui& ui) = nullptr;
    void (*frame)(Ui& ui) = nullptr;
    void (*on_post)(Ui& ui, void* msg) = nullptr;   // receives Post() messages on the UI thread
    void (*on_drives)(Ui& ui) = nullptr;            // a drive was plugged in or taken out
    void (*on_activate)(Ui& ui) = nullptr;          // the user came back to the window
    void (*on_render)(Ui& ui, u32 format) = nullptr;    // another program wants what was put on the clipboard as null
    void (*on_told)(Ui& ui) = nullptr;              // another window of the app called TellWindows. Can come in the middle of a frame
    u32 id = 0;                                     // lets HandOver find this window; 0 = never
    // A tab from another window with the same id, as the text that the app put it in. Return false to refuse it.
    // Like on_handed, this can come in the middle of a frame: keep the text, and make the tab at the start of the next one.
    bool (*on_tab)(Ui& ui, Str tab, Vec2 at) = nullptr;
    Vec2 at_mouse{};                                // open so that the mouse is at this place in the window, for a tab that was dragged out
    bool (*on_handed)(Ui& ui, Str text) = nullptr;  // from HandOver, between frames or in the middle of one. The window comes to the front if this returns true
};

// Subsequence match that favours word starts and runs. Returns -1 for no match; higher is better.
int FuzzyMatch(Str text, Str query, u64* marks = nullptr);
wchar_t FoldCase(wchar_t c);

void Warm();        // optional, before Run: starts loading the graphics driver. Call it as soon as it is certain that there will be a window
int Run(const AppDesc& desc);
bool HandOver(u32 id, Str text);    // before Run: gives text to a window with this id that is already open. False if there is none, or it did not take it
int OpenWindows(u32 id);            // before Run: how many windows with this id there are
// Another window is another process of the same program. args: its command line; tab: what StartTab returns there.
bool NewWindow(const wchar_t* args, Str tab = {});
Str StartTab();                     // empty if there is none
void TellWindows();                 // calls on_told in the other windows with this id, as after saving settings that they share
bool ClipboardOpen(HWND__* owner);  // OpenClipboard with some patience: other programs look at everything that is put there
bool Post(void* msg);   // thread-safe; false if the window is gone (caller keeps ownership)

} // namespace haft
