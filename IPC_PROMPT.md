# Seer SDK IPC: AI Integration Guide

> For AI coding assistants. Use this document together with `seer/ipc.h` (`https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/seer/ipc.h`) as the source of truth when generating or reviewing Seer IPC code. If you do not have a local checkout of `Seer-sdk`, all mandatory Win32 constants, access masks, commands, and JSON-RPC schemas needed for basic integration are summarized below, and exact headers/examples are available under `https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/`. Do not invent protocol details.
>
> This document covers out-of-process IPC (Named Pipe JSON-RPC 2.0, `WM_COPYDATA` `6000/6001` JSON-RPC, Dynamic Explorer `4002/4003` registration, and legacy `WM_COPYDATA` commands). For preview plugins (Convert and DLL), see [Viewer_Plugin_PROMPT.md](Viewer_Plugin_PROMPT.md).

## AI workflow

1. Identify whether the user wants:
   - **Programmatic preview control / queries / event subscriptions (Named Pipe JSON-RPC 2.0 or `6000/6001`)**: `\\.\pipe\Seer.IPC.v2.<SessionId>` or `WM_COPYDATA` `6000/6001`.
   - **File-manager Spacebar integration (Dynamic Explorer)**: `SEER_REGISTER_EXPLORER (4002)` + `SEER_UNREGISTER_EXPLORER (4003)` + `SEER_CORE_READY` + `4000/4001`.
   - **Legacy / quick hotkey `WM_COPYDATA` commands**: `5000`, `5001`, `5004`-`5010` (`examples/legacy/` and `examples/autohotkey/seer.ahk`; see `seer/ipclegacyhelper.h`).
   - **Plugin package management (Named Pipe JSON-RPC 2.0)**: `seer.plugins.list/install/upgrade/remove` and `plugins.changed`; writes require a local `.zip` and are Named Pipe only.
2. **Prefer `examples/win32_explorer_ipc/` first for C++/Win32 integrations**: When generating or reviewing Win32 file-manager or full-featured Seer IPC code, **prioritize `examples/win32_explorer_ipc/`** over minimal snippets (`cpp_explorer` / `cpp_ipc`). Its logic is cleanly decoupled from the Win32 UI, so you can reuse `async_pipe_client.h` + `seer_ipc_service.h` directly in production apps and inspect `ui/file_browser.h` + `ui/explorer_window.h`/`.cpp` for TreeView/ListView Spacebar integration.
3. Read `seer/ipc.h` (and `seer/ipcv2helper.h` for C++ v2 pipe/explorer/6000 integration or `seer/ipclegacyhelper.h` for legacy `5000`–`5010`) and use their exact constants and `SEER_CLASS_NAME`.
4. Never use `%USERPROFILE%/Documents/Seer/explorers/*.json`: Seer no longer reads explorer JSON files.
5. For preview paths, send canonical absolute Windows paths (`file://` URI accepted by JSON-RPC `seer.preview.open`). For legacy Win32 path commands, send UTF-16LE with NUL terminator and byte-accurate `cbData`.
6. Handle Seer not running, startup timing (`SEER_CORE_READY`), stale HWNDs, invalid/relative paths, `sessionId` lifetime (`-32002` across restarts), and license/active gates.
7. Provide runnable code, dependencies, target bitness, and verification steps. Do not claim a test was run unless it was actually run.

## Win32 `WM_COPYDATA` Protocol

