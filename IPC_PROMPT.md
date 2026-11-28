# Seer SDK IPC: AI Integration Guide

> For AI coding assistants. Use this document together with `seer/ipc.h` (`https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/seer/ipc.h`) as the source of truth when generating or reviewing Seer IPC code. Do not invent protocol details.
>
> Covers out-of-process IPC (Named Pipe JSON-RPC 2.0, `WM_COPYDATA` `6000/6001` JSON-RPC, Dynamic Explorer `4002/4003` registration, and legacy `WM_COPYDATA` commands). For preview plugins (Process/Convert and DLL), see [Viewer_Plugin_PROMPT.md](Viewer_Plugin_PROMPT.md).

## AI Workflow

1. **Choose the transport & capability**:
   - **Programmatic preview / queries / plugins / events**: Named Pipe JSON-RPC 2.0 (`\\.\pipe\Seer.IPC.v2.<SessionId>`) or `WM_COPYDATA` `6000/6001` (events and plugin writes require Named Pipe).
   - **File-manager Spacebar integration (Dynamic Explorer)**: `SEER_REGISTER_EXPLORER (4002)` / `seer.explorer.register` + `SEER_CORE_READY` + `WM_COPYDATA (4000 -> 4001)`.
   - **Legacy / quick hotkey `WM_COPYDATA`**: `5000`, `5001`, `5004`–`5010` (`seer/ipclegacyhelper.h`).
2. **Probe capabilities first**: Always call `seer.getInfo` on connect and check `methods` and `events` before calling newer methods (`seer.viewers.resolve`, `seer.preview.capture`, `seer.window.showToast`, `seer.preview.listViewerActions`, `seer.plugins.*`, etc.) to avoid `-32601 Method not found` on older Seer versions.
3. **Use `seer/ipc.h` and `examples/win32_explorer_ipc/`**: Use exact constants (`SEER_CLASS_NAME`), never generate `%USERPROFILE%/Documents/Seer/explorers/*.json` (ignored by current Seer), and handle startup/restart (`SEER_CORE_READY`), invalid/stale `sessionId` (`-32002`), and license/active gates (`-32009`, `-32001`).

---

## JSON-RPC 2.0 Frame Examples & Core Rules

### Wire Frame Examples (single-line UTF-8 JSON, no BOM; `\n`-terminated on Named Pipe, <= 64 KiB)

**Request:**
```json
{"jsonrpc":"2.0","id":1,"method":"seer.preview.open","params":{"path":"C:\\Docs\\report.pdf","mode":"main","ifAlreadyOpen":"noop"}}
```

**Success Response:**
```json
{"jsonrpc":"2.0","id":1,"result":{"sessionId":"9f3a1c-1"}}
```

**Error Response:**
```json
{"jsonrpc":"2.0","id":1,"error":{"code":-32001,"message":"NOT_ACTIVE"}}
```

**Async Event Notification (Named Pipe only, after `seer.events.subscribe`):**
```json
{"jsonrpc":"2.0","method":"seer.event","params":{"event":"preview.opened","sessionId":"9f3a1c-1","path":"C:\\Docs\\report.pdf"}}
```

### Core Protocol Rules
- **`id` field**: Must be a JSON `string`, `number`, or `null` (any other type returns `-32600 Invalid Request`). Omitting `"id"` sends a JSON-RPC **notification** (no response is emitted).
- **`params` & strict key whitelist**: `"params"`, when present, **must** be a JSON object (positional arrays and batch arrays are rejected with `-32600`). No-arg methods accept omitted `"params"` or `{}`. Every method enforces a **strict key whitelist**: any unknown key inside `"params"` or `rect` returns `-32602 Invalid params`.
- **Gate precedence (`-32009` vs `-32001`)**:
  - `-32009 LICENSE_EXPIRED`: Seer trial/license has expired. Checked before `-32001`.
  - `-32001 NOT_ACTIVE`: Seer's keyboard hook / preview service is paused or inactive (`seer.app.getState` reports `active: false`).
  - Gate-exempt methods (`seer.getInfo`, `seer.app.getState`, `seer.viewers.list`, `seer.viewers.resolve`, `seer.explorer.*`, `seer.plugins.list`, `seer.events.*`) succeed even when `-32001` is active.
