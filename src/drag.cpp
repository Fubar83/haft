// Files dragged from and to any program, through OLE. Apps that never call Drop() or DragFiles() do not link any of this.
#include "internal.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl_core.h>
#include <stddef.h>
#include <stdio.h>
#include <new>

namespace haft {

static FileDrop s_drop;
static Arr<wchar_t> s_paths;            // what s_drop.paths points to
static Arr<wchar_t> s_out;              // what DragFiles was given
static bool (*s_fetch)(Ui&, Arr<wchar_t>&);     // makes files of it, if it is none yet
static wchar_t s_into[1024];            // what DropInto starts
static wchar_t s_save[1024];            // where SaveDrop wants the content
static void (*s_saved)(Ui&, const wchar_t*, int, int);
static wchar_t s_said[1024];            // the folder the drag image names
static Effect s_said_effect;

// A drop whose files are still being copied. The source has to keep them until then.
struct Pending { IDataObjectAsyncCapability* async; bool done; };
static Pending* s_taken;

static CLIPFORMAT Format(const wchar_t* name) { return (CLIPFORMAT)RegisterClipboardFormatW(name); }

static bool Has(IDataObject* d, CLIPFORMAT cf) {
    FORMATETC f{cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return d->QueryGetData(&f) == S_OK;
}
static DWORD GetNumber(IDataObject* d, CLIPFORMAT cf) {
    FORMATETC f{cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    DWORD v = 0;
    if (d->GetData(&f, &m) != S_OK) return 0;
    if (DWORD* p = (DWORD*)GlobalLock(m.hGlobal)) { v = *p; GlobalUnlock(m.hGlobal); }
    ReleaseStgMedium(&m);
    return v;
}
static void SetBlock(IDataObject* d, CLIPFORMAT cf, const void* data, size_t size) {
    FORMATETC f{cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    m.tymed = TYMED_HGLOBAL;
    m.hGlobal = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!m.hGlobal) return;
    memcpy(GlobalLock(m.hGlobal), data, size);
    GlobalUnlock(m.hGlobal);
    if (FAILED(d->SetData(&f, &m, TRUE))) GlobalFree(m.hGlobal);
}

static void ReadPaths(IDataObject* d) {
    s_paths.Clear();
    s_drop.count = 0;
    if (s_drop.own && s_fetch) {
        memcpy(s_paths.Grow(s_out.n), s_out.data, s_out.n * sizeof(wchar_t));
        for (const wchar_t* p = s_paths.data; *p; p += wcslen(p) + 1) s_drop.count++;
        s_drop.paths = s_paths.data;
        return;
    }
    FORMATETC f{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    if (d->GetData(&f, &m) == S_OK) {
        HDROP h = (HDROP)m.hGlobal;
        s_drop.count = (int)DragQueryFileW(h, 0xFFFFFFFF, nullptr, 0);
        for (int i = 0; i < s_drop.count; i++) {
            UINT n = DragQueryFileW(h, i, nullptr, 0) + 1;
            DragQueryFileW(h, i, s_paths.Grow(n), n);
        }
        ReleaseStgMedium(&m);
    }
    s_paths.Push(0);
    s_drop.paths = s_paths.data;
}

// "Move to Documents", next to the dragged picture.
static void Say(IDataObject* d, Effect e, const wchar_t* folder) {
    if (e == s_said_effect && !wcscmp(folder, s_said)) return;      // a folder and a program never share a path
    s_said_effect = e;
    wcsncpy_s(s_said, folder, _TRUNCATE);
    DROPDESCRIPTION t{DROPIMAGE_INVALID, L"", L""};
    if (folder[0]) {
        const wchar_t* leaf = wcsrchr(folder, '\\');
        t.type = e == Effect::Copy ? DROPIMAGE_COPY : e == Effect::Move ? DROPIMAGE_MOVE : DROPIMAGE_NONE;
        if (e != Effect::None) {
            wcscpy_s(t.szMessage, s_drop.open ? L"Open with %1" : e == Effect::Copy ? L"Copy to %1" : L"Move to %1");
            wcsncpy_s(t.szInsert, leaf && leaf[1] ? leaf + 1 : folder, _TRUNCATE);
        }
    }
    SetBlock(d, Format(CFSTR_DROPDESCRIPTION), &t, sizeof t);
}

// ---------------------------------------------------- content that is no file yet
// The source describes the files, and then hands out what is in each of them. The names come from another program, so
// they must not lead out of the folder.
static bool Whole(HANDLE h, const void* data, size_t size) {
    for (size_t at = 0; at < size;) {
        DWORD did = 0, n = (DWORD)Min<size_t>(size - at, 1 << 24);
        if (!WriteFile(h, (const char*)data + at, n, &did, nullptr) || !did) return false;
        at += did;
    }
    return true;
}
static bool SaveOne(IDataObject* d, int i, const FILEDESCRIPTORW& x, const wchar_t* path) {
    FORMATETC f{Format(CFSTR_FILECONTENTS), nullptr, DVASPECT_CONTENT, i, TYMED_ISTREAM | TYMED_HGLOBAL | TYMED_ISTORAGE};
    STGMEDIUM m{};
    HRESULT hr = d->GetData(&f, &m);
    for (DWORD one : {(DWORD)TYMED_ISTREAM, (DWORD)TYMED_HGLOBAL, (DWORD)TYMED_ISTORAGE}) if (hr != S_OK) { f.tymed = one; m = {}; hr = d->GetData(&f, &m); }
    if (hr != S_OK) return false;
    bool ok = false;
    if (m.tymed == TYMED_ISTORAGE) {
        IStorage* out = nullptr;
        if (SUCCEEDED(StgCreateDocfile(path, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, &out))) {
            ok = SUCCEEDED(m.pstg->CopyTo(0, nullptr, nullptr, out)) && SUCCEEDED(out->Commit(STGC_DEFAULT));
            out->Release();
        }
    } else {
        HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            if (m.tymed == TYMED_HGLOBAL) {
                size_t n = GlobalSize(m.hGlobal);
                u64 said = (u64)x.nFileSizeHigh << 32 | x.nFileSizeLow;
                if (x.dwFlags & FD_FILESIZE && said < n) n = (size_t)said;      // the block may be larger
                if (const void* p = GlobalLock(m.hGlobal)) { ok = Whole(h, p, n); GlobalUnlock(m.hGlobal); }
                else ok = !n;
            } else if (m.tymed == TYMED_ISTREAM) {
                constexpr ULONG kPart = 256 << 10;
                void* part = malloc(kPart);
                m.pstm->Seek({}, STREAM_SEEK_SET, nullptr);     // by custom it stands at the end of what was written
                for (ok = part != nullptr; ok;) {
                    ULONG n = 0;
                    HRESULT r = m.pstm->Read(part, kPart, &n);
                    if (FAILED(r)) ok = false;
                    else if (!n) break;
                    else ok = Whole(h, part, n);
                }
                free(part);
            }
            if (ok && x.dwFlags & FD_WRITESTIME) SetFileTime(h, nullptr, nullptr, &x.ftLastWriteTime);
            CloseHandle(h);
        }
    }
    ReleaseStgMedium(&m);
    if (!ok) DeleteFileW(path);
    return ok;
}
// Turns a name into one that is safe below the folder. False if nothing is left of it.
static bool SafeName(const wchar_t* in, wchar_t (&out)[MAX_PATH]) {
    int n = 0, from = 0;
    for (const wchar_t* p = in;; p++) {
        bool end = !*p || *p == '\\' || *p == '/';
        if (!end) { if (n < MAX_PATH - 2) out[n++] = *p < 32 || wcschr(L":*?\"<>|", *p) ? L'_' : *p; continue; }
        while (n > from && (out[n - 1] == '.' || out[n - 1] == ' ')) n--;
        int stem = 0;       // some names are those of devices, whatever comes after the dot
        while (from + stem < n && out[from + stem] != '.') stem++;
        bool device = false;
        for (const wchar_t* w : {L"con", L"prn", L"aux", L"nul"}) device |= stem == 3 && !_wcsnicmp(out + from, w, 3);
        for (const wchar_t* w : {L"com", L"lpt"}) device |= stem == 4 && !_wcsnicmp(out + from, w, 3) && out[from + 3] >= '0' && out[from + 3] <= '9';
        if (device && n < MAX_PATH - 2) { memmove(out + from + 1, out + from, (n - from) * sizeof(wchar_t)); out[from] = '_'; n++; }
        if (n > from) { if (*p) out[n++] = '\\'; from = n; }
        if (!*p) break;
    }
    while (n && out[n - 1] == '\\') n--;
    out[n] = 0;
    return n > 0;
}
static int SaveAll(IDataObject* d, const wchar_t* folder, int& failed) {
    FORMATETC f{Format(CFSTR_FILEDESCRIPTORW), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    int saved = 0;
    failed = 0;
    if (d->GetData(&f, &m) != S_OK) return 0;
    if (const FILEGROUPDESCRIPTORW* g = (const FILEGROUPDESCRIPTORW*)GlobalLock(m.hGlobal)) {
        size_t size = GlobalSize(m.hGlobal), head = offsetof(FILEGROUPDESCRIPTORW, fgd);
        int count = size < head ? 0 : (int)Min<size_t>(g->cItems, (size - head) / sizeof(FILEDESCRIPTORW));
        for (int i = 0; i < count; i++) {
            FILEDESCRIPTORW x = g->fgd[i];
            x.cFileName[MAX_PATH - 1] = 0;
            wchar_t name[MAX_PATH], path[1024 + MAX_PATH + 16];
            if (!SafeName(x.cFileName, name)) { failed++; continue; }
            int root = swprintf_s(path, folder[0] == '\\' && folder[1] == '\\' && folder[2] != '?' ? L"\\\\?\\UNC%s\\" : folder[0] == '\\' ? L"%s\\" : L"\\\\?\\%s\\", folder[0] == '\\' && folder[2] != '?' ? folder + 1 : folder);
            wcscat_s(path, name);
            for (wchar_t* p = path + root; *p; p++) if (*p == '\\') { *p = 0; CreateDirectoryW(path, nullptr); *p = '\\'; }
            if (x.dwFlags & FD_ATTRIBUTES && x.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { CreateDirectoryW(path, nullptr); saved++; continue; }
            // Two attachments may well have the same name.
            wchar_t *leaf = wcsrchr(path, '\\'), *dot = wcsrchr(leaf, '.'), end[MAX_PATH];
            if (!dot || dot == leaf + 1) dot = path + wcslen(path);
            wcscpy_s(end, dot);
            for (int k = 2; k < 1000 && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; k++) swprintf_s(dot, ARRAYSIZE(path) - (dot - path), L" (%d)%s", k, end);
            if (SaveOne(d, i, x, path)) saved++; else failed++;
        }
        GlobalUnlock(m.hGlobal);
    }
    ReleaseStgMedium(&m);
    return saved;
}
struct SaveJob {
    wchar_t folder[1024];
    void (*done)(Ui&, const wchar_t*, int, int);
    IStream* passed;                    // the source, on its way to the other thread
    IDataObjectAsyncCapability* async;
    int saved, failed;
    volatile LONG over;
};
static Ui* s_ui;
static Arr<SaveJob*> s_saving;
static DWORD WINAPI SaveThread(void* ctx) {
    SaveJob* j = (SaveJob*)ctx;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IDataObject* d = nullptr;
    if (SUCCEEDED(CoGetInterfaceAndReleaseStream(j->passed, IID_PPV_ARGS(&d)))) { j->saved = SaveAll(d, j->folder, j->failed); d->Release(); }
    CoUninitialize();
    InterlockedExchange(&j->over, 1);
    return 0;
}
static void CALLBACK SaveTimer(HWND, UINT, UINT_PTR timer, DWORD) {
    for (int i = s_saving.n; i--;) {
        SaveJob* j = s_saving[i];
        if (!j->over) continue;
        s_saving.Remove(i);
        j->async->EndOperation(j->failed || !j->saved ? E_FAIL : S_OK, nullptr, DROPEFFECT_COPY);
        j->async->Release();
        j->done(*s_ui, j->folder, j->saved, j->failed);
        free(j);
        s_ui->Redraw();
    }
    if (!s_saving.n) KillTimer(nullptr, timer);
}
static DWORD Save(Ui& ui, IDataObject* d) {
    int failed = 0;
    BOOL can = FALSE;
    IDataObjectAsyncCapability* a = nullptr;
    SaveJob* j = (SaveJob*)calloc(1, sizeof(SaveJob));
    if (!j) abort();
    s_ui = &ui;
    wcscpy_s(j->folder, s_save);
    j->done = s_saved;
    if (SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&a))) && SUCCEEDED(a->GetAsyncMode(&can)) && can && SUCCEEDED(CoMarshalInterThreadInterfaceInStream(IID_IDataObject, d, &j->passed))) {
        if (SUCCEEDED(a->StartOperation(nullptr))) {
            j->async = a;
            HANDLE t = CreateThread(nullptr, 0, SaveThread, j, 0, nullptr);
            if (!t) SaveThread(j); else CloseHandle(t);
            s_saving.Push(j);
            if (s_saving.n == 1) SetTimer(nullptr, 0, 30, SaveTimer);
            return DROPEFFECT_COPY;
        }
        CoReleaseMarshalData(j->passed);
        j->passed->Release();
    }
    if (a) a->Release();
    free(j);
    HCURSOR was = ::SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    int saved = SaveAll(d, s_save, failed);
    ::SetCursor(was);
    s_saved(ui, s_save, saved, failed);
    return saved && !failed ? DROPEFFECT_COPY : DROPEFFECT_NONE;
}

void DragFinish() {
    for (MSG m; s_saving.n && GetMessageW(&m, nullptr, 0, 0) > 0;) DispatchMessageW(&m);
}

struct Target : IDropTarget {
    IDataObject* data = nullptr;
    IDropTargetHelper* helper = nullptr;
    bool usable = false;

    STDMETHODIMP QueryInterface(REFIID r, void** p) override {
        if (r == IID_IUnknown || r == IID_IDropTarget) { *p = this; return S_OK; }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }        // lives as long as the program
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    void Update(DWORD keys, POINTL pt, DWORD allowed) {
        s_drop.over = usable && !st->menu;
        s_drop.mods = (keys & MK_CONTROL ? ModCtrl : 0) | (keys & MK_SHIFT ? ModShift : 0) | (keys & MK_ALT ? ModAlt : 0);
        if (keys & (MK_LBUTTON | MK_RBUTTON)) s_drop.right = keys & MK_RBUTTON;     // none is down any more when dropping
        s_drop.copy_ok = allowed & DROPEFFECT_COPY;
        s_drop.move_ok = allowed & DROPEFFECT_MOVE;
        st->dropping = s_drop.over;
        POINT p{pt.x, pt.y};
        ScreenToClient(ui->hwnd, &p);
        ui->mouse = {(p.x + 0.5f) / ui->scale, (p.y + 0.5f) / ui->scale};
        s_drop.effect = Effect::None;
        s_drop.folder[0] = 0;
        s_drop.open = false;
        DrawFrame();                    // the app says what would happen here
        if (!s_drop.over) s_drop.effect = Effect::None;
    }
    void Leave() {
        if (data) Say(data, Effect::None, L"");
        if (data) data->Release();
        data = nullptr;
        s_drop.over = s_drop.dropped = st->dropping = false;
        ui->mouse = {-1e5f, -1e5f};
        ui->Redraw();
    }

    STDMETHODIMP DragEnter(IDataObject* d, DWORD keys, POINTL pt, DWORD* effect) override {
        if (data) Leave();
        data = d;
        d->AddRef();
        s_said[0] = 0;
        ReadPaths(d);
        s_drop.preferred = (Effect)(GetNumber(d, Format(CFSTR_PREFERREDDROPEFFECT)) & 3);
        if (s_drop.preferred != Effect::Copy && s_drop.preferred != Effect::Move) s_drop.preferred = Effect::None;
        usable = s_drop.count || Has(d, Format(CFSTR_FILEDESCRIPTORW));
        Update(keys, pt, *effect);
        Say(d, s_drop.effect, s_drop.folder);
        *effect &= (DWORD)s_drop.effect;
        POINT p{pt.x, pt.y};
        if (helper) helper->DragEnter(ui->hwnd, d, &p, *effect);
        return S_OK;
    }
    STDMETHODIMP DragOver(DWORD keys, POINTL pt, DWORD* effect) override {
        Update(keys, pt, *effect);
        if (data) Say(data, s_drop.effect, s_drop.folder);
        *effect &= (DWORD)s_drop.effect;
        POINT p{pt.x, pt.y};
        if (helper) helper->DragOver(&p, *effect);
        return S_OK;
    }
    STDMETHODIMP DragLeave() override {
        if (helper) helper->DragLeave();
        Leave();
        return S_OK;
    }

    // On a program: Windows starts it with the files.
    static DWORD Hand(IDataObject* d, DWORD keys, POINTL pt, DWORD allowed) {
        IShellItem* it = nullptr;
        IDropTarget* t = nullptr;
        DWORD e = allowed;
        if (SUCCEEDED(SHCreateItemFromParsingName(s_into, nullptr, IID_PPV_ARGS(&it)))) {
            it->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&t));
            it->Release();
        }
        if (!t) return DROPEFFECT_NONE;
        if (SUCCEEDED(t->DragEnter(d, keys | MK_LBUTTON, pt, &e))) {
            e = allowed;
            t->DragOver(keys | MK_LBUTTON, pt, &e);
            e = allowed;
            t->Drop(d, keys, pt, &e);
        }
        t->Release();
        return e;
    }

