// Window, message loop, frame scheduling.
#include "internal.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>

namespace haft {

static Ui s_ui;
static constexpr ULONG_PTR kHanded = 0x48414654;
static constexpr ULONG_PTR kTab = 0x48414655;
static constexpr UINT WM_TABOVER = WM_APP + 0x21;       // to another window of the app. wp: 1 over it, 0 gone; lp: where on the screen
static HWND s_tab_to;                                   // the window that a tab is held over
static POINT s_tab_pt;
static bool s_tab_asked;
static void TabTo(HWND h, POINT p);
static const wchar_t* const kIdProp = L"haft.id";
static UiState s_state;
static AppDesc s_app;
static LARGE_INTEGER s_freq, s_t0;
static double s_last_frame;
static bool s_ready, s_in_frame, s_was_animating;
static HWND s_hwnd;
constexpr UINT WM_POST = WM_APP + 1;
static constexpr UINT WM_TOLD = WM_APP + 0x22;

static double Now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart - s_t0.QuadPart) / s_freq.QuadPart;
}

static void DoFrame() {
    if (!s_ready || s_in_frame || IsIconic(s_hwnd)) return;
    s_in_frame = true;
    float want = s_state.dpi_scale * s_state.zoom;
    if (want != s_ui.scale) {
        s_ui.mouse = {s_ui.mouse.x * s_ui.scale / want, s_ui.mouse.y * s_ui.scale / want};
        s_ui.scale = want;
    }
    GfxWait();
    RECT rc;
    GetClientRect(s_hwnd, &rc);
    GfxResize(rc.right, rc.bottom);

    double now = Now();
    // After idling, pretend a normal frame has passed so animations do not jump.
    s_ui.dt = s_was_animating ? (float)Clamp(now - s_last_frame, 0.0005, 0.05) : 1 / 60.0f;
    s_last_frame = now;
    s_ui.time = now;
    s_ui.window = {0, 0, rc.right / s_ui.scale, rc.bottom / s_ui.scale};
    if (s_state.want_frames > 0) s_state.want_frames--;

    UiBegin(s_ui);
    s_app.frame(s_ui);
    UiEnd(s_ui);
    if (!s_tab_asked) TabTo(nullptr, {});       // the drag is over, or back in here
    s_tab_asked = false;

    int quads = 0;
    for (auto& l : s_state.layers) quads += l.n;
    bool ok = !AtlasOverflowed() && GfxDraw(s_state.layers, kLayers);
    s_ui.stats.cpu_ms = float((Now() - now) * 1000);
    s_ui.stats.quads = quads;
    s_ui.stats.draw_calls = 1;
    s_ui.stats.frames++;
    if (!ok || !GfxPresent()) s_state.want_frames = 2;  // the atlas or device was rebuilt: draw again
    s_was_animating = s_state.animating;
    s_in_frame = false;
}

void DrawFrame() { DoFrame(); }

static Arr<void (*)(Ui&)> s_later;
void Ui::Later(void (*fn)(Ui&)) { s_later.Push(fn); Redraw(); }
static void RunLater() {
    while (s_later.n) {
        auto fn = s_later[0];
        s_later.Remove(0);
        SetTimer(s_hwnd, 1, 15, nullptr);           // it may run its own message loop; keep drawing meanwhile
        fn(s_ui);
        if (s_hwnd) KillTimer(s_hwnd, 1);
    }
}

