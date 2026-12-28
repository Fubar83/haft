#pragma once
#include "haft.h"
#include <windows.h>
#include <math.h>

namespace haft {

template <class T> void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }

inline u64 HashMix(u64 h) {
    h ^= h >> 32; h *= 0xd6e8feb86659fd93ull;
    h ^= h >> 32; h *= 0xd6e8feb86659fd93ull;
    h ^= h >> 32;
    return h;
}

// Open-addressing hash map for trivially copyable values. Pointers are invalidated by Put().
template <class V> struct Map {
    u64* keys = nullptr;
    V* vals = nullptr;
    u32 cap = 0, n = 0;
    V* Find(u64 k) {
        if (!cap) return nullptr;
        if (!k) k = 1;
        for (u32 i = (u32)HashMix(k) & (cap - 1);; i = (i + 1) & (cap - 1)) {
            if (keys[i] == k) return &vals[i];
            if (!keys[i]) return nullptr;
        }
    }
    V* Put(u64 k, const V& v) {
        if (!k) k = 1;
        if ((n + 1) * 4 > cap * 3) Rehash(cap ? cap * 2 : 256);
        for (u32 i = (u32)HashMix(k) & (cap - 1);; i = (i + 1) & (cap - 1)) {
            if (!keys[i]) { keys[i] = k; n++; vals[i] = v; return &vals[i]; }
            if (keys[i] == k) { vals[i] = v; return &vals[i]; }
        }
    }
    void Rehash(u32 c) {
        Map m;
        m.cap = c;
        m.keys = (u64*)calloc(c, sizeof(u64));
        m.vals = (V*)malloc(c * sizeof(V));
        if (!m.keys || !m.vals) abort();
        for (u32 i = 0; i < cap; i++) if (keys[i]) m.Put(keys[i], vals[i]);
        free(keys); free(vals);
        *this = m;
    }
    template <class F> void Prune(F keep) {
        Map m;
        for (u32 i = 0; i < cap; i++) if (keys[i] && keep(vals[i])) m.Put(keys[i], vals[i]);
        free(keys); free(vals);
        *this = m;
    }
    void Clear() { if (cap) memset(keys, 0, cap * sizeof(u64)); n = 0; }
};

// ----------------------------------------------------------------------- gfx
struct Quad {
    float x0, y0, x1, y1;
    float u0, v0, u1, v1;
    float cx0, cy0, cx1, cy1;
    float radius, border, soft, kind;
    Color c0, c1, bc;
};

bool GfxFits(int w, int h);                      // that is the size already
void GfxBeginDevice();                          // starts device creation on a worker thread
bool GfxInit(HWND hwnd, int w, int h);
void GfxResize(int w, int h);
void GfxWait();                                 // blocks until the swap chain can accept a frame
bool GfxDraw(const Arr<Quad>* layers, int n);   // false if the device was lost and rebuilt
bool GfxPresent();
void GfxAtlasCreate(int size);
void GfxAtlasUpload(int x, int y, int w, int h, const u8* px);
bool GfxImagesResize(int size);
void GfxImageUpload(int x, int y, int w, int h, const u32* px);
void ImagesReset();

// ---------------------------------------------------------------------- text
struct Glyph { u16 x, y, w, h; short ox, oy; };
struct CharInfo { float advance; u16 glyph; u8 face; };
struct FontInst {
    Font font;
    int px4;                // pixel size * 4
    float px, ascent, descent, cap_height;
    CharInfo ascii[128];
    Map<CharInfo> chars;
};

bool TextInit();
FontInst* GetFont(Font f, float px);
CharInfo GetChar(FontInst* f, u32 cp);
Glyph GetGlyph(FontInst* f, CharInfo c, int subpixel);
bool AtlasOverflowed();     // true once per overflow; the atlas has been reset and the frame must be rebuilt
void AtlasReset();