- **`sessionId`**: Opaque `<processNonce>-<seq>` string. Invalidated on Seer restart (`-32002 SESSION_NOT_FOUND`). Do not parse or persist across restarts. When `sessionId?` is omitted on `seer.preview.*` / `seer.window.*`, Seer targets the main preview session.
- **`rect`**: Physical pixel integer object `{x, y, width, height}` with `x, y` in `[-32768, 32768]` and `width, height` in `[1, 32768]`.

---

## Methods Reference

> **Common error note**: **Every** method enforces strict key-whitelist and argument type checks and may return `-32602 Invalid params` in addition to the domain errors listed in the `Common Errors` column.

### App, Viewer & Explorer Methods

| Method | Params | Returns | Gate | Transport | Common Errors |
|---|---|---|---|---|---|
| `seer.getInfo` | `{}` | `{protocolVersion: 2, appVersion, versionInt, licensed, methods, events}` | Exempt | Pipe, `6000` | `-32602` |
| `seer.app.getState` | `{}` | `{licensed, active, tracking, stayOnTop, subWndCount, mainSessionId}` | Exempt | Pipe, `6000` | `-32602` |
| `seer.viewers.list` | `{includeDisabled?}` | `{viewers: [{name, displayName, priority, internal, disabled, extensions}]}` | Exempt | Pipe, `6000` | `-32602` |
| `seer.viewers.resolve` | `{path, detectMime?}` | `{canPreview, reason, normalizedPath, isVirtualScheme, isDirectory, isOnCloud, detectedExt, mimeDetected, defaultViewer, availableViewers}` | Exempt | Pipe, `6000` | `-32602` |
| `seer.explorer.register` | `{topHwnd, name?}` | `{registered: true}` | Exempt | Pipe, `6000` | `-32006`, `-32602` |
| `seer.explorer.unregister` | `{topHwnd}` | `{unregistered: true}` | Exempt | Pipe, `6000` | `-32006`, `-32602` |
| `seer.explorer.suspend` | `{topHwnd, suspended}` | `{suspended}` | Exempt | Pipe, `6000` | `-32006`, `-32602` |

### Preview & Window Methods

| Method | Params | Returns | Gate | Transport | Common Errors |
|---|---|---|---|---|---|
| `seer.preview.open` | `{path, mode?, ifAlreadyOpen?, rect?, fullscreen?, focus?, seekMs?, viewer?}` | `{sessionId}` (`{closed: true}` on toggle close; `{}` for `standalone`) | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32008` |
| `seer.preview.close` | `{sessionId?}` | `{}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32003` |
| `seer.preview.getState` | `{sessionId?}` | `{sessionId, visible, pinned, path, viewerType, availableViewers, rect?, fullscreen, inspectorVisible, loadState, sourcePath}` | `-32009`, `-32001` | Pipe, `6000` | `-32002` |
| `seer.preview.list` | `{}` | `{sessions: [{sessionId, visible, pinned, path, isMain, viewerType, availableViewers, rect?, fullscreen, inspectorVisible, loadState, sourcePath}]}` | `-32009`, `-32001` | Pipe, `6000` | `-32602` |
| `seer.preview.switchViewer` | `{sessionId?, viewer}` | `{viewer}` | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32002`, `-32004` |
| `seer.preview.reload` | `{sessionId?}` | `{reloaded: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.preview.separate` | `{sessionId?}` | `{sessionId}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004`, `-32008` |
| `seer.preview.closeAllSub` | `{}` | `{closedCount}` | `-32009`, `-32001` | Pipe, `6000` | `-32602` |
| `seer.preview.reveal` | `{sessionId?}` | `{revealed: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004`, `-32008` |
| `seer.preview.openDefault` | `{sessionId?}` | `{opened: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004`, `-32008` |
| `seer.preview.getProperties` | `{sessionId?}` | `{groups: [...]}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.preview.listControls` | `{sessionId?}` | `{sessionId, path, controls: [{id, name, closeAfterSuccess, requiresScreenshot}]}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.preview.triggerControl` | `{sessionId?, id}` | `{triggered: true, id, sessionId}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.preview.capture` | `{sessionId?}` | `{sessionId, path, filePath, mimeType: "image/png", width, height}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004`, `-32011` |
| `seer.preview.listViewerActions` | `{sessionId?}` | `{sessionId, viewerType, actions: [{id, enabled, checkable, checked}]}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.preview.triggerViewerAction` | `{sessionId?, action}` | `{triggered: true, action, sessionId}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004`, `-32010` |
| `seer.window.focus` | `{sessionId?}` | `{focused: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.window.showToast` | `{sessionId?, message}` | `{shown: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32004`, `-32012` |
| `seer.window.pin` | `{sessionId?}` | `{pinned: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.window.waggle` | `{sessionId?}` | `{waggled: true}` | `-32009`, `-32001` | Pipe, `6000` | `-32002`, `-32004` |
| `seer.window.setBounds` | `{sessionId?, rect}` | `{rect}` | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32002`, `-32004` |
| `seer.window.setFullscreen` | `{sessionId?, fullscreen}` | `{fullscreen}` | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32002`, `-32004` |
| `seer.window.setInspector` | `{sessionId?, visible}` | `{visible}` | `-32009`, `-32001` | Pipe, `6000` | `-32602`, `-32002`, `-32004` |