    STDMETHODIMP Drop(IDataObject* d, DWORD keys, POINTL pt, DWORD* effect) override {
        DWORD allowed = *effect;
        POINT p{pt.x, pt.y};
        d->AddRef();
        ReadPaths(d);                   // some programs only create the files now
        SetForegroundWindow(ui->hwnd);
        s_taken = nullptr;
        s_into[0] = s_save[0] = 0;
        s_drop.dropped = true;
        Update(keys, pt, allowed);
        s_drop.dropped = false;
        *effect = allowed & (DWORD)s_drop.effect;
        if (helper) helper->Drop(d, &p, *effect);
        Pending* job = s_taken;
        s_taken = nullptr;
        bool moved = s_drop.effect == Effect::Move, open = s_drop.open;
        Leave();
        if (s_save[0]) *effect = Save(*ui, d);
        else if (s_into[0]) {
            *effect = Hand(d, keys, pt, allowed);
            if (open) *effect &= ~DROPEFFECT_MOVE;      // the source must not delete what a program was given
        }
        else {
            if (!job) *effect = DROPEFFECT_NONE;        // the app will ask first, or did nothing
            else if (moved) {
                // We move the files ourselves. Telling the source about a move would make it delete them.
                DWORD none = DROPEFFECT_NONE, move = DROPEFFECT_MOVE;
                SetBlock(d, Format(CFSTR_PERFORMEDDROPEFFECT), &none, sizeof none);
                SetBlock(d, Format(CFSTR_LOGICALPERFORMEDDROPEFFECT), &move, sizeof move);
                *effect = DROPEFFECT_NONE;
            }
            if (job) Wait(d, job);
        }
        d->Release();
        ui->Redraw();
        return S_OK;
    }

