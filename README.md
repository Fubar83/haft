# Haft

A small, fast, immediate-mode UI library for native Windows apps, in C++20.
Direct3D 11 draws everything in one instanced draw call, DirectWrite rasterises glyphs into an atlas,
and nothing is drawn while nothing changes. No dependencies beyond Windows itself.

A haft is the handle of a blade: the part you hold. The blade is [Dirk](https://github.com/Fubar83/dirk), a two-pane file manager
built on this library, which also has a gallery of all components.

## Build

```powershell
cmake -S . -B build
cmake --build build --config Release
.\build\Release\hello.exe
```

Runs on Windows 10 version 1703 and later, 64-bit and 32-bit. Needs Visual Studio 2022 and a Windows 10/11 SDK. Mica needs Windows 11
22H2 or later; elsewhere the window is opaque.

## Use it in an app

Add it as a submodule, which pins the exact version your app was made with:

```powershell
git submodule add https://github.com/Fubar83/haft.git haft
```

```cmake
include(haft/cmake/settings.cmake)      # the same compiler settings as the library
add_subdirectory(haft)
add_executable(my_app WIN32 main.cpp)
target_link_libraries(my_app PRIVATE haft)
```

## One look for all apps

[docs/UX.md](docs/UX.md) says how apps on Haft look and behave: what each component is for and when not to use it, the keys that mean
the same everywhere, and what an app decides for itself. Read it before building one. [examples/starter.cpp](examples/starter.cpp) is a small app
that follows it, to start from.

## A minimal app

```cpp
#include "haft.h"
using namespace haft;

int __stdcall wWinMain(struct HINSTANCE__*, struct HINSTANCE__*, wchar_t*, int) {
    AppDesc app;
    app.title = L"Hello";
    app.frame = [](Ui& ui) {
        Rect r = ui.window;
        ui.Fill(r, ui.theme.window);
        Rect bar = r.CutTop(40);            // layout: cut pieces off a rectangle
        ui.CaptionArea(bar);
        ui.CaptionButtons(bar);
        if (ui.Button(r.Center(120, 34), L"Close", ButtonKind::Primary)) ui.Quit();
    };
    return Run(app);
}
```

Release builds start at `src/entry.cpp` instead of the C runtime's startup code, so `main` and functions registered
with `atexit` are not run. Global constructors are.

## Layout

| File | What it does |
|---|---|
| `include/haft.h` | The whole public API |
| `src/gfx.cpp`, `src/ui.hlsl` | Renderer |
| `src/text.cpp` | Fonts, fallback, glyph atlas |
| `src/images.cpp` | Image cache in one texture |
| `src/ui.cpp` | Ids, input, focus, animation, themes |
| `src/widgets.cpp`, `src/tabs.cpp` | Widgets, tab strip |
| `src/popup.cpp` | Menus, palette, dialogs, toasts, fuzzy matching |
| `src/hotkey.cpp` | Keys that the user chooses |
| `src/drag.cpp` | Drag and drop with other programs |
| `src/app.cpp`, `src/entry.cpp` | Window, message loop, frame scheduling; startup |
| `examples/hello.cpp` | The app above |
| `examples/starter.cpp` | An app with a side panel, a list and commands, to start from |
| `docs/UX.md` | How apps look and behave |

## Not done yet

- UI Automation (screen readers cannot see the controls)
- Complex text shaping (Arabic, Indic scripts, ligatures) and colour emoji
- Multi-line text editing
- Several windows in one process. Each window is a process of its own, and tabs can be dragged between them

## License

[MIT](LICENSE)
