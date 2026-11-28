# Win32 Tree/List Explorer & Full Seer IPC Sample

A standalone, pure-Win32 C++17 GUI application (no Qt or external JSON library) that simulates a **TreeView + ListView File Explorer** and exposes interactive controls for **all Seer IPC interfaces**.

## What It Demonstrates

1. **Simulated Win32 Tree/List File Explorer**:
   - **Left pane (`WC_TREEVIEWW`)**: Directory tree with lazy subdirectory expansion (`TVN_ITEMEXPANDINGW`), drive-root switching, and automatic cleanup of path `lParam`s on `TVN_DELETEITEMW`.
   - **Center pane (`WC_LISTVIEWW`, `LVS_REPORT`)**: Lists `..`, folders, and files with Type, Size, and Modified columns; tracks the currently selected path across TreeView and ListView.
   - **Spacebar Integration**: When focused inside this window, pressing **Spacebar** triggers Seer's `SEER_REQUEST_PATH (4000)` -> synchronous `SEER_RESPONSE_PATH (4001)` using the active Tree/List selection.
2. **Dynamic Explorer Registration (`4002` / `4003` & `SEER_CORE_READY`)**:
   - Registers `topHwnd` with `SEER_REGISTER_EXPLORER (4002)` on startup, unregisters with `4003` on exit, handles `SEER_CORE_READY` restarts (re-registering + reconnecting pipe), and configures `ChangeWindowMessageFilterEx` for UIPI compatibility.
3. **Overlapped Named Pipe JSON-RPC 2.0 (`async_pipe_client.h`)**:
   - Connects to `\\.\pipe\Seer.IPC.v2.<SessionId>` with `0x0012018B`, `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION | FILE_FLAG_OVERLAPPED`, `PIPE_READMODE_MESSAGE`, and `GetNamedPipeServerSessionId` + `GetSecurityInfo` owner SID verification.
   - Dedicated reader thread using `WaitForMultipleObjects` + `CancelIoEx` so `seer.events.subscribe` async notifications (`"method": "seer.event"`) never block outgoing RPC writes.
4. **`WM_COPYDATA` JSON-RPC 2.0 (`6000` / `6001`)**:
   - Toggle **"Use WM_COPYDATA 6000 (instead of Pipe)"** on Tab 0 to route JSON-RPC requests through `SEER_V2_REQUEST (6000)` and receive `SEER_V2_RESPONSE (6001)` synchronously in `WndProc`.
5. **All IPC v2 & Legacy Interfaces**:
   - **Tab 0 (`Pipe / Explorer`)**: `seer.getInfo`, `seer.app.getState`, `seer.viewers.list`, `seer.viewers.resolve`, `seer.explorer.register/unregister/suspend`, `seer.events.subscribe/unsubscribe`, `4002`/`4003`.
   - **Tab 1 (`Preview / Actions`)**: `seer.preview.open` (with `mode`, `ifAlreadyOpen`, `viewer`, `seekMs`, `focus`), `close`, `getState`, `list`, `switchViewer`, `reload`, `separate`, `closeAllSub`, `reveal`, `openDefault`, `getProperties`, `capture`, `listControls`, `triggerControl`, `listViewerActions`, `triggerViewerAction`.
   - **Tab 2 (`Window / Plugins`)**: `seer.window.focus`, `pin`, `waggle`, `showToast`, `setBounds`, `setFullscreen`, `setInspector`; `seer.plugins.list`, `install`, `upgrade`, `remove` (with `dryRun` preflight checked by default).
   - **Tab 3 (`Legacy (5000-5010)`)**: `5000`–`5010` via `seer/ipclegacyhelper.h`.

## Architecture (Decoupled UI & Logic)

- `async_pipe_client.h`: Overlapped Named Pipe JSON-RPC 2.0 client (`AsyncPipeClient`), dedicated reader thread, and frame demuxing (`"id"`/`"result"`/`"error"` vs `"seer.event"`).
- `seer_ipc_service.h`: Pure Seer IPC business logic (`SeerIpcService`) handling Named Pipe / `WM_COPYDATA 6000` switching, `4000`–`4003` + `SEER_CORE_READY`, all JSON-RPC v2 methods, JSON response extraction, and legacy `5000`–`5010`.
- `ui/file_browser.h`: Pure Win32 filesystem enumeration and Tree/List selection model (`FileBrowserModel`) with zero UI/HWND dependencies.
- `ui/explorer_window.h` / `ui/explorer_window.cpp`: Pure Win32 GUI shell (`ExplorerWindow`) for TreeView, ListView, Tab controls, layout, and `WndProc` marshaling.
- `main.cpp`: Thin `wWinMain` entry point.

## Build

No Qt dependency is required — only MSVC (or Windows SDK) and CMake. The CRT is linked statically (`/MT`), so the resulting `SeerWin32ExplorerIpc.exe` runs as a single standalone executable using only built-in Windows system DLLs:

```powershell
cmake -S examples/win32_explorer_ipc -B build_win32_ipc
cmake --build build_win32_ipc --config Release
```

Or directly with `cl.exe` from an x64 Native Tools Command Prompt:

```bat
cl /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN ^
   /I . examples\win32_explorer_ipc\main.cpp examples\win32_explorer_ipc\ui\explorer_window.cpp ^
   /Fe:SeerWin32ExplorerIpc.exe ^
   user32.lib gdi32.lib comctl32.lib advapi32.lib shell32.lib comdlg32.lib ole32.lib
```

## Run

```powershell
.\build_win32_ipc\Release\SeerWin32ExplorerIpc.exe "C:\Users\Public"
```