### Events & Plugin Management Methods

| Method | Params | Returns | Gate | Transport | Common Errors |
|---|---|---|---|---|---|
| `seer.events.subscribe` | `{events: [...]}` | `{events: [...]}` | Exempt | **Pipe only** | `-32602`, `-32005` |
| `seer.events.unsubscribe` | `{events: [...]}` | `{events: [...]}` | Exempt | **Pipe only** | `-32602`, `-32005` |
| `seer.plugins.list` | `{capability?, managedOnly?}` | `{installRoot, installRootReady, recoveryRequired, settingsDialogOpen, transactionInProgress, plugins: [...]}` | Exempt | Pipe, `6000` | `-32602` |
| `seer.plugins.install` | `{zipPath, dryRun?}` | `{applied, dryRun, action, id, name, version, backend, capabilities, reloadState, diagnostics, installedPath?}` | `-32009` | **Pipe only** | `-32004`, `-32005`, `-32013`, `-32014`, `-32015`, `-32017`, `-32018` |
| `seer.plugins.upgrade` | `{zipPath, expectedId?, allowDowngrade?, dryRun?}` | `{applied, dryRun, action, id, name, previousVersion, version, backend, capabilities, reloadState, cleanupState, diagnostics, installedPath?}` | `-32009` | **Pipe only** | `-32004`, `-32005`, `-32013`, `-32014`, `-32015`, `-32016`, `-32017`, `-32018` |
| `seer.plugins.remove` | `{id, dryRun?}` | `{applied, dryRun, action, id, removedVersion, reloadState, cleanupState, diagnostics}` | `-32009` | **Pipe only** | `-32004`, `-32005`, `-32013`, `-32016`, `-32017`, `-32018` |

### Key Parameter & Return Details