    // The source may delete the files as soon as it hears back, so either agree on hearing later or do not return yet.
    void Wait(IDataObject* d, Pending* job) {
        BOOL can = FALSE;
        IDataObjectAsyncCapability* a = nullptr;
        if (!job->done && SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&a))) && SUCCEEDED(a->GetAsyncMode(&can)) && can && SUCCEEDED(a->StartOperation(nullptr))) {
            job->async = a;             // DropDone ends it
            return;
        }
        if (a) a->Release();
        SetTimer(ui->hwnd, 1, 15, nullptr);
        MSG m;
        while (!job->done) {
            if (GetMessageW(&m, nullptr, 0, 0) <= 0) { PostQuitMessage(0); break; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        KillTimer(ui->hwnd, 1);
        if (job->done) free(job);
    }

    Ui* ui = nullptr;
    UiState* st = nullptr;
};
static Target* s_target;

FileDrop& Ui::Drop() {
    if (!s_target) {
        static Target t;
        t.ui = this;
        t.st = st;
        s_target = &t;
        Later([](Ui& ui) {              // after the first frame, so it does not delay the start
            OleInitialize(nullptr);
            CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&s_target->helper));
            RegisterDragDrop(ui.hwnd, s_target);
        });
    }
    return s_drop;
}

void Ui::DropInto(const wchar_t* program) { wcsncpy_s(s_into, program, _TRUNCATE); }
void Ui::SaveDrop(const wchar_t* folder, void (*done)(Ui&, const wchar_t*, int, int)) {
    wcsncpy_s(s_save, folder, _TRUNCATE);
    s_saved = done;
}

