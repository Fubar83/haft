// Tab strip: animated, reorderable, and draggable out of the bar so apps can dock tabs elsewhere.
#include "internal.h"

namespace haft {

static constexpr float kNarrow = 72;      // still shows a few letters

TabEvent Ui::TabBar(Rect r, const TabItem* tabs, int count, int active_tab, bool focused) {
    TabEvent ev;
    const float add_w = 30, kArrows = 44;
    float room = r.W() - add_w;
    // Too many to show even as narrow ones: then they scroll, and the active one stays in view.
    bool over = room < kNarrow * count;
    if (over) room = Max(kNarrow, room - kArrows);
    float full = Clamp(room / Max(count, 1), kNarrow, 190.0f);
    int drag = -1;
    float drag_x = 0, end = 0;

    PushId(0x7AB5);
    Id strip = MakeId(1ull << 41), seen = strip ^ 1;
    float at = 0, most = full * count - room;
    if (over) {
        AnimVal* a = st->anims.Find(strip);
        at = a ? a->v : 0;
        float now = (float)(active_tab + 1) + count * 4096.0f;
        AnimVal* b = st->anims.Find(seen);
        if (!b || b->v != now) at = Clamp(at, full * (active_tab + 1) - room, full * active_tab);
        st->anims.Put(seen, {now, st->frame});
        if (r.Contains(mouse) && !LayerBlocked(*this) && st->in.wheel != 0) { at -= st->in.wheel * 84; st->in.wheel = 0; }
        bool dragging = false;
        for (int i = 0; i < count; i++) dragging |= st->latched && st->active == MakeId(tabs[i].id);
        if (dragging && r.Contains(mouse)) {            // held at an end
            float by = mouse.x > r.x0 + room - 24 ? 1.0f : mouse.x < r.x0 + 24 ? -1.0f : 0;
            if (by) { at += by * 700 * dt; st->animating = true; }
        }
        Rect arrows{r.x0 + room, r.y0, r.x0 + room + kArrows, r.y1};
        if (IconButton(arrows.CutLeft(kArrows / 2).Center(20, 24), icon::ChevronLeft, L"Tabs to the left", at > 0, 9)) at -= room * 0.7f;
        if (IconButton(arrows.Center(20, 24), icon::ChevronRight, L"Tabs to the right", at < most, 9)) at += room * 0.7f;
        at = Clamp(at, 0.0f, most);
        st->anims.Put(strip, {at, st->frame});
    }
    float left = r.x0 - (float)(int)Animate(strip ^ 2, at, 26);
    PushClip({r.x0, r.y0, r.x0 + room, r.y1});
    // Two passes: idle tabs first, then the active one so that it sits on top while dragged.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            if ((i == active_tab) != (pass == 1)) continue;
            Id id = MakeId(tabs[i].id);
            // Positions are relative to the bar, so tabs do not slide around when a pane is resized.
            float home = full * i;
            float grow = Animate(id ^ 4, 1, 24, st->frame < 3 ? 1.0f : 0.0f);
            float x = left + Animate(id ^ 2, home, 26);
            bool held = st->active == id;
            if (held && fabsf(mouse.x - st->press_pos.x) + fabsf(mouse.y - st->press_pos.y) > 6) st->latched = true;
            bool dragging = held && st->latched;
            if (dragging && st->lost) {      // called off with Esc, or another program took the mouse
                st->active = 0;
                held = dragging = false;
                Redraw();
            }
            st->tab_drag |= dragging;
            bool outside = dragging && !r.Inset(-40, -14).Contains(mouse);
            if (dragging && !outside) {
                x = left + Clamp(mouse.x - st->grab - left, 0.0f, full * (count - 1));
                if (AnimVal* a = st->anims.Find(id ^ 2)) a->v = x - left;
                drag = i;
                drag_x = x - left;
            }
            Rect t{x, r.y0, x + full * (0.7f + 0.3f * grow), r.y1};
            end = Max(end, x - left + full);

            bool sel = i == active_tab, roomy = full > 90;
            bool show_close = roomy || (sel && full > 56);
            Rect cb = Rect{t.x1 - 26, t.y0, t.x1 - 4, t.y1}.Center(18, 18);
            Signal close{};
            if (show_close) close = Interact(id ^ 8, cb);       // first, so it wins over the tab itself
            Signal s = Interact(id, t);
            if (st->dropping && s.hot && !sel) {                // resting on a tab with files in hand opens it
                double wait = st->hot_prev == id ? st->hot_since + 0.6 - time : 0.6;
                if (wait <= 0) ev = {TabEvent::Select, i}; else WakeIn(wait);
            }
            if (s.pressed) { st->grab = mouse.x - x; if (!sel) ev = {TabEvent::Select, i}; }
            if (close.clicked || s.middle_clicked) ev = {TabEvent::Close, i};
            if (outside) ev = {s.released ? TabEvent::Drop : TabEvent::Drag, i};

            bool lit = s.hot || close.hot;
            float hov = Animate(id ^ 16, lit && !sel ? 1.0f : 0.0f, 26);
            st->opacity = Clamp(grow, 0.0f, 1.0f) * (outside ? 0.4f : 1.0f);
            if (sel) {
                Fill(t, theme.panel);       // the active tab is the same surface as the content below it
                Fill({t.x0, t.y0, t.x1, t.y0 + 2}, focused ? theme.accent : theme.border);
                Fill({t.x0, t.y0, t.x0 + 1, t.y1}, theme.border);
            } else Fill(t, Fade(theme.hover, hov));
            Fill({t.x1 - 1, t.y0, t.x1, t.y1}, theme.border);

            Color fg = sel ? (focused ? theme.text : theme.muted) : Mix(theme.muted, theme.text, hov);
            Rect in = t.Inset(9, 0);
            if (show_close) in.x1 = cb.x0 - 4;
            Rect ic = in.CutLeft(16);
            if (!tabs[i].image || Image(ic, tabs[i].image) != Img::Ready) Icon(ic, tabs[i].icon, 13, sel ? theme.accent : fg);
            in.CutLeft(7);
            Text(in, tabs[i].title, {Font::Text, 12}, fg);
            if (show_close && (lit || sel)) {
                if (close.hot) Fill(cb, close.held ? theme.press : theme.hover, 3);
                Icon(cb, icon::Close, 8, close.hot ? theme.text : theme.muted);
            }
            st->opacity = 1;
            if (s.hot && !roomy) Tooltip(s, id, tabs[i].title);
        }
    }
    if (drag >= 0 && ev.kind == TabEvent::None) {
        int to = Clamp((int)(drag_x / full + 0.5f), 0, count - 1);
        if (to != drag) ev = {TabEvent::Move, drag, to};
    }
    PopClip();
    float ax = r.x0 + Animate(MakeId(1ull << 40), over ? room + kArrows : Min(end, room), 30);
    if (IconButton(Rect{ax, r.y0, ax + add_w, r.y1}.Center(24, 24), icon::Add, L"New tab (Ctrl+T)", true, 11)) ev = {TabEvent::New};
    PopId();
    if (ev.kind != TabEvent::None) Redraw();
    return ev;
}

} // namespace haft
