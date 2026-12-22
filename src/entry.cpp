// Replaces the CRT's startup code, which would otherwise be a fifth of a small app. Used in Release via /ENTRY.
// The UCRT itself lives in ucrtbase.dll and initialises on load; only static constructors are left to us.
#include <windows.h>
#include <stdio.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int);

using Init = void(__cdecl*)();
#pragma section(".CRT$XCA", read)
#pragma section(".CRT$XCZ", read)
extern "C" __declspec(allocate(".CRT$XCA")) const Init flint_init_first = nullptr;
extern "C" __declspec(allocate(".CRT$XCZ")) const Init flint_init_last = nullptr;

extern "C" void __cdecl flint_entry() {
    // The stock startup does this too: it makes %s mean a wide string in the wide printf functions.
    *__local_stdio_printf_options() |= _CRT_INTERNAL_PRINTF_LEGACY_WIDE_SPECIFIERS;
    for (const Init* f = &flint_init_first; f < &flint_init_last; f++) if (*f) (*f)();
    ExitProcess(wWinMain(GetModuleHandleW(nullptr), nullptr, GetCommandLineW(), SW_SHOWDEFAULT));
}
