// Core: ids, drawing primitives, interaction, focus, animation, frame begin/end.
#include "internal.h"

namespace haft {

static u64 HashBytes(const void* p, size_t n, u64 h) {
    const u8* b = (const u8*)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return HashMix(h);
}

static Id Seed(const Ui& ui) { return ui.st->ids.n ? ui.st->ids[ui.st->ids.n - 1] : 0xcbf29ce484222325ull; }
Id Ui::MakeId(Str s) const { return HashBytes(s.data(), s.size() * sizeof(wchar_t), Seed(*this)) | 1; }
Id Ui::MakeId(u64 n) const { return HashMix(Seed(*this) ^ (n + 0x9e3779b97f4a7c15ull)) | 1; }
void Ui::PushId(u64 n) { st->ids.Push(MakeId(n)); }
void Ui::PopId() { st->ids.n--; }

// ------------------------------------------------------------------- drawing
Rect CurrentClip(Ui& ui) { return ui.st->clips.n ? ui.st->clips[ui.st->clips.n - 1] : ui.window; }
void Ui::PushClip(Rect r) { st->clips.Push(r.Intersect(CurrentClip(*this))); }
void Ui::PopClip() { st->clips.n--; }
void Ui::BeginOverlay() { st->overlay_clips = st->clips; st->clips = {}; st->layer = 2; }
void Ui::EndOverlay() { st->clips.Free(); st->clips = st->overlay_clips; st->layer = 0; }

static float Snap(float v) { return floorf(v + 0.5f); }

Quad* Emit(Ui& ui, Rect r, float grow) {
    Rect c = CurrentClip(ui);
    if (r.x1 + grow <= c.x0 || r.x0 - grow >= c.x1 || r.y1 + grow <= c.y0 || r.y0 - grow >= c.y1) return nullptr;
    float s = ui.scale;
    Quad* q = ui.st->layers[ui.st->layer].Grow(1);
    *q = {};
    q->x0 = Snap(r.x0 * s); q->y0 = Snap(r.y0 * s); q->x1 = Snap(r.x1 * s); q->y1 = Snap(r.y1 * s);
    q->cx0 = Snap(c.x0 * s); q->cy0 = Snap(c.y0 * s); q->cx1 = Snap(c.x1 * s); q->cy1 = Snap(c.y1 * s);
    return q;
}

void Ui::Gradient(Rect r, Color top, Color bottom, float radius) {
    if (Quad* q = Emit(*this, r, 0)) {
        q->radius = Min(radius * scale, Min(q->x1 - q->x0, q->y1 - q->y0) * 0.5f);
        q->c0 = Fade(top, st->opacity);
        q->c1 = Fade(bottom, st->opacity);
    }
}
void Ui::Fill(Rect r, Color c, float radius) { if (c.a) Gradient(r, c, c, radius); }

void Ui::Box(Rect r, Color fill, Color border, float radius) {
    if (Quad* q = Emit(*this, r, 0)) {
        q->radius = Min(radius * scale, Min(q->x1 - q->x0, q->y1 - q->y0) * 0.5f);
        q->border = Max(1.0f, floorf(scale));
        q->c0 = q->c1 = Fade(fill, st->opacity);
        q->bc = Fade(border, st->opacity);
    }
}

void Ui::Shadow(Rect r, float radius, float blur, Color c) {
    if (Quad* q = Emit(*this, r, blur)) {
        q->radius = radius * scale;
        q->soft = blur * scale;
        q->c0 = q->c1 = Fade(c, st->opacity);
    }
}

float Ui::TextWidth(Str s, TextStyle ts) {
    FontInst* f = GetFont(ts.font, ts.size * scale);
    float w = 0;
    for (size_t i = 0; i < s.size();) w += GetChar(f, NextCp(s, i)).advance;
    return w / scale;
}

static void DrawGlyph(Ui& ui, FontInst* f, CharInfo ci, float x, float y, const Rect& clip_px, Color c) {
    float fx = floorf(x);
    int sub = (int)((x - fx) * 4);
    Glyph g = GetGlyph(f, ci, sub);
    if (!g.w) return;
    float x0 = fx + g.ox, y0 = y + g.oy;
    if (x0 >= clip_px.x1 || x0 + g.w <= clip_px.x0 || y0 >= clip_px.y1 || y0 + g.h <= clip_px.y0) return;
    Quad* q = ui.st->layers[ui.st->layer].Grow(1);
    *q = {x0, y0, x0 + g.w, y0 + g.h,
          (float)g.x, (float)g.y, (float)(g.x + g.w), (float)(g.y + g.h),
          clip_px.x0, clip_px.y0, clip_px.x1, clip_px.y1,
          0, 0, 0, 1, c, c, {}};
}

static Rect ClipPx(Ui& ui) {
    Rect c = CurrentClip(ui);
    float s = ui.scale;
    return {Snap(c.x0 * s), Snap(c.y0 * s), Snap(c.x1 * s), Snap(c.y1 * s)};
}

static void DrawString(Ui& ui, Rect r, Str s, TextStyle ts, Color c, Align al, u64 marks, Color mark) {
    if (s.empty()) return;
    Rect clip = ClipPx(ui);
    if (r.y1 * ui.scale <= clip.y0 || r.y0 * ui.scale >= clip.y1 || r.x1 <= r.x0) return;
    FontInst* f = GetFont(ts.font, ts.size * ui.scale);
    c = Fade(c, ui.st->opacity);
    mark = Fade(mark, ui.st->opacity);

    float width = 0, limit = r.W() * ui.scale;
    for (size_t i = 0; i < s.size();) width += GetChar(f, NextCp(s, i)).advance;
    bool cut = width > limit + 0.5f;
    CharInfo dots = GetChar(f, 0x2026);
    float x = r.x0 * ui.scale;
    if (!cut && al == Align::Center) x += (limit - width) * 0.5f;
    if (!cut && al == Align::Right) x += limit - width;
    // Centre on cap height, which looks better balanced than centring on the line box.
    float y = Snap((r.y0 + r.y1) * 0.5f * ui.scale + f->cap_height * 0.5f);
    float stop = cut ? r.x0 * ui.scale + limit - dots.advance : 1e30f;

    for (size_t i = 0; i < s.size();) {
        bool hit = i < 64 && marks >> i & 1;
        CharInfo ci = GetChar(f, NextCp(s, i));
        if (x + ci.advance > stop) {
            DrawGlyph(ui, f, dots, x, y, clip, c);
            break;
        }
        DrawGlyph(ui, f, ci, x, y, clip, hit ? mark : c);
        x += ci.advance;
    }
}

void Ui::Text(Rect r, Str s, TextStyle ts, Color c, Align al) { DrawString(*this, r, s, ts, c, al, 0, {}); }
void Ui::TextMarked(Rect r, Str s, TextStyle ts, Color c, u64 marks, Color mark) { DrawString(*this, r, s, ts, c, Align::Left, marks, mark); }


void Ui::Icon(Rect r, wchar_t glyph, float size, Color c) {
    FontInst* f = GetFont(Font::Icons, size * scale);
    CharInfo ci = GetChar(f, glyph);
    float x = Snap((r.x0 + r.x1) * 0.5f * scale - ci.advance * 0.5f);
    float y = Snap((r.y0 + r.y1) * 0.5f * scale + (f->ascent - f->descent) * 0.5f);
    DrawGlyph(*this, f, ci, x, y, ClipPx(*this), Fade(c, st->opacity));
}

// --------------------------------------------------------------------- input
// An open popup blocks everything underneath it.
bool LayerBlocked(Ui& ui) { return ui.st->menu && ui.st->layer == 0; }

bool Ui::Key(int vk, u32 mods) {
    if (LayerBlocked(*this)) return false;
    for (int i = 0; i < st->in.keys.n; i++)
        if (st->in.keys[i].vk == vk && st->in.keys[i].mods == mods) { st->in.keys.Remove(i); return true; }
    return false;
}
bool Ui::MouseButton(int b) { if (LayerBlocked(*this)) return false; bool p = st->in.pressed[b]; st->in.pressed[b] = false; return p; }
u32 Ui::ModsDown() const {
    return (GetKeyState(VK_CONTROL) < 0 ? ModCtrl : 0u) | (GetKeyState(VK_SHIFT) < 0 ? ModShift : 0u) |
           (GetKeyState(VK_MENU) < 0 ? ModAlt : 0u);
}
bool Ui::Typing() const { return st->typing; }
Str Ui::Typed() const { return st->menu || st->typing ? Str{} : Str{st->in.chars.data, (size_t)st->in.chars.n}; }
void Ui::Focus(Id id, int from, int to) {
    if (st->edit == id) st->edit = 0;       // apply the new selection even if it already had focus
    st->focus = id;
    st->focus_set = st->focus_seen = true;
    st->sel_from = from;
    st->sel_to = to;
    Redraw();
}
bool Ui::IsFocused(Id id) const { return st->focus == id; }
bool Ui::Moved() const { return st->moved; }
Vec2 Ui::DragStart() const { return st->press_pos; }
bool Ui::Pressed(Rect r) const {
    if (st->menu && st->layer == 0) return false;
    return (st->in.pressed[0] || st->in.pressed[1] || st->in.pressed[2]) && r.Contains(mouse);
}
float Ui::Wheel(Rect r) {
    if (LayerBlocked(*this) || !r.Contains(mouse)) return 0;
    float w = st->in.wheel;
    st->in.wheel = 0;
    return w;
}
void Ui::SetCursor(Cursor c) { st->cursor = c; }

Signal Ui::Interact(Id id, Rect r, bool focusable) {
    UiState& s = *st;
    Input& in = s.in;
    Signal sig{};
    Rect vis = r.Intersect(CurrentClip(*this));
    if (s.layer == 0 && vis.y0 < s.caption.y1 && vis.W() > 0) s.hits.Push(vis);

    bool inside = vis.Contains(mouse);
    bool over = inside && !s.hot_taken && !LayerBlocked(*this) && (!s.active || s.active == id);
    if (over) { s.hot_taken = true; s.hot = id; }
    sig.hot = over;

    if (over && in.pressed[0]) {
        s.active = id;
        s.press_pos = mouse;
        s.latched = false;
        sig.pressed = true;
        sig.double_clicked = !(in.clicks & 1);      // four quick clicks are two double clicks
        if (focusable) { s.focus = id; s.focus_set = true; s.ring = false; }
    }
    if (s.active == id) {
        s.active_seen = true;
        sig.held = true;
        if (in.released[0]) {
            sig.released = true;
            sig.clicked = inside;
            s.active = 0;
        }
    }
    sig.right_clicked = over && in.pressed[1];
    sig.middle_clicked = over && in.released[2];

    if (focusable) {
        s.focusables.Push(id);
        if (s.focus == id) {
            s.focus_seen = true;
            sig.focused = s.ring;
            if (s.ring && !LayerBlocked(*this) && (Key(VK_SPACE) || Key(VK_RETURN))) sig.clicked = true;
        }
    }
    return sig;
}

// ----------------------------------------------------------------- animation
float Ui::Animate(Id id, float target, float speed, float initial) {
    AnimVal* a = st->anims.Find(id);
    if (!a) a = st->anims.Put(id, {initial > -1e8f ? initial : target, st->frame});
    a->frame = st->frame;
    float d = target - a->v;
    float eps = Max(0.002f, fabsf(target) * 0.0005f);
    if (fabsf(d) <= eps || !animations) a->v = target;
    else {
        a->v += d * (1 - expf(-speed * dt));
        st->animating = true;
    }
    return a->v;
}
void Ui::Redraw() { st->want_frames = Max(st->want_frames, 2); }
void Ui::WakeIn(double sec) { st->wake_at = Min(st->wake_at, time + sec); }

// --------------------------------------------------------------------- theme
Color Ui::SystemAccent() const {
    DWORD v = 0, size = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, nullptr, &v, &size))
        return Rgb(0x1A9FDB);
    return {u8(v), u8(v >> 8), u8(v >> 16), 255};
}
static float Luma(Color c) { return (0.299f * c.r + 0.587f * c.g + 0.114f * c.b) / 255; }

