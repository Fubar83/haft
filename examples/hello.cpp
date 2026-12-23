// The smallest app: a window with one button.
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