- **`seer.viewers.resolve`**: Dry-runs viewer selection without opening a window. `path` accepts an absolute local path, `file://` URI, or registered virtual scheme (e.g. `seer-archive://`). `detectMime: false` guarantees no file-content reads. `reason` is `""` when `canPreview` is `true`, otherwise `"not_found" | "cloud_placeholder" | "directory_disabled" | "extension_disabled" | "no_viewer"`. Cloud placeholders (`isOnCloud: true`) return `canPreview: false` without reading content (opening degrades to Property-only).
- **`seer.preview.open`**: `mode` is `"main"` (default), `"separated"`, `"pinned"`, or `"standalone"`. `ifAlreadyOpen` (`"toggle"` default, or `"noop"`) is valid only for `mode == "main"`; on an already-open matching `main` path, `"toggle"` closes the window and discards overrides, so pass `"noop"` to apply `rect`/other overrides. `rect` (`main`/`separated`/`pinned` only; rejected in `standalone`) is clamped to the minimum window size (`510*dpr x 430*dpr`) and target screen work area, and disables content-fit auto-resize for that open. `focus` (`main`/`separated`/`pinned` only; rejected in `standalone`): `true` activates and focuses the preview window; `false` suppresses focus-on-open/switch regardless of `ini_preview_focus_mode`. `viewer` (rejected in `standalone`) accepts built-in names (`"Text"`, `"Image"`, `"Media"`, `"PDF"`, `"HTML"`, `"Folder"`, `"Plugin_System"`, `"Plugin_Convert"`), English aliases (`"Web"`/`"web"`, `"System"`/`"system"`, case-insensitive built-ins), or a registered plugin viewer ID; localized UI names are rejected (`-32602`). `seekMs` is an integer `>= 0`.
- **`seer.preview.getState` / `list`**: `rect` is present only when `visible` is `true`. `loadState` is `"idle" | "resolving" | "loading" | "content" | "message" | "error" | "discarded"`.
- **`seer.preview.triggerControl`**: If `closeAfterSuccess` is `true`, the host asynchronously hides the window and emits `preview.closed` after launch succeeds.
- **`seer.preview.capture`**: Writes a host-managed temporary PNG and returns `filePath` (never accepts an external `outputPath` and never sends PNG bytes inline due to the 64 KiB frame limit).
- **`seer.preview.triggerViewerAction`**: Stable `action` IDs (1..128 chars):
  - Media: `media.playPause`, `media.gotoStart`, `media.mute`, `media.loop`, `media.forward5`, `media.backward5`, `media.speedIncrease`, `media.speedDecrease`, `media.speedReset`, `media.frameStepForward`, `media.frameStepBackward`
  - PDF: `pdf.nextPage`, `pdf.prevPage`, `pdf.home`, `pdf.end`, `pdf.zoomIn`, `pdf.zoomOut`, `pdf.fitWidth`, `pdf.fitHeight`, `pdf.actualSize`, `pdf.rotateRight`, `pdf.rotateLeft`, `pdf.toggleSidebar`, `pdf.toggleOverview`
  - Image: `image.zoomIn`, `image.zoomOut`, `image.actualSize`, `image.fitWindow`, `image.rotateRight`, `image.rotateLeft`, `image.flipH`, `image.flipV`, `image.playPause`
  - Third-party DLL viewers expose no actions (`-32010 FEATURE_UNAVAILABLE`).
- **`seer.window.showToast`**: `message` must be non-blank after trimming and `<= 256` UTF-16 chars (`-32602`). Rate-limited to 1 call/sec per session (`-32012 RATE_LIMITED`).
- **`seer.explorer.*`**: `topHwnd` **must** be a JSON integer `uint32` in `[1, 0xFFFFFFFF]` belonging to the calling PID (`-32006`). Optional `name` is `<= 128` chars.
- **`seer.plugins.*`**:
  - `list`: `capability` is `"preview" | "property" | "control"`; `managedOnly` defaults to `false`; each plugin reports `contract` (`"canonical_v1" | "legacy" | "user_control_v1"`). Treat `installedPath` as opaque.
  - `install` / `upgrade` / `remove`: Named Pipe only (`6000` returns `-32005`). Each connection may have **only one pending write at a time**. Accepts Canonical v1 `.zip` packages only (`zipPath` must be an existing local absolute `.zip` with no UNC/network paths, drive-relative paths, NTFS ADS, or reparse points — rejected with `-32014`). Blocked while Settings is open or another write is active (`-32004`). Disconnecting before commit returns `-32013 USER_REJECTED`; commit failure returns `-32017 PACKAGE_COMMIT_FAILED`; pending `config.ini` recovery returns `-32018`. Use `dryRun: true` to preflight without writing `config.ini`. `reloadState` is `"reloaded" | "deferred" | "none"`; `cleanupState` is `"cleaned" | "pending" | "none"`. When `reloadState` is `"deferred"`, re-query `seer.plugins.list` after closing the blocking preview or restarting Seer. Check `seer.getInfo.events` before subscribing to `plugins.changed`.