- Window class: `L"SeerWindowClass"` (`SEER_CLASS_NAME`). Standalone viewer is `L"SeerViewerWindowClass"` (`SEER_VIEWER_CLASS_NAME`); standalone viewer returns `FALSE` (`0`) for `4002`, `4003`, and `6000` and never starts the Named Pipe server.
- Transport: `SendMessageW` / `SendMessageTimeoutW` with `WM_COPYDATA = 0x004A`.
- `COPYDATASTRUCT` layout: 24 bytes on x64 (`dwData` @ 0, `cbData` @ 8, 4 bytes padding, `lpData` @ 16). In manual FFI/`ctypes`, size `ULONG_PTR`/`PVOID` for the caller's bitness (Windows WOW64 automatically thunks native 32-bit x86 `COPYDATASTRUCT` calls to 64-bit Seer).
- UTF-16LE string payloads (`4001`, `5000`, `5001`, `5006`, `5009`, `5010`): `cbData` is `(wcslen(s) + 1) * sizeof(wchar_t)`.
- `SEER_REGISTER_EXPLORER (4002)` / `SEER_UNREGISTER_EXPLORER (4003)` payloads: **fixed 8 bytes** (`ULONGLONG`, low 32 bits of sender's own `topHwnd`, zero-extended in the 8-byte struct; Seer normalizes via `GA_ROOT` and sign-extends bit 31). `wParam` **MUST** be a valid `HWND` (`IsWindow` true) owned by the calling process (typically `myTopHwnd`); passing `0` is always rejected (`FALSE`). Seer checks PID consistency between the target window and `(HWND)wParam` (`GetWindowThreadProcessId` owner) and returns `TRUE` (accepted) or `FALSE` (rejected / invalid `wParam` / not ready / viewer process / older Seer).
- Consecutive legacy `SEER_INVOKE_*` (`5000`/`5001`/`5009`/`5010`) calls should be spaced by >= 200 ms.
- Query commands (`5004`, `5007`, `5008`) may legitimately return `0`.
- Legacy `seer::sendPathCommand` (`seer/ipclegacyhelper.h`) only sends data; it does not canonicalize paths or truncate long paths.

| Command | Value | Payload | Direction / Meaning |
|---|---:|---|---|
| `SEER_REQUEST_PATH` | 4000 | none | Seer -> explorer: ask for selected path (reply synchronously within 150 ms) |
| `SEER_RESPONSE_PATH` | 4001 | UTF-16 path | Explorer -> Seer: selected absolute path response |
| `SEER_REGISTER_EXPLORER` | 4002 | `uint64` (`low32(topHwnd)`, 8 bytes) | Explorer -> Seer: register top-level window (returns `TRUE`/`FALSE`) |
| `SEER_UNREGISTER_EXPLORER` | 4003 | `uint64` (`low32(topHwnd)`, 8 bytes) | Explorer -> Seer: unregister top-level window (returns `TRUE`/`FALSE`) |
| `SEER_INVOKE_W32` | 5000 | UTF-16 absolute path | Preview in main window (legacy `WM_COPYDATA`) |
| `SEER_INVOKE_W32_SEP` | 5001 | UTF-16 absolute path | Preview in separated window (legacy `WM_COPYDATA`) |
| `SEER_IS_VISIBLE` | 5004 | none | Main window visibility (`0`/`1`) |
| `SEER_HIDE` | 5005 | none | Hide main window |
| `SEER_GET_CURRENT_FILE` | 5006 | UTF-16 mapping name | Write current preview path to shared memory (`TRUE`/`FALSE`) |
| `SEER_GET_VERSION` | 5007 | none | Integer version (`major * 10000 + minor * 100 + patch`, e.g. `40900` for `4.9.0`; dev builds return `1`) |
| `SEER_IS_TRACKING_ENABLED` | 5008 | none | Tracking status (`0`/`1`) |
| `SEER_INVOKE_W32_STANDALONE` | 5009 | UTF-16 absolute path | Preview in standalone viewer (`SeerViewer.exe`, legacy `WM_COPYDATA`) |
| `SEER_INVOKE_W32_PIN` | 5010 | UTF-16 absolute path | Preview in pinned (always-on-top) window (legacy `WM_COPYDATA`) |
| `SEER_V2_REQUEST` | 6000 | UTF-8 JSON-RPC 2.0 (no BOM, <= 64 KiB) | Client -> Seer: `wParam` MUST be caller's valid reply HWND on the sending thread |
| `SEER_V2_RESPONSE` | 6001 | UTF-8 JSON-RPC 2.0 response | Seer -> client reply HWND (`wParam` in 6000) |

## File-Manager Spacebar Integration (Dynamic Explorer)

> **Important:** Whether you register your file manager's `topHwnd` via Win32 `SEER_REGISTER_EXPLORER (4002)` **or** via Named Pipe `seer.explorer.register ({topHwnd})`, Seer always queries the selected path over Win32 `WM_COPYDATA (4000 -> 4001)`. Every Spacebar file-manager integration **must** handle `4000 -> 4001` in its top-level `WndProc`.

1. On startup (after creating your top-level window `topHwnd`), find Seer (`FindWindowW(L"SeerWindowClass", nullptr)`).
2. Probe `SEER_GET_VERSION (5007)` if you need version detection (`>= 40900` for Seer `4.9.0+`; dev builds report `1`), then register `topHwnd` via `SEER_REGISTER_EXPLORER (4002)` with `SendMessageTimeoutW(..., SMTO_ABORTIFHUNG, 500, &res)` (or via `seer.explorer.register`).
   - **Do NOT use `4002 == FALSE` alone to assume unsupported Seer**: `4002` also returns `FALSE` when Seer is still running `delayInit()` before registering IPC callbacks, or on protocol rejection. If Seer's version supports dynamic registration (`SEER_GET_VERSION`) and `4002` returns `FALSE`, wait for `SEER_CORE_READY` (or retry periodically against `FindWindowW(SEER_CLASS_NAME, nullptr)` if the Named Pipe failed Fail-Closed and `SEER_CORE_READY` was suppressed in Win32-degraded mode) instead of falling back to JSON files.
3. Listen for `RegisterWindowMessageW(SEER_CORE_READY_MSG)` (`L"SEER_CORE_READY"`) in your window procedure and re-register `myTopHwnd` (via `4002`, or by reconnecting the pipe and calling `seer.explorer.register`) whenever received (handles Seer starting after your app or restarting).
4. Optionally call `SEER_UNREGISTER_EXPLORER (4003)` on shutdown (Seer also prunes destroyed windows lazily).
5. When Seer sends `WM_COPYDATA` with `dwData == SEER_REQUEST_PATH (4000)`:
   - Reply **synchronously** before returning from `WM_COPYDATA` (Seer waits **150 ms** for `SEER_RESPONSE_PATH = 4001`):
   ```text
   on WM_COPYDATA (cds.dwData == 4000):
       path = get_selected_absolute_path() + NUL
       seer_hwnd = FindWindowW("SeerWindowClass", null)
       if seer_hwnd != 0 and path is valid:
           resp = { dwData: 4001, cbData: path.byte_length, lpData: path.pointer }
           SendMessageTimeoutW(seer_hwnd, WM_COPYDATA, own_hwnd, &resp, SMTO_ABORTIFHUNG, 150, null)
   ```
6. **UIPI / Elevated file manager**: If your file manager runs elevated while Seer runs non-elevated, allow messages on your top-level window:
   ```cpp
   ChangeWindowMessageFilterEx(hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
   ChangeWindowMessageFilterEx(hwnd, RegisterWindowMessageW(SEER_CORE_READY_MSG), MSGFLT_ALLOW, nullptr);
   ```

> **Note:** Older Seer versions scanned `%USERPROFILE%/Documents/Seer/explorers/<name>.json`. Current Seer ignores that directory; do **not** generate JSON-file registration.

## JSON-RPC 2.0 over Named Pipe (`\\.\pipe\Seer.IPC.v2.<SessionId>`)

- **Pipe name**: `SEER_PIPE_NAME_PREFIX + decimal(SessionId)` (`\\.\pipe\Seer.IPC.v2.<SessionId>`, from `ProcessIdToSessionId`).
- **Framing & reading**: One single-line UTF-8 JSON-RPC 2.0 object (no BOM) terminated by `\n` (server accepts `\n` or `\r\n`, max inbound frame **64 KiB**, no batch JSON arrays). Always call `SetNamedPipeHandleState(handle, PIPE_READMODE_MESSAGE, nullptr, nullptr)` after `CreateFileW`. In `PIPE_READMODE_MESSAGE`, `ReadFile` reads one server message per read sequence: if your buffer is smaller than the message, `ReadFile` returns `FALSE` with `ERROR_MORE_DATA` (`234`), so loop `ReadFile` until it returns `TRUE`, then trim trailing `\r\n` and parse the JSON object (if using a byte-stream wrapper without `PIPE_READMODE_MESSAGE`, split frames on `\n`).
- **Startup & reconnect**: If Seer is not running yet (or restarts and invalidates session IDs with `-32002`), reconnect when `SEER_CORE_READY` is broadcast (or retry connecting to the pipe with backoff; note Seer suppresses `SEER_CORE_READY` if pipe server startup fails Fail-Closed).
- **Mandatory client access mask & SQOS flags**:
  - Desired access: **`0x0012018B`** (`READ_CONTROL | SYNCHRONIZE | FILE_READ_DATA | FILE_READ_EA | FILE_READ_ATTRIBUTES | FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES`, omitting `FILE_APPEND_DATA` / `FILE_CREATE_PIPE_INSTANCE`). Do **NOT** pass `GENERIC_WRITE`: it expands to include `FILE_CREATE_PIPE_INSTANCE` (`0x4`), which the tightened server DACL denies (`ERROR_ACCESS_DENIED`).
  - Flags & attributes: **`SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`** (`0x00100000 | 0x00010000`) to prevent named-pipe impersonation attacks by a rogue squatter.
  - **Fail-closed server verification**: Immediately after opening the handle and before sending any RPC, verify:
    1. `GetNamedPipeServerSessionId(handle, &serverSessionId)` equals your own `SessionId`.
    2. Pipe object owner SID (`GetSecurityInfo(handle, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, ...)`) equals your token's `TokenUser`, `WinBuiltinAdministratorsSid`, or `WinLocalSystemSid`. If not, close the handle immediately and abort.
- **Event subscriptions (`seer.events.subscribe`)**: Synchronous `ReadFile` blocks concurrent `WriteFile` on the same handle. Clients that subscribe to asynchronous events **must** open the pipe with `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION | FILE_FLAG_OVERLAPPED` and run a dedicated reader thread (see also `CancelIoEx`). Once subscribed, both RPC responses (containing `"id"`) and async event notifications (`"method": "seer.event"`, no `"id"`) arrive on the same read stream—route incoming frames by `"id"` vs `"method"` instead of assuming one `ReadFile` equals the reply to your last write.
- **Connection limits & backpressure**: Up to **4 concurrent connections per PID** and **16 total**; slow readers exceeding 256 queued outbound frames / 256 KiB per connection or 4 MiB globally, or flooding >256 frames / >256 KiB unread inbound RPCs, are disconnected.

## JSON-RPC 2.0 over `WM_COPYDATA` (`6000` / `6001`)

For window-based apps wanting JSON-RPC without opening a pipe:
- Request `dwData`: `SEER_V2_REQUEST` (`6000`); payload: single UTF-8 JSON-RPC 2.0 object (no BOM, <= 64 KiB, does not need `\n`).
- Reply `dwData`: `SEER_V2_RESPONSE` (`6001`); Seer sends the UTF-8 JSON-RPC response synchronously back to **`wParam`** via `SendMessageTimeoutW(..., 500)`.
- **Strict rules for `6000`**:
  - Send directly to `FindWindowW(L"SeerWindowClass", nullptr)` — **never broadcast** (`HWND_BROADCAST`).
  - Never pass `SMTO_BLOCK` (use `SMTO_ABORTIFHUNG` with a timeout).
  - `wParam` **must** be a valid reply `HWND` owned by the same process, and `6000` **must be sent from the thread owning that `wParam` window** so `SendMessageTimeoutW(6001)` is processed synchronously during your `SendMessageTimeoutW(6000)` call (handle `6001` in its `WndProc` and do not re-send the same `6000` inside `6001` or emit side effects).
  - `seer.events.*` is **not** supported over `6000` (`-32005 TRANSPORT_UNSUPPORTED`); use Named Pipe for events.

## Methods, Events, and Error Codes

- **Request / parameter validation rules**:
  - `"jsonrpc"` must be `"2.0"`; `"params"` (if present) **must** be a JSON object (positional arrays and batch arrays are rejected with `-32600`). No-arg methods accept omitted `"params"` or `{}`.
  - Every method enforces a **strict key whitelist**: any extra/undocumented key inside `"params"` (or inside `rect`) returns `-32602 Invalid params`.
  - `rect`: integer coordinates `x, y` in `[-32768, 32768]`, `width, height` in `[1, 32768]`.
  - When `sessionId?` is omitted on session-targeted `seer.preview.*` / `seer.window.*` methods, Seer targets the main preview session.
- **Methods**:
  - `seer.getInfo` (`{}`): Returns `protocolVersion` (`2`), `appVersion`, `versionInt`, `licensed`, `methods`, `events`. Exempt from `-32009/-32001` gate.
  - `seer.app.getState` (`{}`): Returns `{licensed, active, tracking, stayOnTop, subWndCount, mainSessionId}`. Exempt from `-32009/-32001` gate so clients can inspect license/active state and `tracking`/`stayOnTop` settings.
  - `seer.viewers.list` (`{includeDisabled?}`): Returns registered viewers sorted by priority descending: `{viewers: [{name, displayName, priority, internal, disabled, extensions}]}` (by default returns only enabled viewers; exempt from `-32009/-32001` gate).
  - `seer.viewers.resolve` (`{path, detectMime?}`): Dry-runs Seer's viewer selection without opening a preview window; exempt from `-32009/-32001`. `path` must be a non-empty absolute local path, `file://` URI, or registered virtual scheme (e.g. `seer-archive://`), otherwise `-32602`. `detectMime` (optional bool) overrides the host MIME-detection setting for this call only (never persisted); `false` guarantees no file content is read. Returns `{canPreview, reason, normalizedPath, isVirtualScheme, isDirectory, isOnCloud, detectedExt, mimeDetected, defaultViewer, availableViewers}`. `reason` is `""` when `canPreview` is `true`, otherwise one of `"not_found"`, `"cloud_placeholder"`, `"directory_disabled"`, `"extension_disabled"`, `"no_viewer"`. Virtual-scheme paths are classified by extension only (no extraction or network access). A cloud placeholder (`isOnCloud: true`) returns `canPreview: false` without reading file content; actually opening it degrades to Property-only. `defaultViewer` is the last-used viewer for multi-viewer extensions when still available, otherwise the highest-priority enabled viewer. Use viewer names from `seer.viewers.list` as the `viewer` value for `seer.preview.open`.
  - `seer.preview.open` (`{path, mode?, ifAlreadyOpen?, rect?, fullscreen?, focus?, seekMs?, viewer?}`):
    - `mode`: `"main"` (default), `"separated"`, `"pinned"`, `"standalone"`.
    - `ifAlreadyOpen` (only allowed when `mode == "main"`): `"toggle"` (default) or `"noop"`.
    - `rect` (optional object `{x, y, width, height}`, `main`/`separated`/`pinned` only; rejected in `standalone`): target physical pixel screen geometry (`width >= 1`, `height >= 1`, clamped to minimum window size `510*dpr x 430*dpr` and target screen work area). Disables content-fit auto-resize for that open. Note: on an already-showing matching `main` path, `ifAlreadyOpen: "toggle"` (default) closes the window and discards overrides; pass `ifAlreadyOpen: "noop"` to apply `rect`/other overrides.
    - `fullscreen` (optional bool): enter/exit fullscreen (supported on all modes, forwarded as `--fullscreen` in `standalone`).
    - `focus` (optional bool, `main`/`separated`/`pinned` only; rejected in `standalone`): `true` activates and focuses the preview window; `false` suppresses focus-on-open/switch regardless of `ini_preview_focus_mode`.
    - `seekMs` (optional integer `>= 0`): initial media playback position in milliseconds (supported on all modes, forwarded as `--seek-ms` in `standalone`).
    - `viewer` (optional non-empty string `<= 128` chars, `main`/`separated`/`pinned` only; rejected in `standalone`): registered enabled viewer type name. Accepts canonical built-in identities (`"Text"`, `"Image"`, `"Media"`, `"PDF"`, `"HTML"`, `"Folder"`, `"Plugin_System"`, `"Plugin_Convert"`), English display aliases (`"Web"`/`"web"` for `"HTML"`, `"System"`/`"system"` for `"Plugin_System"`, case-insensitive built-ins such as `"text"`/`"pdf"`), or a registered DLL/process plugin viewer ID. Exact registered plugin names take priority over built-in aliases; localized UI strings (e.g. `"网页"`) are not accepted. Unknown or disabled viewers return `-32602 Invalid params`.
    - `path`: absolute local path, `file://` URI, or registered virtual scheme (e.g. `seer-archive://`).
    - Returns `{sessionId}` (or `{closed: true}` when `"toggle"` closes an already-open matching main window; `{}` for `"standalone"`).
  - `seer.preview.close` (`{sessionId?}`): Closes the main window (default, idempotent `{}`) or a separated/pinned window (`-32003 SESSION_PINNED` if pinned).
  - `seer.preview.getState` (`{sessionId?}`): Returns `{sessionId, visible, pinned, path, viewerType, availableViewers, rect?, fullscreen, inspectorVisible, loadState, sourcePath}` (`path` is `""` when no file is loaded; `rect` is present only when `visible` is `true`; `loadState` is one of `"idle"`, `"resolving"`, `"loading"`, `"content"`, `"message"`, `"error"`, `"discarded"`).
  - `seer.preview.list` (`{}`): Returns `{sessions: [{sessionId, visible, pinned, path, isMain, viewerType, availableViewers, rect?, fullscreen, inspectorVisible, loadState, sourcePath}]}`.
  - `seer.preview.switchViewer` (`{sessionId?, viewer}`): Switches an open preview's viewer in place and returns `{viewer}`. Unknown or disabled `viewer` returns `-32602`; hidden window, unloaded path, or resolving/message/error/discarded state returns `-32004`.
  - `seer.preview.reload` (`{sessionId?}`): Reloads the current preview (`{reloaded: true}`); returns `-32004` when hidden, unloaded, or not in a reloadable state (e.g. `resolving`/`loading`/`error`).
  - `seer.preview.separate` (`{sessionId?}`): Creates a separated preview window for the current session's path and returns `{sessionId}`; returns `-32004` if invalid state or `-32008` on creation failure.
  - `seer.preview.closeAllSub` (`{}`): Closes all visible sub-windows (separated and pinned child windows, excluding main) and returns `{closedCount}`.
  - `seer.preview.reveal` (`{sessionId?}`): Reveals the current previewed file in Windows Explorer (`{revealed: true}`) while keeping the preview window visibility unchanged; returns `-32008` on failure or `-32004` if invalid state.
  - `seer.preview.openDefault` (`{sessionId?}`): Opens the current previewed file with its default system application (`{opened: true}`) while keeping preview window visibility unchanged; returns `-32008` on failure or `-32004` if invalid state.
  - `seer.preview.getProperties` (`{sessionId?}`): Returns `{groups: [...]}` containing the inspector property groups collected for the current preview (`-32004` if hidden/unloaded/blocked state).
  - `seer.preview.listControls` (`{sessionId?}`): Returns `{sessionId, path, controls: [{id, name, closeAfterSuccess, requiresScreenshot}]}` listing enabled control plugin actions for the current previewed file.
  - `seer.preview.triggerControl` (`{sessionId?, id}`): Triggers the specified control plugin action (`{triggered: true, id, sessionId}`); if `closeAfterSuccess` is `true`, the host asynchronously hides the window and emits `preview.closed` after launch succeeds; returns `-32004` when unavailable or screenshot capture is blocked.
  - `seer.preview.capture` (`{sessionId?}`): Captures the displayed viewer surface to a host-managed temporary PNG and returns `{sessionId, path, filePath, mimeType, width, height}` (`mimeType` is `"image/png"`). No external output path is accepted; the host writes only under its temp `screenshot/` directory and cleans old captures automatically. Requires a visible session with a non-empty displayed viewer; blocked load states (`resolving`/`loading`/`message`/`error`/`discarded`) return `-32004`, capture/write failure returns `-32011`. PNG bytes are never returned inline because they exceed the 64 KiB frame limit — callers read `filePath` locally.
  - `seer.preview.listViewerActions` (`{sessionId?}`): Returns `{sessionId, viewerType, actions: [{id, enabled, checkable, checked}]}` for the current viewer's whitelisted IPC actions. Unknown session returns `-32002`; hidden or blocked load state returns `-32004`; a viewer without IPC action support returns an empty `actions` array.
  - `seer.preview.triggerViewerAction` (`{sessionId?, action}`): Triggers a whitelisted viewer action by stable `action` ID (1..128 chars) and returns `{triggered: true, action, sessionId}`. Unknown session returns `-32002`; hidden/blocked state or an unknown/disabled action returns `-32004`; a viewer without IPC action support returns `-32010 FEATURE_UNAVAILABLE`.
    - Stable action IDs currently exposed: `media.playPause`, `media.gotoStart`, `media.mute`, `media.loop`, `media.forward5`, `media.backward5`, `media.speedIncrease`, `media.speedDecrease`, `media.speedReset`, `media.frameStepForward`, `media.frameStepBackward`; `pdf.nextPage`, `pdf.prevPage`, `pdf.home`, `pdf.end`, `pdf.zoomIn`, `pdf.zoomOut`, `pdf.fitWidth`, `pdf.fitHeight`, `pdf.actualSize`, `pdf.rotateRight`, `pdf.rotateLeft`, `pdf.toggleSidebar`, `pdf.toggleOverview`; `image.zoomIn`, `image.zoomOut`, `image.actualSize`, `image.fitWindow`, `image.rotateRight`, `image.rotateLeft`, `image.flipH`, `image.flipV`, `image.playPause`. Only side-effect-free browsing/playback/zoom/view actions are whitelisted; third-party DLL viewers expose no actions.
  - `seer.window.focus` (`{sessionId?}`): Brings a visible preview window (main, separated, or pinned) to the foreground and activates it (`{focused: true}`). Unlike `seer.preview.open` with `focus: true`, no file path is needed and `ifAlreadyOpen` does not apply; separated/pinned windows can be targeted. Returns `-32002` for an unknown session, `-32004` if hidden. Does not change pin/stay-on-top state or persisted window geometry.
  - `seer.window.showToast` (`{sessionId?, message}`): Displays a plain-text, non-interactive toast inside the preview window (`{shown: true}`). `message` is required, must be non-blank after trimming, and at most 256 UTF-16 characters (`-32602` otherwise). Returns `-32004` for a hidden/unloaded/blocked session (`resolving`/`loading`/`message`/`error`/`discarded`) or while the loading mask is visible. Rate-limited to one call per second per session; extra calls return `-32012 RATE_LIMITED` (back off and retry; the session is still valid).
  - `seer.window.pin` (`{sessionId?}`): Pins a currently visible window (always on top); returns `-32004 INVALID_STATE` if hidden.
  - `seer.window.waggle` (`{sessionId?}`): Triggers the horizontal shake/waggle animation on a currently visible window (`{waggled: true}`); returns `-32004 INVALID_STATE` if hidden or `-32002 SESSION_NOT_FOUND` if unknown.
  - `seer.window.setBounds` (`{sessionId?, rect}`): Moves/resizes a visible preview window (`rect`: `{x, y, width, height}` physical pixels clamped to work area and min window size; restores maximized state cleanly and does not overwrite persistent `keep` geometry); returns applied `{rect}` or `-32004` if hidden.
  - `seer.window.setFullscreen` (`{sessionId?, fullscreen}`): Enters or exits fullscreen on a visible preview window and returns `{fullscreen}`; returns `-32004` if hidden.
  - `seer.window.setInspector` (`{sessionId?, visible}`): Shows or hides the inspector panel and returns `{visible}`. Returns `-32004` if hidden; `visible: true` validates a loaded file and available viewer (`DT_None` / `resolving` / `message` / `error` / `discarded` returns `-32004`); `visible: false` is idempotent on any visible window.
  - `seer.explorer.register` (`{topHwnd, name?}`), `seer.explorer.unregister` (`{topHwnd}`), `seer.explorer.suspend` (`{topHwnd, suspended}`):
    - **`topHwnd` MUST be a JSON integer `uint32` in `[1, 0xFFFFFFFF]`** (e.g. `hwnd_ptr & 0xFFFFFFFF`). Must belong to the calling PID (`-32006 REGISTRATION_REJECTED` otherwise). `name` is optional and at most 128 characters (`-32602` if exceeded). Pipe connections can take over same-PID `4002` Win32 records; distinct pipe connections cannot modify each other's registrations.
  - Plugin package management (`seer.plugins.*`): call only when the method appears in `seer.getInfo.methods`; all parameters are strictly whitelisted and unknown keys return `-32602`.
    - `seer.plugins.list` (`{capability?, managedOnly?}`): Named Pipe or `6000`; read-only and exempt from `-32009/-32001`. `capability` is `"preview" | "property" | "control"`, and `managedOnly` defaults to `false`. Returns `{installRoot, installRootReady, recoveryRequired, settingsDialogOpen, transactionInProgress, plugins: [...]}`, where each plugin has `{id, name, version, contract, backend, capabilities, extensions, enabled, managed, installedPath, appMinVersion, pendingRemoval, diagnostics}`. `contract` is `"canonical_v1" | "legacy" | "user_control_v1"`; `installedPath` is opaque and must not be parsed; `recoveryRequired`, `settingsDialogOpen`, and `transactionInProgress` report whether a write can currently proceed.
    - `seer.plugins.install` (`{zipPath, dryRun?}`): **Named Pipe only** (`6000` returns `-32005`); requires a valid license (`-32009`) and is exempt from `-32001`. Installs a Canonical v1 package from a local absolute `.zip`; `dryRun` defaults to `false`. Returns `{applied, dryRun, action, id, name, version, backend, capabilities, reloadState, diagnostics}`, with `installedPath` present only for a non-dry-run call. An existing `id` or a runtime preview conflict returns `-32015`.
    - `seer.plugins.upgrade` (`{zipPath, expectedId?, allowDowngrade?, dryRun?}`): **Named Pipe only**, same gates as `install`. Upgrades a managed Canonical v1 plugin while preserving user state and overrides; an `expectedId` mismatch or an unpermitted downgrade returns `-32015`, and a missing or unmanaged target returns `-32016`. Returns `{applied, dryRun, action, id, name, previousVersion, version, backend, capabilities, reloadState, cleanupState, diagnostics}`, with `installedPath` present only for a non-dry-run call.
    - `seer.plugins.remove` (`{id, dryRun?}`): **Named Pipe only**, same gates as `install`. Removes a managed Canonical v1 plugin by its exact stored `id`; an unknown or unmanaged target returns `-32016`. Returns `{applied, dryRun, action, id, removedVersion, reloadState, cleanupState, diagnostics}`.
    - Common write rules: `zipPath` must be an existing local absolute `.zip` (no UNC/network paths, drive-relative paths, NTFS alternate data streams, or reparse points; remote drives and symlinks/junctions are rejected with `-32014`), and no URL download is performed. Writes are blocked while the Settings window is open or another plugin write transaction is active (`-32004`), and a connection may have only one pending write. A `config.ini` transaction journal awaiting recovery returns `-32018` for real writes; `dryRun` never writes `config.ini` or the managed install directory and reports diagnostics instead. `reloadState` is `"reloaded" | "deferred" | "none"`, and `cleanupState` is `"cleaned" | "pending" | "none"`. On `"deferred"`, re-query `seer.plugins.list` after closing the blocking preview or restarting Seer.
  - `seer.events.subscribe` / `seer.events.unsubscribe` (`{events: [...]}`): Pipe-only; wildcards (e.g. `"*"`) are **not** supported (all elements must be exact supported event names or `-32602` is returned); returns `{events: [...]}` (the updated sorted list of active subscriptions for this connection).
- **Events** (Pipe notifications `{"jsonrpc":"2.0","method":"seer.event","params":{"event":..., ...}}`):
  - `preview.opened` (`{sessionId, path}`)
  - `preview.fileChanged` (`{sessionId, path}`)
  - `preview.loadStateChanged` (`{sessionId, state, path}`)
  - `preview.viewerChanged` (`{sessionId, viewerType}`)
  - `preview.closed` (`{sessionId}`)
  - `preview.propertiesUpdated` (`{sessionId, path, groupCount}`): Emitted when inspector properties change for a visible session; coalesced with a 50 ms trailing edge. Deliberately summary-only — call `seer.preview.getProperties` to fetch full groups, avoiding the 64 KiB frame limit.
  - `window.pinnedChanged` (`{sessionId, pinned}`)
  - `window.fullscreenChanged` (`{sessionId, fullscreen}`): Emitted on fullscreen state changes for visible sessions, deduplicated per session and reset when the window is hidden.
  - `window.inspectorChanged` (`{sessionId, visible}`): Emitted when the inspector panel is shown/hidden for a visible session, deduplicated per session.
  - `app.stateChanged` (`{licensed, active, tracking, stayOnTop}`)
  - `plugins.changed` (`{action, id, version, reloadState}`): Pipe-only, emitted after a non-dry-run plugin write commits (including a deferred reload), always after that request's JSON-RPC response. Fields are flat under `params`; `action` is `"install" | "upgrade" | "remove"`. Check `seer.getInfo.events` before subscribing.
  - Any synchronous event triggered by an RPC (e.g. `preview.opened`, `preview.closed`, or `plugins.changed`) is always queued **after** that RPC's response frame.
- **Session IDs**: Opaque `<processNonce>-<seq>` strings. Invalidated on Seer restart (`-32002 SESSION_NOT_FOUND`). Do not parse or persist across restarts.
- **Error codes**:
  - Standard: `-32700` Parse error, `-32600` Invalid Request (also batch arrays), `-32601` Method not found, `-32602` Invalid params, `-32603` Internal error.
  - Seer domain: `-32001` `NOT_ACTIVE`, `-32002` `SESSION_NOT_FOUND`, `-32003` `SESSION_PINNED`, `-32004` `INVALID_STATE`, `-32005` `TRANSPORT_UNSUPPORTED`, `-32006` `REGISTRATION_REJECTED`, `-32007` `LAUNCH_FAILED`, `-32008` `OPEN_FAILED`, `-32009` `LICENSE_EXPIRED` (takes precedence over `-32001`), `-32010` `FEATURE_UNAVAILABLE` (viewer lacks the optional capability), `-32011` `CAPTURE_FAILED` (screenshot capture/write failed), `-32012` `RATE_LIMITED` (retry after backoff; session remains valid), `-32013` `USER_REJECTED` (client disconnected before commit), `-32014` `PACKAGE_INVALID`, `-32015` `PACKAGE_CONFLICT`, `-32016` `PACKAGE_NOT_FOUND`, `-32017` `PACKAGE_COMMIT_FAILED`, `-32018` `PACKAGE_RECOVERY_REQUIRED` (restart Seer to complete journal recovery).

## References

Raw base URL when working outside a local checkout: `https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/`

- C++ Header Helpers: `seer/ipc.h`, `seer/ipcv2helper.h` (IPC v2 Named Pipe / `6000` / `4002`), `seer/ipclegacyhelper.h` (legacy `WM_COPYDATA` `5000`–`5010`)
- C++ Full Win32 List/Tree Explorer + Complete IPC Sample: `examples/win32_explorer_ipc/` (`main.cpp`, `async_pipe_client.h`, `seer_ipc_service.h`, `ui/explorer_window.h`, `ui/explorer_window.cpp`, `ui/file_browser.h`, standalone `CMakeLists.txt`)
- C++ Dynamic Explorer (minimal): `examples/cpp_explorer/main.cpp`
- C++ Named Pipe Client: `examples/cpp_ipc/main.cpp`
- Python Named Pipe Client: `examples/python/seer_ipc.py` (standard-library `ctypes`)
- C#: `examples/csharp/SeerClient.cs`
- Rust: `examples/rust/main.rs`
- Go: `examples/go/main.go`
- PowerShell: `examples/powershell/SeerIpc.ps1`
- AutoHotkey (v2, legacy `WM_COPYDATA`): `examples/autohotkey/seer.ahk`
- Legacy `WM_COPYDATA` (`5000`–`5010`) demos: `examples/legacy/`

## Full Win32 List/Tree Explorer Reference (`examples/win32_explorer_ipc/`) — **Preferred Win32 Reference**

When building a pure-Win32 file manager or testing the complete Seer IPC surface end-to-end, **prioritize `examples/win32_explorer_ipc/`** as the canonical reference implementation (and reuse its UI-decoupled logic headers directly):

1. **Clean UI / Logic Separation**:
   - `async_pipe_client.h` (`AsyncPipeClient`): pure Win32 overlapped Named Pipe JSON-RPC 2.0 client (`0x0012018B`, `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION | FILE_FLAG_OVERLAPPED`, session/owner SID verification, `PIPE_READMODE_MESSAGE`, dedicated reader thread with `WaitForMultipleObjects` + `CancelIoEx`) that demuxes `"id"`/`"result"`/`"error"` responses vs `"seer.event"` notifications.
   - `seer_ipc_service.h` (`SeerIpcService`): pure Seer IPC business logic handling Named Pipe / `WM_COPYDATA 6000` transport switching, `4000`–`4003` + `SEER_CORE_READY`, all `seer.*` v2 JSON-RPC methods, JSON response parsing (`sessionId`, `events`, `actions`), and legacy `5000`–`5010` via `seer/ipclegacyhelper.h`.
   - `ui/file_browser.h` (`FileBrowserModel`): zero-HWND filesystem enumeration, sorting, and active selection tracking.
   - `ui/explorer_window.h` / `ui/explorer_window.cpp` (`ExplorerWindow`) + thin `main.cpp`: pure Win32 GUI shell (`WC_TREEVIEWW`, `WC_LISTVIEWW`, `WC_TABCONTROLW`, DPI layout, and `PostMessageW` marshaling).
2. **Dual-pane Win32 Tree/List selection tracking (`ui/file_browser.h` + `ui/explorer_window.cpp`)**:
   - `WC_TREEVIEWW` lazily expands folders on `TVN_ITEMEXPANDINGW` (storing `std::wstring*` in `lParam` and freeing it on `TVN_DELETEITEMW`) and populates `WC_LISTVIEWW` (`LVS_REPORT | LVS_SINGLESEL`) on `TVN_SELCHANGEDW`.
   - `FileBrowserModel` maintains a single active selection updated by `TVN_SELCHANGEDW`, `LVN_ITEMCHANGED`, and `NM_SETFOCUS` so `WM_COPYDATA` `SEER_REQUEST_PATH (4000)` always replies synchronously within 150 ms via `seer::v2::replyExplorerPath(..., 150)` (`4001`) regardless of whether focus is in the TreeView or ListView.
3. **Lifecycle, restarts, and UIPI (`seer_ipc_service.h` + `ui/explorer_window.cpp`)**:
   - Register `topHwnd` with `SEER_REGISTER_EXPLORER (4002)` on startup, unregister with `4003` in `WM_DESTROY`, handle `RegisterWindowMessageW(SEER_CORE_READY_MSG)` to re-register and reconnect the Named Pipe when Seer starts or restarts, and call `ChangeWindowMessageFilterEx` for `WM_COPYDATA` and `SEER_CORE_READY` if your host may run elevated.
4. **Standalone static-CRT build (no Qt or extra DLLs)**:
   - Uses `/MT` (`MSVC_RUNTIME_LIBRARY` `MultiThreaded`) and links only built-in Windows system libraries (`user32`, `gdi32`, `comctl32`, `advapi32`, `shell32`, `comdlg32`, `ole32`): `cmake -S examples/win32_explorer_ipc -B build_win32_ipc && cmake --build build_win32_ipc --config Release`.

## Anti-hallucination checklist

- Do **not** generate `%USERPROFILE%/Documents/Seer/explorers/*.json`; use `4002/4003` + `SEER_CORE_READY` or `seer.explorer.register`. If registering a file manager via `seer.explorer.register`, still handle `WM_COPYDATA (4000 -> 4001)` in `WndProc`.
- For Named Pipe, always use `\\.\pipe\Seer.IPC.v2.<SessionId>`, access `0x0012018B` (not `GENERIC_WRITE`), `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`, `PIPE_READMODE_MESSAGE`, handle `ERROR_MORE_DATA` (`234`) when reading frames, and verify server session ID + owner SID before sending RPCs.
- For `seer.events.subscribe`, require `FILE_FLAG_OVERLAPPED` + dedicated reader thread, demux `"id"` responses vs `"seer.event"` notifications, and list explicit event names (no `"*"` wildcard).
- For JSON-RPC requests, always pass `"params"` as an object with no extra/invented keys (strict whitelist validation).
- `seer.viewers.resolve` is read-only and gate-exempt like `seer.viewers.list`; never invent a `reason` value outside `not_found` / `cloud_placeholder` / `directory_disabled` / `extension_disabled` / `no_viewer` (empty string means previewable). Pass `detectMime: false` to guarantee no file-content reads.
- `seer.preview.capture` returns a host-managed local `filePath`, never inline PNG bytes; do not pass `outputPath`.
- `seer.preview.triggerViewerAction` only accepts IDs published by `seer.preview.listViewerActions`; a third-party DLL viewer has no actions (`-32010`). Do not expose file-dialog, save, or document-mutating actions.
- For `6000`, never broadcast, never use `SMTO_BLOCK`, and always send from the thread owning the `wParam` reply HWND.
- Always pass `topHwnd` as a JSON `uint32` in `[1, 0xFFFFFFFF]`.
- For `seer.plugins.*`, check `seer.getInfo.methods` / `events` first; never send plugin writes over `6000`, never pass a URL or relative path as `zipPath`, never edit plugin registry keys directly, and treat `installedPath` as opaque. Use `dryRun: true` to preflight without writing `config.ini`, and restart Seer when `recoveryRequired` or `-32018` is reported.
- Keep existing `SEER_CLASS_NAME` (`SeerWindowClass`) and target-bitness `COPYDATASTRUCT` layout (24 bytes on x64, `lpData` @ offset 16).
- Space legacy `SEER_INVOKE_*` calls by `>= 200 ms`; prefer `seer.preview.getState` (`path`) for new integrations — only if implementing legacy `SEER_GET_CURRENT_FILE (5006)`, match mapping name `^SeerCurFile_[0-9]+_[0-9]+$`, pass `cbData == buffer bytes` (min `MAX_PATH * sizeof(wchar_t)`), NUL-init first `wchar_t`, and always call `UnmapViewOfFile` + `CloseHandle`.

## Troubleshooting

| Symptom | Check first |
|---|---|
| `4002` returns `FALSE` | `wParam` is `0` or invalid HWND, Seer still starting (wait for `SEER_CORE_READY`), PID mismatch on `topHwnd`/`wParam`, hit `SeerViewerWindowClass`, or older Seer |
| Pipe `CreateFileW` access denied (5) | Used `GENERIC_WRITE` instead of `0x0012018B` |
| Pipe `CreateFileW` not found (`2`) | Seer not running, still finishing `delayInit()`, or Named Pipe server disabled in Settings (`WM_COPYDATA` `6000` still works) |
| `REGISTRATION_REJECTED` (`-32006`) | `topHwnd` belongs to another PID or another pipe connection, or `topHwnd` invalid |
| `LICENSE_EXPIRED` (`-32009`) | Seer trial/license expired (activate license; `getInfo`, `app.getState`, `viewers.list`, and `explorer.*` still work) |
| `6001` response never arrives | Sent `6000` with `SMTO_BLOCK`, invalid `wParam`, or sent from a thread other than `wParam`'s thread |
| Pipe hangs on `WriteFile` when subscribed | Missing `FILE_FLAG_OVERLAPPED` + dedicated reader thread |
| `-32002 SESSION_NOT_FOUND` | Window was closed or Seer restarted (refresh via `seer.preview.list`) |
| `-32010 FEATURE_UNAVAILABLE` | Viewer lacks the capability (e.g. `seer.preview.triggerViewerAction` on a third-party DLL viewer); refresh actions via `seer.preview.listViewerActions` |
| `-32011 CAPTURE_FAILED` | `seer.preview.capture` failed to grab the viewer or write the temp PNG (retry once after load completes) |
| `-32012 RATE_LIMITED` | Repeated `seer.window.showToast` within one second on the same session; back off and retry, session is still valid |
| `-32005 TRANSPORT_UNSUPPORTED` on a plugin write | `seer.plugins.install` / `upgrade` / `remove` was sent over `6000` instead of the Named Pipe |
| `-32004 INVALID_STATE` on a plugin write | Settings window is open, Seer is stopping, or another plugin write transaction is pending |
| `-32018 PACKAGE_RECOVERY_REQUIRED` | `config.ini` has a pending transaction journal; restart Seer to complete recovery |
