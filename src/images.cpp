// Image cache: one texture split into 512px pages. Each page holds equal-sized cells (64 to 512px),
// and the page that has gone unseen for longest is recycled when space runs out.
#include "internal.h"

namespace haft {

constexpr int kPage = 512, kMaxSize = 4096;
struct Page { short x, y; int cell; u64 used; u32 frame; };
struct Entry { Img state; u8 slot; u16 page, w, h; u32 frame; };

static Arr<Page> s_pages;
static Map<Entry> s_map;
static int s_size;

void ImagesReset() {
    s_pages.Clear();
    s_map.Clear();
    s_size = 0;
}

static int CellsIn(const Page& p) { int n = kPage / p.cell; return n * n; }

static int NewPage(int cell) {
    for (;;) {
        for (int y = 0; y < s_size; y += kPage)
            for (int x = 0; x < s_size; x += kPage) {
                bool taken = false;
                for (Page& p : s_pages) taken |= p.x == x && p.y == y;
                if (taken) continue;
                s_pages.Push({(short)x, (short)y, cell, 0, 0});
                return s_pages.n - 1;
            }
        int want = s_size ? s_size * 2 : 1024;
        if (want > kMaxSize || !GfxImagesResize(want)) return -1;
        s_size = want;
    }
}

static int FindPage(int cell, u32 now) {
    for (int i = 0; i < s_pages.n; i++) {
        Page& p = s_pages[i];
        int n = CellsIn(p);
        if (p.cell == cell && p.used != (n == 64 ? ~0ull : (1ull << n) - 1)) return i;
    }
    int i = NewPage(cell);
    if (i >= 0) return i;
    for (int k = 0; k < s_pages.n; k++)
        if (now - s_pages[k].frame > 1 && (i < 0 || s_pages[k].frame < s_pages[i].frame)) i = k;
    if (i < 0) return -1;       // everything is on screen
    s_map.Prune([i](const Entry& e) { return e.state != Img::Ready || e.page != i; });
    s_pages[i].cell = cell;
    s_pages[i].used = 0;
    return i;
}

void Ui::DropImage(u64 key) {
    Entry* e = s_map.Find(key);
    if (!e) return;
    if (e->state == Img::Ready) s_pages[e->page].used &= ~(1ull << e->slot);
    e->state = Img::Missing;
}

void Ui::SetImage(u64 key, const u32* px, int w, int h) {
    DropImage(key);
    Redraw();
    Entry e{Img::Failed, 0, 0, (u16)w, (u16)h, st->frame};
    int cell = 64;
    while (cell < Max(w, h)) cell *= 2;
    int pi = px && w > 0 && h > 0 && cell <= kPage ? FindPage(cell, st->frame) : -1;
    if (pi >= 0) {
        Page& p = s_pages[pi];
        while (p.used >> e.slot & 1) e.slot++;
        p.used |= 1ull << e.slot;
        p.frame = st->frame;
        e.state = Img::Ready;
        e.page = (u16)pi;
        int n = kPage / cell;
        GfxImageUpload(p.x + e.slot % n * cell, p.y + e.slot / n * cell, w, h, px);
    }
    s_map.Put(key, e);
}

Img Ui::Image(Rect r, u64 key, float radius, float alpha) {
    Entry* e = s_map.Find(key);
    if (!e || e->state == Img::Missing) {
        if (s_map.n > 16384) {
            u32 now = st->frame;
            s_map.Prune([now](const Entry& x) { return x.state == Img::Ready || now - x.frame < 600; });
        }
        s_map.Put(key, {Img::Pending, 0, 0, 0, 0, st->frame});
        return Img::Missing;
    }
    e->frame = st->frame;
    if (e->state != Img::Ready) return e->state;
    Page& p = s_pages[e->page];
    p.frame = st->frame;
    float iw = e->w / scale, ih = e->h / scale;
    float k = Min(1.0f, Min(r.W() / iw, r.H() / ih));
    if (Quad* q = Emit(*this, r.Center(iw * k, ih * k), 0)) {
        int n = kPage / p.cell;
        float x = float(p.x + e->slot % n * p.cell), y = float(p.y + e->slot / n * p.cell);
        if (k == 1) { q->x1 = q->x0 + e->w; q->y1 = q->y0 + e->h; }     // exact texels, so icons stay crisp
        float in = k == 1 ? 0 : 0.5f;                                   // keep filtering inside the cell
        q->u0 = x + in; q->v0 = y + in; q->u1 = x + e->w - in; q->v1 = y + e->h - in;
        q->radius = radius * scale;
        q->kind = 2;
        q->c0 = q->c1 = {255, 255, 255, u8(255 * alpha * st->opacity)};
    }
    return Img::Ready;
}

} // namespace haft