struct Palette { bool dark; u32 window, side, panel, raised, text, muted, faint, accent; };
static const Palette kPalettes[] = {
    {false, 0xE6E8EA, 0xF1F2F4, 0xFCFCFD, 0xFFFFFF, 0x1B1E21, 0x565C62, 0x747B82, 0x0A7DB8},    // Light
    {true,  0x212528, 0x1A1D1F, 0x141617, 0x1D2124, 0xE6E8EA, 0xA3A9AE, 0x7C848A, 0x1A9FDB},    // Dark
    {true,  0x1C2233, 0x161B2A, 0x101421, 0x1B2133, 0xE1E6F5, 0x9CA6C2, 0x77819E, 0x7C8CFF},    // Midnight
    {true,  0x2A2320, 0x211C1A, 0x191514, 0x28211E, 0xEFE7E0, 0xB5A89E, 0x8D8077, 0xF08A4B},    // Ember
};

void ApplyTheme(Ui& ui) {
    ThemeMode mode = ui.st->mode;
    if (mode == ThemeMode::System) {
        DWORD light = 1, size = sizeof light;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
        mode = light ? ThemeMode::Light : ThemeMode::Dark;
    }
    const Palette& p = kPalettes[(int)mode - 1];
    Color accent = ui.st->accent.a ? ui.st->accent : Rgb(p.accent);
    // Keep the accent readable whatever the user picked.
    if (p.dark) for (int i = 0; i < 8 && Luma(accent) < 0.45f; i++) accent = Mix(accent, Rgb(0xFFFFFF), 0.12f);
    else for (int i = 0; i < 8 && Luma(accent) > 0.48f; i++) accent = Mix(accent, Rgb(0x000000), 0.12f);
    Theme& t = ui.theme;
    u32 ink = p.dark ? 0xFFFFFF : 0x000000;
    t.dark = p.dark;
    t.window = Rgb(p.window, ui.st->backdrop ? 0.6f : 1.0f);
    t.side = Rgb(p.side);
    t.panel = Rgb(p.panel);
    t.raised = Rgb(p.raised);
    t.border = Rgb(ink, p.dark ? 0.09f : 0.12f);
    t.hover = Rgb(ink, p.dark ? 0.06f : 0.05f);
    t.press = Rgb(ink, p.dark ? 0.11f : 0.09f);
    t.text = Rgb(p.text);
    t.muted = Rgb(p.muted);
    t.faint = Rgb(p.faint);
    t.shadow = Rgb(0x000000, p.dark ? 0.5f : 0.2f);
    t.danger = p.dark ? Rgb(0xF2616B) : Rgb(0xC9303C);
    t.accent = accent;
    t.on_accent = Luma(accent) > 0.56f ? Rgb(0x0C0E10) : Rgb(0xFFFFFF);
    t.selection = Fade(accent, p.dark ? 0.32f : 0.22f);
}