void Ui::SetTheme(ThemeMode m) {
    st->mode = m;
    ApplyTheme(*this);
    BOOL dark = theme.dark;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    Redraw();
}
ThemeMode Ui::GetTheme() const { return st->mode; }
void Ui::SetAccent(Color c) { st->accent = c; SetTheme(st->mode); }
void Ui::SetZoom(float z) { st->zoom = Clamp(z, 0.6f, 2.5f); Redraw(); }
float Ui::GetZoom() const { return st->zoom; }
void Ui::Quit() { PostMessageW(hwnd, WM_CLOSE, 0, 0); }
void Ui::WindowTitle(Str s) {
    wchar_t now[256], next[256];
    size_t n = Min(s.size(), ARRAYSIZE(next) - 1);
    memcpy(next, s.data(), n * sizeof(wchar_t));
    next[n] = 0;
    if (!GetWindowTextW(hwnd, now, ARRAYSIZE(now)) || wcscmp(now, next)) SetWindowTextW(hwnd, next);
}
static WindowPlace s_last;          // of a window that was closed
WindowPlace Ui::GetPlace() const {
    if (!s_hwnd) return s_last;
    WINDOWPLACEMENT p{sizeof p};
    MONITORINFO mi{sizeof mi};
    RECT r;
    if (!GetWindowPlacement(hwnd, &p) || !GetWindowRect(hwnd, &r)) return {};
    bool max = IsZoomed(hwnd) || (IsIconic(hwnd) && p.flags & WPF_RESTORETOMAXIMIZED);
    if (max || IsIconic(hwnd)) {            // the place it goes back to, which Windows counts from the work area
        r = p.rcNormalPosition;
        GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi);
        OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
    }
    return {r.left, r.top, r.right - r.left, r.bottom - r.top, max};
}
void Ui::Attention() {
    if (st->window_active) return;
    FLASHWINFO f{sizeof f, hwnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0};
    FlashWindowEx(&f);
}
bool Post(void* msg) { return s_hwnd && PostMessageW(s_hwnd, WM_POST, 0, (LPARAM)msg); }

static Vec2 FromScreen(POINT p) {
    ScreenToClient(s_hwnd, &p);
    return {(p.x + 0.5f) / s_ui.scale, (p.y + 0.5f) / s_ui.scale};
}
static void SetMouse(POINT client) { s_ui.mouse = {(client.x + 0.5f) / s_ui.scale, (client.y + 0.5f) / s_ui.scale}; }

static void ButtonEvent(int b, bool down) {
    Input& in = s_state.in;
    if (IsIconic(s_hwnd) && (down || !in.down[b])) return;     // on its way to being minimized: it would only be acted on when the window comes back
    in.down[b] = down;
    (down ? in.pressed : in.released)[b] = true;
    if (down && b == 0) {
        static DWORD last;
        static Vec2 at;
        DWORD t = GetMessageTime();
        bool near_last = fabsf(s_ui.mouse.x - at.x) < 4 && fabsf(s_ui.mouse.y - at.y) < 4;
        in.clicks = near_last && t - last < GetDoubleClickTime() ? in.clicks + 1 : 1;
        last = t;
        at = s_ui.mouse;
    }
    bool any = false;
    for (bool d : in.down) any |= d;
    if (any) SetCapture(s_hwnd);
    else if (GetCapture() == s_hwnd) ReleaseCapture();
    s_ui.Redraw();
}

static void TrackLeave(DWORD flags) {
    TRACKMOUSEEVENT t{sizeof t, TME_LEAVE | flags, s_hwnd, 0};
    TrackMouseEvent(&t);
}

