// DirectWrite rasterises glyphs once into an atlas; after that text is just quads.
// Characters map one-to-one to glyphs with system font fallback. There is no complex shaping yet
// (ligatures, Arabic joining, Indic reordering), and no GPOS kerning.
#include "internal.h"
#include <dwrite_3.h>

namespace haft {

struct Face { IDWriteFontFace* face; IDWriteFont* font; float em; };

static IDWriteFactory2* s_dw;
static IDWriteFontCollection* s_fonts;
static IDWriteFontFallback* s_fallback;
static Arr<Face> s_faces;               // the first Font::Count entries are the base fonts
static wchar_t s_family[(int)Font::Count][64];
static Arr<FontInst*> s_insts;
static Map<Glyph> s_glyphs;
static int s_size = 1024, s_x, s_y, s_row;
static bool s_overflow, s_created;
static Arr<u8> s_scratch;

static int AddFace(IDWriteFont* font) {
    IDWriteFont3* f3 = nullptr;
    if (SUCCEEDED(font->QueryInterface(IID_PPV_ARGS(&f3)))) {
        for (int i = (int)Font::Count; i < s_faces.n; i++)
            if (f3->Equals(s_faces[i].font)) { f3->Release(); font->Release(); return i; }
        f3->Release();
    }
    IDWriteFontFace* face = nullptr;
    if (s_faces.n >= 255 || FAILED(font->CreateFontFace(&face))) { font->Release(); return -1; }
    DWRITE_FONT_METRICS m;
    face->GetMetrics(&m);
    s_faces.Push({face, font, (float)m.designUnitsPerEm});
    return s_faces.n - 1;
}

static bool LoadBase(Font f, DWRITE_FONT_WEIGHT weight, std::initializer_list<const wchar_t*> names) {
    for (const wchar_t* name : names) {
        UINT32 idx;
        BOOL exists = FALSE;
        if (FAILED(s_fonts->FindFamilyName(name, &idx, &exists)) || !exists) continue;
        IDWriteFontFamily* fam = nullptr;
        IDWriteFont* font = nullptr;
        if (FAILED(s_fonts->GetFontFamily(idx, &fam))) continue;
        HRESULT hr = fam->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
        fam->Release();
        if (FAILED(hr) || AddFace(font) < 0) continue;
        wcscpy_s(s_family[(int)f], name);
        return true;
    }
    return false;
}

bool TextInit() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2), (IUnknown**)&s_dw))) return false;
    if (FAILED(s_dw->GetSystemFontCollection(&s_fonts, FALSE))) return false;
    s_dw->GetSystemFontFallback(&s_fallback);
    // Order must match enum Font.
    return LoadBase(Font::Text, DWRITE_FONT_WEIGHT_NORMAL, {L"Segoe UI Variable Text", L"Segoe UI", L"Tahoma"}) &&
           LoadBase(Font::Semibold, DWRITE_FONT_WEIGHT_SEMI_BOLD, {L"Segoe UI Variable Text", L"Segoe UI", L"Tahoma"}) &&
           LoadBase(Font::Mono, DWRITE_FONT_WEIGHT_NORMAL, {L"Cascadia Mono", L"Consolas", L"Courier New"}) &&
           LoadBase(Font::Icons, DWRITE_FONT_WEIGHT_NORMAL, {L"Segoe Fluent Icons", L"Segoe MDL2 Assets", L"Segoe UI Symbol"});
}

// The smallest possible text source, enough for MapCharacters on a single code point.
struct OneChar final : IDWriteTextAnalysisSource {
    wchar_t text[2];
    UINT32 len;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** p) override { *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 pos, const WCHAR** s, UINT32* n) override {
        *s = pos < len ? text + pos : nullptr;
        *n = pos < len ? len - pos : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 pos, const WCHAR** s, UINT32* n) override {
        *s = pos && pos <= len ? text : nullptr;
        *n = pos && pos <= len ? pos : 0;
        return S_OK;
    }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override { return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT; }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 pos, UINT32* n, const WCHAR** s) override { *n = len - pos; *s = L"en-us"; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 pos, UINT32* n, IDWriteNumberSubstitution** s) override { *n = len - pos; *s = nullptr; return S_OK; }
};