void* Ui::TakeDrop() {
    if (!s_taken) s_taken = (Pending*)calloc(1, sizeof(Pending));
    return s_taken;
}
void Ui::DropDone(void* token, bool ok) {
    Pending* p = (Pending*)token;
    if (!p) return;
    p->done = true;
    if (!p->async) return;              // Wait sees it
    p->async->EndOperation(ok ? S_OK : E_FAIL, nullptr, DROPEFFECT_COPY);
    p->async->Release();
    free(p);
}

int PathsToIds(const wchar_t* paths, Arr<_ITEMIDLIST*>& ids) {
    // Asking the parent folder for each name is far quicker than starting from the desktop every time.
    wchar_t dir[1024] = L"";
    PIDLIST_ABSOLUTE parent = nullptr;
    IShellFolder* sf = nullptr;
    int folders = 0;
    for (const wchar_t* p = paths; *p; p += wcslen(p) + 1) {
        const wchar_t* leaf = wcsrchr(p, '\\');
        size_t n = leaf ? leaf - p + 1 : 0;
        if (!n || !leaf[1] || n >= ARRAYSIZE(dir)) {
            folders++;
            if (PIDLIST_ABSOLUTE id = ILCreateFromPathW(p)) ids.Push(id);
            continue;
        }
        if (_wcsnicmp(dir, p, n) || dir[n]) {
            Release(sf);
            ILFree(parent);
            folders++;
            memcpy(dir, p, n * sizeof(wchar_t));
            dir[n] = 0;
            parent = ILCreateFromPathW(dir);
            if (parent) SHBindToObject(nullptr, parent, nullptr, IID_PPV_ARGS(&sf));
        }
        PIDLIST_RELATIVE child = nullptr;
        if (sf && SUCCEEDED(sf->ParseDisplayName(nullptr, nullptr, (LPWSTR)leaf + 1, nullptr, &child, nullptr))) {
            if (PIDLIST_ABSOLUTE id = ILCombine(parent, child)) ids.Push(id);
            CoTaskMemFree(child);
        }
    }
    Release(sf);
    ILFree(parent);
    return folders;
}

