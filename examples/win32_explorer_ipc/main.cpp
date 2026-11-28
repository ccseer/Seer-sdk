// Seer Full Win32 IPC & Simulated Tree/List Explorer Example (Entry Point)
//
// Architecture (UI and business logic decoupled):
//   - async_pipe_client.h       : Overlapped Named Pipe JSON-RPC 2.0 client
//   - seer_ipc_service.h        : Seer IPC protocol dispatch & JSON-RPC helpers
//   - ui/file_browser.h         : Pure filesystem enumeration & selection model
//   - ui/explorer_window.h/.cpp : Pure Win32 GUI shell (TreeView, ListView,
//   Tabs)
//   - main.cpp (this file)      : Application entry point

// clang-format off
#include <Windows.h>
#include <CommCtrl.h>
#include <shellapi.h>
#include <objbase.h>
// clang-format on

#include <string>

#include "ui/explorer_window.h"

#ifdef _MSC_VER
#pragma comment(lib, "User32.lib")
#pragma comment(lib, "Gdi32.lib")
#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Comdlg32.lib")
#pragma comment(lib, "Ole32.lib")

#pragma comment(                                                                     \
    linker,                                                                          \
    "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' "   \
    "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' " \
    "language='*'\"")
#endif

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int)
{
#ifdef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    using SetDpiCtxFn = BOOL(WINAPI *)(DPI_AWARENESS_CONTEXT);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<SetDpiCtxFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }
#endif

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES
                 | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc     = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring initialRoot;
    if (argv && argc > 1) {
        initialRoot = argv[1];
    }
    if (argv) {
        LocalFree(argv);
    }

    seer_example::ExplorerWindow app(hInst);
    int exitCode = 1;
    if (app.createAndShow(initialRoot)) {
        exitCode = app.runMessageLoop();
    }

    if (SUCCEEDED(coHr)) {
        CoUninitialize();
    }
    return exitCode;
}