// --------------------------------------------------------------------- frame
void UiBegin(Ui& ui) {
    UiState& s = *ui.st;
    s.frame++;
    for (auto& l : s.layers) l.Clear();
    s.layer = 0;
    s.opacity = 1;
    s.clips.Clear();
    s.ids.Clear();
    s.hits.Clear();
    s.focusables.Clear();
    s.hot = 0;
    s.moved = ui.mouse.x != s.mouse_prev.x || ui.mouse.y != s.mouse_prev.y;
    s.mouse_prev = ui.mouse;
    s.hot_taken = s.active_seen = s.focus_seen = s.focus_set = false;
    s.typing_next = false;
    s.animating = false;
    s.wake_at = 1e300;
    s.cursor = Cursor::Arrow;
    s.caption = s.max_button = s.buttons = {};
    s.tip_len = 0;
    if (s.tab_drag && ui.Key(VK_ESCAPE)) s.lost = true;
    s.tab_drag = false;
}

static void DrawTooltip(Ui& ui) {
    UiState& s = *ui.st;
    if (!s.tip_len || s.active || s.menu || s.dropping) return;
    double wait = s.hot_since + 0.45 - ui.time;
    if (wait > 0) { ui.WakeIn(wait); return; }
    s.layer = 2;
    s.clips.Clear();
    Str text{s.tip, (size_t)s.tip_len};
    float w = Min(ui.TextWidth(text, {Font::Text, 12}) + 18, ui.window.W() - 8);
    float x = Clamp(ui.mouse.x + 10, 4.0f, Max(4.0f, ui.window.x1 - w - 4));
    float y = ui.mouse.y + 20;
    if (y + 28 > ui.window.y1) y = ui.mouse.y - 34;
    Rect r{x, y, x + w, y + 27};
    ui.Shadow(r.Offset(0, 3), 4, 8, ui.theme.shadow);
    ui.Box(r, ui.theme.raised, ui.theme.border, 4);
    ui.Text(r.Inset(9, 0), text, {Font::Text, 12}, ui.theme.text);
    s.layer = 0;
}

