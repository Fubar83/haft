// Tab strip: animated, reorderable, and draggable out of the bar so apps can dock tabs elsewhere.
#include "internal.h"

namespace haft {

TabEvent Ui::TabBar(Rect r, const TabItem* tabs, int count, int active_tab, bool focused) {
    TabEvent ev;
    const float add_w = 30;
    float room = r.W() - add_w;
    float full = Clamp(room / Max(count, 1), 36.0f, 190.0f);
    int drag = -1;
    float drag_x = 0, end = r.x0;

    PushId(0x7AB5);
    PushClip(r);
    // Two passes: idle tabs first, then the active one so that it sits on top while dragged.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            if ((i == active_tab) != (pass == 1)) continue;
            Id id = MakeId(tabs[i].id);
            // Positions are relative to the bar, so tabs do not slide around when a pane is resized.
            float home = full * i;
            float grow = Animate(id ^ 4, 1, 24, st->frame < 3 ? 1.0f : 0.0f);
            float x = r.x0 + Animate(id ^ 2, home, 26);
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
                x = r.x0 + Clamp(mouse.x - st->grab - r.x0, 0.0f, full * (count - 1));
                if (AnimVal* a = st->anims.Find(id ^ 2)) a->v = x - r.x0;
                drag = i;
                drag_x = x - r.x0;
            }
            Rect t{x, r.y0, x + full * (0.7f + 0.3f * grow), r.y1};
            end = Max(end, x + full);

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
    float ax = r.x0 + Animate(MakeId(1ull << 40), Min(end - r.x0, room), 30);
    if (IconButton(Rect{ax, r.y0, ax + add_w, r.y1}.Center(24, 24), icon::Add, L"New tab (Ctrl+T)", true, 11)) ev = {TabEvent::New};
    PopClip();
    PopId();
    if (ev.kind != TabEvent::None) Redraw();
    return ev;
}

} // namespace haft