static CharInfo Resolve(FontInst* f, u32 cp) {
    int face = (int)f->font;
    UINT16 glyph = 0;
    s_faces[face].face->GetGlyphIndices(&cp, 1, &glyph);
    if (!glyph && s_fallback && cp >= 32 && f->font != Font::Icons) {
        OneChar src;
        if (cp >= 0x10000) {
            src.text[0] = wchar_t(0xD800 + ((cp - 0x10000) >> 10));
            src.text[1] = wchar_t(0xDC00 + ((cp - 0x10000) & 0x3FF));
            src.len = 2;
        } else {
            src.text[0] = (wchar_t)cp;
            src.len = 1;
        }
        IDWriteFont* font = nullptr;
        UINT32 mapped = 0;
        FLOAT scale = 1;
        s_fallback->MapCharacters(&src, 0, src.len, s_fonts, s_family[face],
                                  f->font == Font::Semibold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, &mapped, &font, &scale);
        if (font) {
            int i = AddFace(font);
            if (i >= 0) {
                UINT16 alt = 0;
                s_faces[i].face->GetGlyphIndices(&cp, 1, &alt);
                if (alt) { face = i; glyph = alt; }
            }
        }
    }
    DWRITE_GLYPH_METRICS m{};
    s_faces[face].face->GetDesignGlyphMetrics(&glyph, 1, &m);
    return {m.advanceWidth * f->px / s_faces[face].em, glyph, (u8)face};
}

FontInst* GetFont(Font font, float px) {
    int px4 = Max(1, (int)(px * 4 + 0.5f));
    for (FontInst* f : s_insts) if (f->px4 == px4 && f->font == font) return f;
    FontInst* f = (FontInst*)calloc(1, sizeof(FontInst));
    if (!f) abort();
    f->font = font;
    f->px4 = px4;
    f->px = px4 / 4.0f;
    DWRITE_FONT_METRICS m;
    s_faces[(int)font].face->GetMetrics(&m);
    float k = f->px / m.designUnitsPerEm;
    f->ascent = m.ascent * k;
    f->descent = m.descent * k;
    f->cap_height = m.capHeight * k;
    for (u32 c = 0; c < 128; c++) f->ascii[c] = Resolve(f, c < 32 ? ' ' : c);
    s_insts.Push(f);
    return f;
}

CharInfo GetChar(FontInst* f, u32 cp) {
    if (cp < 128) return f->ascii[cp];
    if (CharInfo* c = f->chars.Find(cp)) return *c;
    return *f->chars.Put(cp, Resolve(f, cp));
}

void AtlasReset() {
    s_glyphs.Clear();
    s_x = s_y = s_row = 0;
    s_created = false;
}

bool AtlasOverflowed() {
    if (!s_overflow) return false;
    s_overflow = false;
    s_size = Min(s_size * 2, 4096);
    AtlasReset();
    return true;
}

Glyph GetGlyph(FontInst* f, CharInfo c, int sub) {
    u64 key = (u64)c.glyph | (u64)c.face << 16 | (u64)sub << 24 | (u64)f->px4 << 32 | 1ull << 63;
    if (Glyph* g = s_glyphs.Find(key)) return *g;
    if (s_overflow) return {};
    if (!s_created) { GfxAtlasCreate(s_size); s_created = true; }

    Glyph out{};
    DWRITE_GLYPH_RUN run{};
    float adv = 0;
    DWRITE_GLYPH_OFFSET off{};
    run.fontFace = s_faces[c.face].face;
    run.fontEmSize = f->px;
    run.glyphCount = 1;
    run.glyphIndices = &c.glyph;
    run.glyphAdvances = &adv;
    run.glyphOffsets = &off;
    IDWriteGlyphRunAnalysis* an = nullptr;
    RECT b{};
    if (SUCCEEDED(s_dw->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
                                               DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, sub * 0.25f, 0, &an)) &&
        SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &b)) && b.right > b.left && b.bottom > b.top) {
        int w = b.right - b.left, h = b.bottom - b.top;
        if (w < s_size && h < s_size) {
            if (s_x + w + 1 > s_size) { s_x = 0; s_y += s_row + 1; s_row = 0; }
            if (s_y + h + 1 > s_size) { s_overflow = true; an->Release(); return {}; }
            s_scratch.Clear();
            u8* px = s_scratch.Grow(w * h);
            if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &b, px, w * h))) {
                GfxAtlasUpload(s_x, s_y, w, h, px);
                out = {(u16)s_x, (u16)s_y, (u16)w, (u16)h, (short)b.left, (short)b.top};
                s_x += w + 1;
                s_row = Max(s_row, h);
            }
        }
    }
    Release(an);
    return *s_glyphs.Put(key, out);
}

} // namespace haft