// Files that are made when they are dropped. Until then other programs see where they will come from, which is enough for
// them to say what they would do.
struct LateFiles final : IDataObject {
    LONG refs = 1;
    IDataObject* rest;              // keeps what else belongs to a drag, such as its picture

    explicit LateFiles(IDataObject* d) : rest(d) {}
    static bool Files(const FORMATETC* f) { return f->cfFormat == CF_HDROP; }
    STDMETHODIMP QueryInterface(REFIID r, void** p) override {
        if (r == IID_IUnknown || r == IID_IDataObject) { *p = this; AddRef(); return S_OK; }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n) { rest->Release(); free(this); }
        return n;
    }
    STDMETHODIMP GetData(FORMATETC* f, STGMEDIUM* m) override {
        if (!Files(f)) return rest->GetData(f, m);
        if (!(f->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
        *m = {};
        m->hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + s_out.n * sizeof(wchar_t));
        if (!m->hGlobal) return E_OUTOFMEMORY;
        m->tymed = TYMED_HGLOBAL;
        DROPFILES* d = (DROPFILES*)GlobalLock(m->hGlobal);
        d->pFiles = sizeof(DROPFILES);
        d->fWide = TRUE;
        memcpy(d + 1, s_out.data, s_out.n * sizeof(wchar_t));
        GlobalUnlock(m->hGlobal);
        return S_OK;
    }
    STDMETHODIMP GetDataHere(FORMATETC* f, STGMEDIUM* m) override { return rest->GetDataHere(f, m); }
    STDMETHODIMP QueryGetData(FORMATETC* f) override { return Files(f) ? S_OK : rest->QueryGetData(f); }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC* f, FORMATETC* o) override { return rest->GetCanonicalFormatEtc(f, o); }
    STDMETHODIMP SetData(FORMATETC* f, STGMEDIUM* m, BOOL own) override { return rest->SetData(f, m, own); }
    STDMETHODIMP EnumFormatEtc(DWORD way, IEnumFORMATETC** e) override {
        if (way != DATADIR_GET) return rest->EnumFormatEtc(way, e);
        FORMATETC f{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        return SHCreateStdEnumFmtEtc(1, &f, e);
    }
    STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};