inline u32 NextCp(Str s, size_t& i) {
    u32 c = s[i++];
    if (c >= 0xD800 && c < 0xDC00 && i < s.size() && (s[i] & 0xFC00) == 0xDC00)
        c = 0x10000 + ((c - 0xD800) << 10) + (s[i++] - 0xDC00);
    return c;
}

// ------------------------------------------------------------------------ ui
constexpr int kLayers = 3;  // content, popups, tooltips

struct KeyPress { int vk; u32 mods; };
struct AnimVal { float v; u32 frame; };
struct Undo { wchar_t* text; int len, caret; };

struct Input {
    bool down[5], pressed[5], released[5];
    int clicks;
    float wheel, wheel_x;
    bool wheel_precise;
    Arr<KeyPress> keys;
    Arr<wchar_t> chars;
    bool char_due, skip_char;       // the last key's character has not arrived yet; ignore it when it does
};

struct UiState {
    Input in{};
    Arr<Quad> layers[kLayers];
    int layer = 0;
    float opacity = 1;
    Arr<Rect> clips;
    Arr<Id> ids;

    Id hot = 0, hot_prev = 0, active = 0, focus = 0;
    bool hot_taken = false, active_seen = false, focus_seen = false, focus_set = false;
    bool ring = false;              // focus came from the keyboard, so show it
    bool typing = false, typing_next = false;
    double hot_since = 0;
    Vec2 press_pos;
    float grab = 0;                 // drag offset or start value, owned by the active widget
    bool latched = false;           // the active press became a drag or a word selection
    Arr<Id> focusables;             // in the order they were drawn

    Map<AnimVal> anims;
    u32 frame = 0;
    bool animating = false;
    int want_frames = 2;
    double wake_at = 1e300;
    Cursor cursor = Cursor::Arrow;

    Rect caption, max_button, buttons;
    Arr<Rect> hits;                 // interactive rects, so the title bar knows what not to drag

    Id menu = 0;
    Vec2 menu_at;
    int menu_sel = -1;
    double menu_time = 0;
    bool by_itself = false;         // the dialog
    bool modal = false;             // it is a dialog, which stays until it is answered
    bool menu_fresh = false;
    Scroll menu_scroll{};           // in a window too low for the whole menu
    wchar_t menu_text[64];
    TextBuf menu_query{menu_text, 64};

    Vec2 mouse_prev;
    bool moved = false;

    wchar_t toast[256];
    int toast_len = 0;
    wchar_t toast_icon = 0;
    double toast_time = 0;
    Arr<Rect> overlay_clips;

    wchar_t tip[256];
    int tip_len = 0;

    // Editing state for whichever text field has focus
    Id edit = 0, edited = 0;    // edited: the last one, whose caret is still known
    int caret = 0, anchor = 0;
    int sel_from = 0, sel_to = -1;  // selection to apply when a field gains focus
    float edit_scroll = 0;
    double caret_time = 0;
    Arr<Undo> undo;
    int undo_at = 0;
    bool undo_typing = false;
    Vec2 ime_pos;

    ThemeMode mode = ThemeMode::System;
    bool backdrop = false;
    Color accent;                   // alpha 0 = from the theme
    float dpi_scale = 1, zoom = 1;
    bool window_active = true;
    bool lost = false;              // the mouse was taken away in this frame, not released
    bool tab_drag = false;          // a tab is being dragged, so Esc is for that and not for the app
    bool tab_over = false;          // a tab from another window is held at tab_at
    Vec2 tab_at;
    bool dropping = false;          // files are being dragged over the window
};

void UiBegin(Ui& ui);
void UiEnd(Ui& ui);
void ApplyTheme(Ui& ui);
Rect CurrentClip(Ui& ui);
bool LayerBlocked(Ui& ui);
void MoveFocus(Ui& ui, int first);
void DrawToast(Ui& ui);
void DragFinish();                              // waits for what SaveDrop is still writing
void DrawFrame();                               // right now, unless one is being drawn
Quad* Emit(Ui& ui, Rect r, float grow);

} // namespace haft