- **`seer.events.subscribe` / `unsubscribe`**: Pipe-only; wildcards (`"*"`) are rejected (`-32602`).

### Async Events (`seer.event`) & Error Codes

- **Events** (Pipe notifications `{"jsonrpc":"2.0","method":"seer.event","params":{"event":..., ...}}`; synchronous events triggered by an RPC are always queued **after** that RPC's response):
  - `preview.opened` (`{sessionId, path}`), `preview.fileChanged` (`{sessionId, path}`), `preview.loadStateChanged` (`{sessionId, state, path}`), `preview.viewerChanged` (`{sessionId, viewerType}`), `preview.closed` (`{sessionId}`)
  - `preview.propertiesUpdated` (`{sessionId, path, groupCount}` — coalesced 50 ms summary; fetch full groups via `seer.preview.getProperties`)
  - `window.pinnedChanged` (`{sessionId, pinned}`), `window.fullscreenChanged` (`{sessionId, fullscreen}`), `window.inspectorChanged` (`{sessionId, visible}`)
  - `app.stateChanged` (`{licensed, active, tracking, stayOnTop}`)
  - `plugins.changed` (`{action, id, version, reloadState}` — `action` is `"install" | "upgrade" | "remove"`)
- **Error codes**:
  - Standard: `-32700` Parse error, `-32600` Invalid Request (also batch arrays / invalid `id`), `-32601` Method not found, `-32602` Invalid params, `-32603` Internal error.
  - Seer domain: `-32001` `NOT_ACTIVE`, `-32002` `SESSION_NOT_FOUND`, `-32003` `SESSION_PINNED`, `-32004` `INVALID_STATE`, `-32005` `TRANSPORT_UNSUPPORTED`, `-32006` `REGISTRATION_REJECTED`, `-32007` `LAUNCH_FAILED`, `-32008` `OPEN_FAILED`, `-32009` `LICENSE_EXPIRED`, `-32010` `FEATURE_UNAVAILABLE`, `-32011` `CAPTURE_FAILED`, `-32012` `RATE_LIMITED`, `-32013` `USER_REJECTED`, `-32014` `PACKAGE_INVALID`, `-32015` `PACKAGE_CONFLICT`, `-32016` `PACKAGE_NOT_FOUND`, `-32017` `PACKAGE_COMMIT_FAILED`, `-32018` `PACKAGE_RECOVERY_REQUIRED`.

---

## Transports & Win32 Integration

### Named Pipe (`\\.\pipe\Seer.IPC.v2.<SessionId>`)
- **Pipe name**: `SEER_PIPE_NAME_PREFIX + decimal(SessionId)` (from `ProcessIdToSessionId`).
- **Framing**: Always call `SetNamedPipeHandleState(handle, PIPE_READMODE_MESSAGE, nullptr, nullptr)` after `CreateFileW`. Loop `ReadFile` while it returns `FALSE` with `ERROR_MORE_DATA` (`234`), trim trailing `\r\n`, and parse JSON.
- **Security & access mask (mandatory)**:
  - Desired access: **`0x0012018B`** (do **NOT** pass `GENERIC_WRITE`, which includes `FILE_CREATE_PIPE_INSTANCE` and fails with `ERROR_ACCESS_DENIED`).
  - Flags: **`SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`** (`0x00100000 | 0x00010000`).
  - **Fail-closed check**: Immediately verify `GetNamedPipeServerSessionId` == your `SessionId`, and `GetSecurityInfo(..., OWNER_SECURITY_INFORMATION, ...)` matches your `TokenUser`, `WinBuiltinAdministratorsSid`, or `WinLocalSystemSid`; otherwise close and abort.
- **Event subscriptions**: Clients calling `seer.events.subscribe` **must** add `FILE_FLAG_OVERLAPPED` and use a dedicated reader thread (demuxing `"id"` responses vs `"method": "seer.event"` notifications).
- **Limits**: Up to 4 connections/PID, 16 total; connections exceeding 256 queued outbound frames / 256 KiB per connection (4 MiB globally) or >256 unread inbound frames are disconnected.

### `WM_COPYDATA` (`0x004A`) & JSON-RPC `6000/6001`
- **Target class**: `L"SeerWindowClass"` (`SEER_CLASS_NAME`). Standalone viewer (`L"SeerViewerWindowClass"`) returns `FALSE` for `4002`, `4003`, `6000` and has no Named Pipe server.
- **`COPYDATASTRUCT`**: 24 bytes on x64 (`dwData` @ 0, `cbData` @ 8, `lpData` @ 16), 12 bytes on x86. In manual FFI/`ctypes`/AHK, size `ULONG_PTR`/`PVOID` for the caller's bitness (Windows WOW64 automatically thunks native 32-bit `COPYDATASTRUCT` calls to 64-bit Seer). UTF-16LE string payloads use `cbData = (wcslen(s) + 1) * sizeof(wchar_t)`.
- **`6000/6001` strict rules**: Send `SEER_V2_REQUEST (6000)` with UTF-8 JSON (no BOM, <= 64 KiB) directly to `SeerWindowClass` (never broadcast, never `SMTO_BLOCK`). `wParam` **must** be a valid reply `HWND` owned by the **sending thread** so `SEER_V2_RESPONSE (6001)` is delivered synchronously during `SendMessageTimeoutW`. `seer.events.*` and `seer.plugins.{install,upgrade,remove}` are Pipe-only (`-32005`).

| Command | Value | Payload | Meaning |
|---|---:|---|---|
| `SEER_REQUEST_PATH` | 4000 | none | Seer -> explorer: request selected path (reply within 150 ms) |
| `SEER_RESPONSE_PATH` | 4001 | UTF-16 path | Explorer -> Seer: selected absolute path response |
| `SEER_REGISTER_EXPLORER` | 4002 | `uint64` (`(ULONGLONG)(UINT32)(UINT_PTR)topHwnd`, 8 bytes) | Register top-level window (`wParam` = calling-process valid HWND; returns `TRUE`/`FALSE`) |
| `SEER_UNREGISTER_EXPLORER` | 4003 | `uint64` (`(ULONGLONG)(UINT32)(UINT_PTR)topHwnd`, 8 bytes) | Unregister top-level window (returns `TRUE`/`FALSE`) |
| `SEER_INVOKE_W32` / `_SEP` / `_STANDALONE` / `_PIN` | 5000 / 5001 / 5009 / 5010 | UTF-16 absolute path | Legacy preview commands (space >= 200 ms between calls) |
| `SEER_IS_VISIBLE` / `SEER_HIDE` / `SEER_IS_TRACKING_ENABLED` | 5004 / 5005 / 5008 | none | Visibility (`0`/`1`), hide, tracking status (`0`/`1`) |
| `SEER_GET_CURRENT_FILE` | 5006 | UTF-16 mapping name | Legacy (prefer `seer.preview.getState`): write current path to shared memory (`^SeerCurFile_[0-9]+_[0-9]+$`; `cbData >= MAX_PATH * sizeof(wchar_t)`, NUL-init first `wchar_t`, always `UnmapViewOfFile` + `CloseHandle`) |
| `SEER_GET_VERSION` | 5007 | none | `major * 10000 + minor * 100 + patch` (e.g. `40900`; dev builds return `1`) |
| `SEER_V2_REQUEST` / `SEER_V2_RESPONSE` | 6000 / 6001 | UTF-8 JSON-RPC 2.0 | Synchronous `WM_COPYDATA` JSON-RPC request/reply |

### File-Manager Spacebar Integration (Dynamic Explorer)
> Whether registered via `4002` or `seer.explorer.register`, Seer always queries the selected path via `WM_COPYDATA (4000 -> 4001)`. Every file-manager integration **must** handle `4000 -> 4001` in its top-level `WndProc`.

1. Find `FindWindowW(L"SeerWindowClass", nullptr)`, optionally check `SEER_GET_VERSION (5007)`, and register `topHwnd` via `4002` (`(ULONGLONG)(UINT32)(UINT_PTR)topHwnd`, `wParam = (WPARAM)topHwnd`, `SendMessageTimeoutW(..., SMTO_ABORTIFHUNG, 500, &res)`) or `seer.explorer.register`. Do **not** assume `4002 == FALSE` means unsupported Seer (Seer may still be starting up).
2. Handle `RegisterWindowMessageW(L"SEER_CORE_READY")` to re-register and reconnect the pipe when Seer starts or restarts; if running elevated while Seer is non-elevated, allow `WM_COPYDATA` and `SEER_CORE_READY` with `ChangeWindowMessageFilterEx`.
3. On `WM_COPYDATA` with `dwData == 4000`, reply **synchronously** within **150 ms** using `4001` (`SendMessageTimeoutW(seer_hwnd, WM_COPYDATA, own_hwnd, &resp, SMTO_ABORTIFHUNG, 150, nullptr)`).

---

## References & Canonical Win32 Sample

Raw base URL outside a local checkout: `https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/`

- **Preferred C++/Win32 Reference (`examples/win32_explorer_ipc/`)**: UI-decoupled `async_pipe_client.h` (overlapped Named Pipe + security verification + event/response demuxing) and `seer_ipc_service.h` (Pipe/`6000` switching, `4000`–`4003`, `SEER_CORE_READY`, all `seer.*` RPCs), paired with `ui/file_browser.h` and `ui/explorer_window.cpp` for TreeView/ListView Spacebar integration. Builds standalone with `/MT` (`cmake -S examples/win32_explorer_ipc -B build_win32_ipc && cmake --build build_win32_ipc --config Release`).
- **Headers**: `seer/ipc.h`, `seer/ipcv2helper.h`, `seer/ipclegacyhelper.h`
- **Language Samples**: `examples/cpp_explorer/main.cpp`, `examples/cpp_ipc/main.cpp`, `examples/python/seer_ipc.py`, `examples/csharp/SeerClient.cs`, `examples/rust/main.rs`, `examples/go/main.go`, `examples/powershell/SeerIpc.ps1`, `examples/autohotkey/seer.ahk`, `examples/legacy/`

## Anti-Hallucination & Troubleshooting

- **Never** generate `%USERPROFILE%/Documents/Seer/explorers/*.json`, pass `GENERIC_WRITE` to `CreateFileW`, pass `outputPath` to `seer.preview.capture`, send `"*"` to `seer.events.subscribe`, broadcast `6000`, use `SMTO_BLOCK`, or add undocumented keys to `"params"`.
- **Quick check**:
  - `CreateFileW` Access Denied (5): used `GENERIC_WRITE` instead of `0x0012018B`.
  - `CreateFileW` Not Found (2): Seer not running/starting, or Named Pipe disabled in Settings (`6000` still works).
  - `6001` never arrives: `SMTO_BLOCK` used, invalid `wParam`, or sent from wrong thread.
  - Pipe hangs on `WriteFile` when subscribed: missing `FILE_FLAG_OVERLAPPED` + reader thread.
  - `-32001 NOT_ACTIVE`: keyboard hook / preview service paused (`seer.app.getState` `active == false`).
  - `-32009 LICENSE_EXPIRED`: trial/license expired (gate-exempt methods still work).
  - `-32005` on plugin write / subscribe: sent over `6000` instead of Named Pipe.
  - `-32012 RATE_LIMITED`: `showToast` called more than once/sec per session.
  - `-32018 PACKAGE_RECOVERY_REQUIRED`: pending `config.ini` journal; restart Seer.