// Tab moves keyboard focus through what was drawn, in that order. first: only through what came after so many others.
void MoveFocus(Ui& ui, int first) {
    UiState& s = *ui.st;
    int n = s.focusables.n - first;
    if (n <= 0) return;
    bool fwd = ui.Key(VK_TAB), back = ui.Key(VK_TAB, ModShift);
    if (!fwd && !back) return;
    int at = -1;
    for (int i = 0; i < n; i++) if (s.focusables[first + i] == s.focus) at = i;
    at = at < 0 ? (fwd ? 0 : n - 1) : (at + (fwd ? 1 : n - 1)) % n;
    s.focus = s.focusables[first + at];
    s.focus_set = s.focus_seen = true;
    s.ring = true;
    ui.Redraw();
}

void UiEnd(Ui& ui) {
    UiState& s = *ui.st;
    if (s.hot != s.hot_prev) s.hot_since = ui.time;
    s.hot_prev = s.hot;
    DrawTooltip(ui);
    DrawToast(ui);

    MoveFocus(ui, 0);
    if (ui.Key(VK_ESCAPE) && s.focus && !s.focus_set) { s.focus = 0; ui.Redraw(); }
    if (s.in.pressed[0] && !s.focus_set) s.focus = 0;
    if (s.focus && !s.focus_seen && !s.focus_set) s.focus = 0;
    if (s.active && (!s.active_seen || !s.in.down[0])) s.active = 0;
    s.typing = s.typing_next && s.focus;

    if (s.anims.n > 512 && s.frame % 256 == 0) {
        u32 now = s.frame;
        s.anims.Prune([now](const AnimVal& a) { return now - a.frame < 256; });
    }

    // Edges last exactly one frame.
    memset(s.in.pressed, 0, sizeof s.in.pressed);
    memset(s.in.released, 0, sizeof s.in.released);
    s.lost = false;
    s.in.wheel = s.in.wheel_x = 0;
    s.in.wheel_precise = false;
    s.in.keys.Clear();
    s.in.chars.Clear();
}

} // namespace haft