static LRESULT HitTest(LPARAM lp) {
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    RECT wr;
    GetWindowRect(s_hwnd, &wr);
    UINT dpi = GetDpiForWindow(s_hwnd);
    int bx = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
    ScreenToClient(s_hwnd, &p);
    RECT cr;
    GetClientRect(s_hwnd, &cr);
    if (!IsZoomed(s_hwnd)) {
        // Left, right and bottom resize borders sit outside the client area; the top one is ours.
        bool l = p.x < 0, r = p.x >= cr.right, t = p.y < bx / 2, b = p.y >= cr.bottom;
        if (t) return l || p.x < bx ? HTTOPLEFT : r || p.x >= cr.right - bx ? HTTOPRIGHT : HTTOP;
        if (b) return l || p.x < bx ? HTBOTTOMLEFT : r || p.x >= cr.right - bx ? HTBOTTOMRIGHT : HTBOTTOM;
        if (l) return HTLEFT;
        if (r) return HTRIGHT;
    }
    Vec2 m{(p.x + 0.5f) / s_ui.scale, (p.y + 0.5f) / s_ui.scale};
    if (s_state.menu) return s_state.modal && s_state.caption.Contains(m) && !s_state.buttons.Contains(m) ? HTCAPTION : HTCLIENT;      // to see what is behind a question
    if (s_state.max_button.Contains(m)) return HTMAXBUTTON;     // Windows 11 shows Snap Layouts for this
    for (Rect& r : s_state.hits) if (r.Contains(m)) return HTCLIENT;
    return s_state.caption.Contains(m) ? HTCAPTION : HTCLIENT;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Input& in = s_state.in;
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp) {
            // Keep the system's invisible side borders, but take over the title bar.
            NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
            LONG top = p->rgrc[0].top;
            DefWindowProcW(hwnd, msg, wp, lp);
            p->rgrc[0].top = top;
            if (IsZoomed(hwnd)) {
                UINT dpi = GetDpiForWindow(hwnd);
                p->rgrc[0].top += GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            }
            return 0;
        }
        break;
    case WM_NCHITTEST: return HitTest(lp);
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);
        s_ui.Redraw();
        return 0;
    case WM_SIZE:
        s_ui.Redraw();
        if (wp != SIZE_MINIMIZED && !GfxFits(LOWORD(lp), HIWORD(lp))) DoFrame();     // keep content glued to the edge while resizing
        return 0;
    case WM_ENTERSIZEMOVE: SetTimer(hwnd, 1, 15, nullptr); return 0;
    case WM_EXITSIZEMOVE: KillTimer(hwnd, 1); return 0;
    case WM_TIMER:                                  // the modal move loop starves ours; keep animating
        if (s_state.animating || s_state.want_frames > 0) DoFrame();
        return 0;
    case WM_DPICHANGED: {
        s_state.dpi_scale = LOWORD(wp) / 96.0f;
        RECT* r = (RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        s_ui.Redraw();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* m = (MINMAXINFO*)lp;
        m->ptMinTrackSize = {(LONG)(520 * s_state.dpi_scale), (LONG)(340 * s_state.dpi_scale)};
        return 0;
    }
    case WM_ACTIVATE:
        s_state.window_active = LOWORD(wp) != WA_INACTIVE;
        if (!s_state.window_active && !s_state.modal) s_state.menu = 0;     // a question waits, with what was typed: the answer may be in another program
        else if (s_ready && s_app.on_activate) s_app.on_activate(s_ui);
        s_ui.Redraw();
        break;
    case WM_TABOVER:
        if (!s_app.on_tab) return 0;
        s_state.tab_over = wp == 1;
        s_state.tab_at = FromScreen({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        s_ui.Redraw();
        return 0;
    case WM_TOLD:
        if (s_ready && s_app.on_told) { s_app.on_told(s_ui); s_ui.Redraw(); }
        return 0;
    case WM_COPYDATA: {
        const COPYDATASTRUCT* d = (const COPYDATASTRUCT*)lp;
        if (d->dwData == kTab && s_ready && s_app.id && s_app.on_tab && d->cbData >= sizeof(POINT) && !(d->cbData % sizeof(wchar_t))) {
            POINT at;
            memcpy(&at, d->lpData, sizeof at);
            s_state.tab_over = false;
            s_ui.Redraw();
            if (!s_app.on_tab(s_ui, {(const wchar_t*)d->lpData + sizeof at / sizeof(wchar_t), (d->cbData - sizeof at) / sizeof(wchar_t)}, FromScreen(at))) return FALSE;
            SetForegroundWindow(hwnd);
            return TRUE;
        }
        if (!s_ready || !s_app.id || !s_app.on_handed || d->dwData != kHanded || d->cbData % sizeof(wchar_t)) return FALSE;
        if (!s_app.on_handed(s_ui, {(const wchar_t*)d->lpData, d->cbData / sizeof(wchar_t)})) return FALSE;
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        s_ui.Redraw();
        return TRUE;
    }
    case WM_RENDERFORMAT: if (s_app.on_render) s_app.on_render(s_ui, (u32)wp); return 0;
    case WM_DEVICECHANGE:
        if ((wp == 0x8000 /*DBT_DEVICEARRIVAL*/ || wp == 0x8004 /*DBT_DEVICEREMOVECOMPLETE*/) && s_ready && s_app.on_drives) { s_app.on_drives(s_ui); s_ui.Redraw(); }
        break;
    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        if (s_ready) s_ui.SetTheme(s_state.mode);
        break;

    case WM_MOUSEMOVE:
        SetMouse({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        TrackLeave(0);
        s_ui.Redraw();
        return 0;
    case WM_NCMOUSEMOVE: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        SetMouse(p);
        TrackLeave(TME_NONCLIENT);
        s_ui.Redraw();
        break;
    }
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
        if (!in.down[0]) s_ui.mouse = {-1e5f, -1e5f};      // a drag keeps its position until released
        s_ui.Redraw();
        return 0;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTMAXBUTTON) { in.down[0] = in.pressed[0] = true; in.clicks = 1; s_ui.Redraw(); return 0; }
        break;
    case WM_NCLBUTTONUP:
        if (wp == HTMAXBUTTON) { in.down[0] = false; in.released[0] = true; s_ui.Redraw(); return 0; }
        break;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: {
        SetMouse({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        int b = msg <= WM_LBUTTONUP ? 0 : msg <= WM_RBUTTONUP ? 1 : 2;
        ButtonEvent(b, msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN);
        return 0;
    }
    case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        SetMouse({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        ButtonEvent(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4, msg == WM_XBUTTONDOWN);
        return TRUE;
    case WM_CAPTURECHANGED:
        if ((HWND)lp != hwnd) for (int i = 0; i < 5; i++) s_state.lost |= in.down[i];
        if ((HWND)lp != hwnd) for (int i = 0; i < 5; i++) if (in.down[i]) { in.down[i] = false; in.released[i] = true; }
        s_ui.Redraw();
        return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        in.wheel += d / 120.0f * (lines == WHEEL_PAGESCROLL ? 6 : lines / 3.0f);
        in.wheel_precise |= d % 120 != 0;
        s_ui.Redraw();
        return 0;
    }
    case WM_MOUSEHWHEEL: in.wheel_x += GET_WHEEL_DELTA_WPARAM(wp) / 120.0f; s_ui.Redraw(); return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (IsIconic(hwnd)) break;                  // it would only be acted on when the window comes back
        in.keys.Push({(int)wp, s_ui.ModsDown()});
        in.char_due = MapVirtualKeyW((UINT)wp, MAPVK_VK_TO_CHAR) != 0;
        in.skip_char = false;
        s_ui.Redraw();
        if (msg == WM_SYSKEYDOWN && (wp == VK_F4 || wp == VK_SPACE)) break;      // leave Alt+F4 and Alt+Space to Windows
        return 0;
    case WM_CHAR:
        if (wp >= 32 && !in.skip_char && !IsIconic(hwnd)) in.chars.Push((wchar_t)wp);
        in.char_due = in.skip_char = false;
        s_ui.Redraw();
        return 0;
    case WM_SYSCHAR: if (wp == VK_SPACE) break; return 0;    // no beep for Alt+letter
    case WM_IME_STARTCOMPOSITION:
        if (HIMC imc = ImmGetContext(hwnd)) {
            COMPOSITIONFORM cf{};
            cf.dwStyle = CFS_POINT;
            cf.ptCurrentPos = {(LONG)(s_state.ime_pos.x * s_ui.scale), (LONG)(s_state.ime_pos.y * s_ui.scale)};
            ImmSetCompositionWindow(imc, &cf);
            ImmReleaseContext(hwnd, imc);
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            LPCWSTR names[] = {IDC_ARROW, IDC_IBEAM, IDC_SIZEWE, IDC_SIZENS, IDC_HAND};
            ::SetCursor(LoadCursorW(nullptr, names[(int)s_state.cursor]));
            return TRUE;
        }
        break;
    case WM_POST:
        if (s_app.on_post) s_app.on_post(s_ui, (void*)lp);
        s_ui.Redraw();
        return 0;
    case WM_DESTROY:
        s_last = s_ui.GetPlace();
        s_ready = false;
        s_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// A press or release must be seen by a frame before later input moves the mouse elsewhere.
static bool EdgePending() {
    if (!s_ready || IsIconic(s_hwnd)) return false;     // no frames while minimized or once it is closed, so nothing would ever clear them
    for (int i = 0; i < 5; i++) if (s_state.in.pressed[i] || s_state.in.released[i]) return true;
    return false;
}

// A key that does something and the typing around it need separate frames too. Otherwise what is typed right after the
// key that opens a popup is lost, and Enter acts on the list from before the last letters.
static bool IsModifier(int vk) { return (vk >= VK_SHIFT && vk <= VK_MENU) || vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL; }
static bool Types(int vk, u32 mods) { return !(mods & (ModCtrl | ModAlt)) && (MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFFFFFF) >= 32; }
static bool KeyPending() {
    MSG m;
    if (!s_ready || IsIconic(s_hwnd) || !PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE)) return false;
    bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN;
    if (!(down && !IsModifier((int)m.wParam)) && !(m.message == WM_CHAR && m.wParam >= 32)) return false;
    Input& in = s_state.in;
    bool types = !down || Types((int)m.wParam, s_ui.ModsDown());
    if (!types && in.chars.n) return true;
    for (auto& k : in.keys) {
        if (IsModifier(k.vk)) continue;
        if (types ? !Types(k.vk, k.mods) : k.vk != (int)m.wParam) return true;      // a held key may repeat within a frame
    }
    return false;
}

static bool Pump() {
    MSG m;
    while (!EdgePending() && !KeyPending() && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) return false;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return true;
}

static float SinceProcessStart() {
    FILETIME c, e, k, u, n;
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    GetSystemTimePreciseAsFileTime(&n);
    auto v = [](FILETIME f) { return (long long)f.dwHighDateTime << 32 | f.dwLowDateTime; };
    return (v(n) - v(c)) / 10000.0f;
}

// ---------------------------------------------------- tabs between windows
static bool SameApp(HWND h) {
    wchar_t c[8];
    return h && s_app.id && GetClassNameW(h, c, ARRAYSIZE(c)) == 4 && !wcscmp(c, L"haft") && (u32)(ULONG_PTR)GetPropW(h, kIdProp) == s_app.id;
}
static void TabTo(HWND h, POINT p) {
    if (s_tab_to && s_tab_to != h) PostMessageW(s_tab_to, WM_TABOVER, 0, 0);
    if (h && (h != s_tab_to || p.x != s_tab_pt.x || p.y != s_tab_pt.y)) PostMessageW(h, WM_TABOVER, 1, MAKELPARAM(p.x, p.y));
    s_tab_to = h;
    s_tab_pt = p;
}
TabSpot Ui::TabPlace() {
    POINT p;
    GetCursorPos(&p);
    HWND h = GetAncestor(WindowFromPoint(p), GA_ROOT);
    s_tab_asked = true;
    bool other = h != s_hwnd && SameApp(h);
    TabTo(other ? h : nullptr, p);
    return h == s_hwnd ? TabSpot::Here : other ? TabSpot::Window : TabSpot::Outside;
}
bool Ui::GiveTab(Str tab) {
    if (!s_tab_to) return false;
    size_t bytes = tab.size() * sizeof(wchar_t);
    char* b = (char*)malloc(sizeof(POINT) + bytes);
    if (!b) return false;
    memcpy(b, &s_tab_pt, sizeof(POINT));
    memcpy(b + sizeof(POINT), tab.data(), bytes);
    DWORD pid = 0;
    GetWindowThreadProcessId(s_tab_to, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT d{kTab, (DWORD)(sizeof(POINT) + bytes), b};
    DWORD_PTR took = 0;
    // No time limit while it is alive: if it took the tab after we gave up, there would be two.
    bool ok = SendMessageTimeoutW(s_tab_to, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 5000, &took) && took;
    free(b);
    return ok;
}
bool Ui::TabOver(Vec2& at) const {
    if (!st->tab_over) return false;
    // The other window may be gone without a word; then the button is up.
    if (!((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000)) { st->tab_over = false; return false; }
    const_cast<Ui*>(this)->WakeIn(0.25);
    at = st->tab_at;
    return true;
}

static const wchar_t* const kTabVar = L"HAFT_TAB";     // by the environment, since a command line would need quoting
bool NewWindow(const wchar_t* args, Str tab) {
    wchar_t exe[1024];
    DWORD n = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    size_t a = args ? wcslen(args) : 0;
    if (!n || n == ARRAYSIZE(exe) || tab.size() > 30000) return false;
    wchar_t* cmd = (wchar_t*)malloc((n + a + 4 + tab.size() + 1) * sizeof(wchar_t));
    if (!cmd) return false;
    wchar_t* t = cmd + n + a + 4;
    cmd[0] = '"';
    memcpy(cmd + 1, exe, n * sizeof(wchar_t));
    cmd[n + 1] = '"';
    cmd[n + 2] = ' ';
    if (a) memcpy(cmd + n + 3, args, a * sizeof(wchar_t));
    cmd[n + 3 + a] = 0;
    memcpy(t, tab.data(), tab.size() * sizeof(wchar_t));
    t[tab.size()] = 0;
    if (tab.size()) SetEnvironmentVariableW(kTabVar, t);
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi;
    bool ok = CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    SetEnvironmentVariableW(kTabVar, nullptr);
    free(cmd);
    if (!ok) return false;
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
Str StartTab() {
    static wchar_t* text;
    if (!text) {
        DWORD n = GetEnvironmentVariableW(kTabVar, nullptr, 0);
        text = (wchar_t*)calloc(n + 1, sizeof(wchar_t));
        if (!text) abort();
        if (n) GetEnvironmentVariableW(kTabVar, text, n);
        SetEnvironmentVariableW(kTabVar, nullptr);      // not for the programs that this one starts
    }
    return text;
}

void TellWindows() {
    for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"haft", nullptr));) if (h != s_hwnd && SameApp(h)) PostMessageW(h, WM_TOLD, 0, 0);
}

int OpenWindows(u32 id) {
    int n = 0;
    for (HWND h = nullptr; id && (h = FindWindowExW(nullptr, h, L"haft", nullptr));) n += (u32)(ULONG_PTR)GetPropW(h, kIdProp) == id;
    return n;
}
bool HandOver(u32 id, Str text) {
    for (HWND h = nullptr; id && (h = FindWindowExW(nullptr, h, L"haft", nullptr));) {
        if ((u32)(ULONG_PTR)GetPropW(h, kIdProp) != id) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        AllowSetForegroundWindow(pid);          // only the program that the user just started may pass this on
        COPYDATASTRUCT d{kHanded, (DWORD)(text.size() * sizeof(wchar_t)), (void*)text.data()};
        DWORD_PTR took = 0;
        if (SendMessageTimeoutW(h, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 3000, &took) && took) return true;
    }
    return false;
}

void Warm() { GfxBeginDevice(); }
int Run(const AppDesc& desc) {
    s_app = desc;
    QueryPerformanceFrequency(&s_freq);
    QueryPerformanceCounter(&s_t0);
    GfxBeginDevice();                       // the driver loads while we create the window and fonts
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"haft";
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    s_ui.st = &s_state;
    s_ui.mouse = {-1e5f, -1e5f};
    POINT cursor;
    GetCursorPos(&cursor);
    MONITORINFO mi{sizeof mi};
    const WindowPlace& was = desc.place;
    RECT old{was.x, was.y, was.x + was.w, was.y + was.h};
    HMONITOR there = was.w > 0 && was.h > 0 && !desc.at_mouse.x && !desc.at_mouse.y ? MonitorFromRect(&old, MONITOR_DEFAULTTONULL) : nullptr;     // it may have been unplugged
    GetMonitorInfoW(there ? there : MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &mi);
    // No WS_SYSMENU: otherwise DWM paints its own caption buttons behind our transparent title bar.
    DWORD style = WS_THICKFRAME | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    s_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, wc.lpszClassName, desc.title, style,
                             mi.rcWork.left, mi.rcWork.top, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!s_hwnd) return 1;
    s_ui.hwnd = s_hwnd;
    s_ui.scale = s_state.dpi_scale = GetDpiForWindow(s_hwnd) / 96.0f;
    int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top;
    int w = Min(was.w > 0 ? was.w : (int)(desc.width * s_ui.scale), ww + 16), h = Min(was.h > 0 ? was.h : (int)(desc.height * s_ui.scale), wh + 8);      // the borders at the sides can't be seen
    int x = mi.rcWork.left + (ww - w) / 2, y = mi.rcWork.top + (wh - h) / 2;
    if (there) {        // never where its title bar can't be reached, and in the middle if the screen was larger then
        if (w == was.w) x = Clamp(was.x, (int)mi.rcWork.left - w + 160, (int)mi.rcWork.right - 160);
        if (h == was.h) y = Clamp(was.y, (int)mi.rcWork.top, (int)mi.rcWork.bottom - 60);
    }
    if (desc.at_mouse.x || desc.at_mouse.y) {
        x = Clamp((int)(cursor.x - desc.at_mouse.x * s_ui.scale), (int)mi.rcWork.left, (int)mi.rcWork.right - w);
        y = Clamp((int)(cursor.y - desc.at_mouse.y * s_ui.scale), (int)mi.rcWork.top, (int)mi.rcWork.bottom - h);
    }
    SetWindowPos(s_hwnd, nullptr, x, y, w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(s_hwnd, &margins);
    int backdrop = 4;   // DWMSBT_TABBEDWINDOW
    s_state.backdrop = desc.mica && SUCCEEDED(DwmSetWindowAttribute(s_hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/, &backdrop, sizeof backdrop));
    s_ui.SetTheme(s_state.mode);

    RECT rc;
    GetClientRect(s_hwnd, &rc);
    bool text = TextInit();
    if (text && desc.on_start) desc.on_start(s_ui);
    if (!text || !GfxInit(s_hwnd, rc.right, rc.bottom)) {
        MessageBoxW(nullptr, L"Could not initialise Direct3D or DirectWrite.", desc.title, MB_ICONERROR);
        return 1;
    }

    for (MSG m; PeekMessageW(&m, s_hwnd, WM_POST, WM_POST, PM_REMOVE);) DispatchMessageW(&m);      // what has arrived is in the first frame
    s_ready = true;
    DoFrame();                              // draw before showing, so there is never an empty window
    s_ui.stats.startup_ms = SinceProcessStart();
    if (desc.id) SetPropW(s_hwnd, kIdProp, (HANDLE)(ULONG_PTR)desc.id);      // before showing it, which can draw the next frame already
    ShowWindow(s_hwnd, there && was.max ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);

    while (Pump()) {
        bool due = Now() >= s_state.wake_at;
        if (!IsIconic(s_hwnd) && (s_state.want_frames > 0 || s_state.animating || due)) {
            GfxWait();                      // wait first, then read input, so frames use the freshest events
            if (!Pump()) break;
            DoFrame();
            RunLater();
        } else {
            double left = s_state.wake_at - Now();
            DWORD ms = IsIconic(s_hwnd) || left > 1e6 ? INFINITE : (DWORD)Max(1.0, left * 1000);
            MsgWaitForMultipleObjectsEx(0, nullptr, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }
    DragFinish();
    return 0;
}

} // namespace haft