struct LateSource final : IDropSource {
    Ui* ui;
    DWORD effect = 0;

    explicit LateSource(Ui* u) : ui(u) {}
    STDMETHODIMP QueryInterface(REFIID r, void** p) override {
        if (r == IID_IUnknown || r == IID_IDropSource) { *p = this; return S_OK; }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }        // outlives the drag
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP QueryContinueDrag(BOOL esc, DWORD keys) override {
        if (esc || keys & MK_RBUTTON) return DRAGDROP_S_CANCEL;
        if (keys & MK_LBUTTON) return S_OK;
        POINT p;
        GetCursorPos(&p);
        if (!effect || GetAncestor(WindowFromPoint(p), GA_ROOT) == ui->hwnd) return DRAGDROP_S_DROP;
        HCURSOR was = ::SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        bool ok = s_fetch(*ui, s_out);
        ::SetCursor(was);
        return ok ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL;
    }
    STDMETHODIMP GiveFeedback(DWORD e) override { effect = e; return DRAGDROP_S_USEDEFAULTCURSORS; }
};

void Ui::DragFiles(Arr<wchar_t> paths) { DragFiles(paths, nullptr); }
void Ui::DragFiles(Arr<wchar_t> paths, bool (*fetch)(Ui&, Arr<wchar_t>&)) {
    if (s_drop.own) { paths.Free(); return; }
    Drop();
    s_out.Free();
    s_out = paths;
    s_fetch = fetch;
    s_drop.own = true;
    Later([](Ui& ui) {
        Arr<_ITEMIDLIST*> ids;
        IShellItemArray* items = nullptr;
        IDataObject* d = nullptr;
        if (s_fetch) {
            IDataObject* rest = nullptr;
            void* m = SUCCEEDED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&rest))) ? malloc(sizeof(LateFiles)) : nullptr;
            if (m) d = ::new (m) LateFiles(rest);
            else if (rest) rest->Release();
        } else PathsToIds(s_out.data, ids);
        if (ids.n && SUCCEEDED(SHCreateShellItemArrayFromIDLists(ids.n, (PCIDLIST_ABSOLUTE*)ids.data, &items))) {
            items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&d));
            items->Release();
        }
        for (auto id : ids) ILFree(id);
        ids.Free();
        // From here on the mouse belongs to OLE, which never shows us the button going up.
        Input& in = ui.st->in;
        for (int i = 0; i < 5; i++) in.down[i] = in.pressed[i] = in.released[i] = false;
        ui.st->active = 0;
        ReleaseCapture();
        if (d && (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) {
            DWORD effect = 0;
            LateSource late(&ui);
            SHDoDragDrop(ui.hwnd, d, s_fetch ? &late : nullptr, s_fetch ? DROPEFFECT_COPY : DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
        }
        Release(d);
        s_drop.own = false;
        ui.Redraw();
    });
    Redraw();
}

} // namespace haft
