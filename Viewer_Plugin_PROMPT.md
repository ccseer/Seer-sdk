# Seer Viewer Plugin: AI Integration Guide

> For AI coding assistants. Treat this document as the source of truth for the preview plugin architecture, `plugin.json`, implementation, validation, and packaging. DLL plugins build against the viewer ABI headers shipped in this repository ([`seer/viewerbase.h`](seer/viewerbase.h), [`seer/viewoption.h`](seer/viewoption.h), [`seer/viewerhelper.h`](seer/viewerhelper.h)); Process (Convert) plugins need only an executable/script and a manifest. The raw file is at `https://raw.githubusercontent.com/ccseer/Seer-sdk/refs/heads/main/Viewer_Plugin_PROMPT.md`. Do not invent manifest fields or ABI details.

## 🔗 Reference Links

- **Official Plugin Development Docs**: [https://1218.io/docs/seer/create-plugin.html#viewers](https://1218.io/docs/seer/create-plugin.html#viewers)
- **Existing Plugins List (for reference)**: [https://github.com/stars/ccseer/lists/plugins](https://github.com/stars/ccseer/lists/plugins)
- **Seer SDK Repository**: [https://github.com/ccseer/Seer-sdk](https://github.com/ccseer/Seer-sdk)
- **Control Plugins Repository**: [https://github.com/ccseer/Seer-Controls](https://github.com/ccseer/Seer-Controls)
- **Property Plugins Repository**: [https://github.com/ccseer/Seer-Properties](https://github.com/ccseer/Seer-Properties)

---

## 🛠️ Plugin Architecture Overview

Seer supports two preview plugin backends: **Process (Convert) Plugins** (`backend: "process"`) and **DLL Plugins** (`backend: "dll"`). New packages **must** use the **Canonical v1** manifest contract (`schema_version: 1`, `capabilities: ["preview"]`), which is required for IPC installation (`seer.plugins.install`) and unified package management.

### 1. Process (Convert) Plugins (`backend: "process"`)
Process preview plugins run an external executable or interpreter + script via command line. The helper parses `${input_file}`, converts it to a format Seer natively displays, and exits; Seer then locates `<output-base>.*` (newest file first) and hands it to the highest-priority built-in viewer supporting that suffix (such as HTML/Markdown, PNG/JPG/WebP/SVG, PDF, TXT/JSON/XML/code, or media; other convert plugins are excluded to prevent recursion).

#### Workflow:
1. **Match**: The user selects a file and presses Spacebar. Seer matches the file extension against `extensions`.
2. **Launch**: Seer resolves `command` (and prepends `interpreter.entry` if configured), expands placeholders, and launches the process inside a host-managed temporary request directory (`workingDirectory` = installed package root).
3. **Convert**: The helper reads `${input_file}`, writes `${output_file}.<ext>` (e.g. `${output_file}.html`), and exits.
4. **Render / Failure Handling**:
   - **Exit code**: If the exit code is in `success_exit_codes` (default `[0]`), Seer locates `<output-base>.*` and renders it via the matching built-in viewer. Any exit code outside `success_exit_codes` fails the preview and wipes the host request directory.
   - **Timeout**: If `timeout_ms > 0` expires, Seer terminates the process tree and fails the preview.

> [!IMPORTANT]
> **Script Execution and Runtimes:**
> - In Canonical v1 (`backend: "process"`), `command` is always required and must resolve to a Windows executable (`.exe`, `.com`, `.bat`, or `.cmd`); the host does **not** automatically wrap `.ps1` files (automatic `.ps1` wrapping exists only in the Legacy Convert / `user_control_v1` paths). For PowerShell scripts in Canonical v1 Preview, explicitly set `"command": "powershell.exe"` with `"arguments": ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "convert.ps1", ...]` and **do not** set `interpreter` (because `interpreter.entry` is prepended at `argv[1]` before `arguments`, which would place the `.ps1` path ahead of `-ExecutionPolicy`).
> - Use `interpreter: { "kind": "<name>", "entry": "<relative-script>" }` alongside `command` only for runtimes that accept the script path as `argv[1]` (such as `python.exe` or `node.exe`). Never assume Seer selects an interpreter from `.py`/`.js`/`.ps1` extensions automatically.
> - When `command` is a `.cmd` or `.bat` script, the host rejects launch if `command`, `interpreter.entry`, or any argument contains shell metacharacters (`&`, `|`, `<`, `>`, `"`, `\r`, `\n`).
> - Prefer delivering a standalone `.exe` (or bundling the runtime inside the package root) so end users do not need external toolchains.

#### Command Line Placeholders:
- `${input_file}`: Absolute path of the source file to preview.
- `${output_file}`: Host-assigned output base path **without extension** (`<requestDir>/<md5>`). Append the target suffix in `arguments` (e.g. `"${output_file}.html"`).
- `${no_cache}`: Accepted as a token in Preview arguments (stripped before launch) or set via boolean `"no_cache": true` in the Canonical v1 manifest. In Legacy Convert, it disables reuse of cached output and uses the auto-delete temp directory; in Canonical v1 Process Preview, each load already runs in a fresh per-request temp directory that is deleted when the viewer closes, so `no_cache` is effectively a no-op there.
- **Other universal placeholders**: `${use_backslash}` (must be a standalone argument; stripped before launch), `${seer_dir}` (native separators, no trailing separator), `${seer_exe}`, `${seerviewer_exe}`, `${7z}`, `${theme}` (`dark` | `light`), `${lang}` (BCP-47 tag).
- **Forbidden for Preview**: `${output_dir}` (rejected at manifest load time). `${screenshot}` is Control-only.

---

### 2. DLL Plugins (SDK v3, `backend: "dll"`)
Native C++/Qt dynamic link libraries (`.dll`) loaded in-process by Seer using `QPluginLoader`.

#### Technical Specifications:
- **Language Standard**: C++17
- **Framework**: Qt 6.8 (Do not use Qt 6.9+ APIs)
- **Compiler & Runtime**: MSVC 2022 (x64), **Release** build with dynamic CRT (`/MD`, Qt default). Debug builds or static CRT (`/MT`) fail `QPluginLoader::load()` or mismatch Seer's Qt 6.8 runtime.
- **Build System**: CMake 3.22+ with `CMAKE_AUTOMOC ON`. Put `Q_OBJECT` classes in a header file (or append `#include "<file>.moc"` at the bottom of a single `.cpp`).
- **Dependencies**: Do **not** bundle Qt DLLs (`Qt6Core.dll`, `Qt6Widgets.dll`, etc.) inside the package; Seer loads your plugin in-process. Any third-party native DLLs placed beside your plugin DLL are resolved automatically via `SetDllDirectoryW`.
- **Minimum App Version**: Canonical v1 manifests require a 3-segment `appMinVersion` (use `"4.5.10"`+ for Canonical v1 packages; Legacy SDK v3 DLLs use `"4.2.9"`+).

#### Essential SDK Interfaces (defined in `seer/viewerbase.h` and `seer/viewoption.h`):
1. **`ViewerBase`** (inherits `QWidget`): Base class for one preview instance (strictly one instance per file; never reused for a different path). Override:
   - `QString name() const override`: Non-empty viewer display/diagnostic name.
   - `QSize getContentSize() const override`: Natural content size in device pixels (final when `VCV_Loaded` is emitted).
   - `void loadImpl(QBoxLayout *layout_content, QHBoxLayout *layout_control_bar) override`: Populate `layout_content` and optionally add viewer buttons to `layout_control_bar` (do not reparent host chrome).
   - Optional overrides: `loadFileInfo()` (emit `VCT_AppendProperty`), `onCopyTriggered()`, `updateDPR(qreal dpr)`, `updateTheme(int theme)` (`0` = light, `1` = dark).
   - Access load parameters via borrowed `options()` (valid from `load()` until destruction; **never** copy `ViewOptions` by value). Read `options()->path()`, `options()->suffix()`, `options()->theme()`, `options()->dpr()`, and optional properties via `options()->property(ViewOptionsKeys::kKey...)` (note: `kKeyPluginMeta`, `kKeyPluginVersion`, and `kKeyPluginCmd` are populated only for Legacy-contract DLL plugins and are unset for Canonical v1 packages).
   - Emit `sigCommand(VCT_StateChange, VCV_Loaded)` when ready or `sigCommand(VCT_StateChange, VCV_Error)` on failure.
2. **`ViewerPluginInterface`** with `ViewerPluginInterface_iid` (`"seer.plugin.interface.preview/3"`):
   - Export via `Q_OBJECT`, `Q_INTERFACES(ViewerPluginInterface)`, and `Q_PLUGIN_METADATA(IID ViewerPluginInterface_iid)`.

#### Minimal SDK v3 DLL Skeleton:
```cpp
#include <QLabel>
#include "seer/viewerbase.h"

class MyViewer final : public ViewerBase {
    Q_OBJECT
public:
    explicit MyViewer(QWidget *parent = nullptr) : ViewerBase(parent) {}
    QString name() const override { return QStringLiteral("MyViewer"); }
    QSize getContentSize() const override { return QSize(800, 600); }

protected:
    void loadImpl(QBoxLayout *layout_content, QHBoxLayout * /*layout_control_bar*/) override
    {
        const ViewOptions *opt = options();
        if (!opt || opt->path().isEmpty()) {
            emit sigCommand(VCT_StateChange, VCV_Error);
            return;
        }
        auto *label = new QLabel(opt->path(), this);
        layout_content->addWidget(label);
        emit sigCommand(VCT_StateChange, VCV_Loaded);
    }
};

class MyViewerPlugin final : public QObject, public ViewerPluginInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID ViewerPluginInterface_iid)
    Q_INTERFACES(ViewerPluginInterface)
public:
    ViewerBase *createViewer(QWidget *parent = nullptr) override { return new MyViewer(parent); }
};
```

#### Minimal `CMakeLists.txt` (DLL Plugin):
```cmake
cmake_minimum_required(VERSION 3.22)
project(MyViewer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

set(SEER_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/path/to/Seer-sdk")
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
# List seer/viewerbase.h as a source so AUTOMOC generates moc for ViewerBase (header-only Q_OBJECT).
add_library(MyViewer MODULE myviewer.h myviewer.cpp "${SEER_SDK_DIR}/seer/viewerbase.h")
target_include_directories(MyViewer PRIVATE "${SEER_SDK_DIR}")
target_link_libraries(MyViewer PRIVATE Qt6::Widgets)
```

---

## 📄 Canonical v1 `plugin.json` Schema Specification

Every Canonical v1 plugin must place a strictly valid `plugin.json` in its package root.

> [!WARNING]
> **Strict JSON Compliance:**
> `plugin.json` must be strictly valid UTF-8 JSON. **No comments (`//` or `/* */`) or trailing commas are allowed.**

### Top-Level Fields

| Field Name | Type | Presence | Description |
| :--- | :--- | :--- | :--- |
| `schema_version` | Integer | **Required** | Must be `1`. |
| `id` | String | **Required** | Reverse-domain ID matching `^[a-z0-9]([a-z0-9_-]*[a-z0-9])?(\.[a-z0-9]([a-z0-9_-]*[a-z0-9])?)+$` (e.g. `"io.1218.seer.ipynb-viewer"`). |
| `name` | String | **Required** | Non-empty user-facing display name. |
| `version` | String | **Required** | Semver string (e.g. `"1.0.0"`). |
| `appMinVersion` | String | **Required** | Three-segment version string `major.minor.patch` (e.g. `"4.5.10"`). Must use camelCase `appMinVersion` (`app_min_version` is rejected). |
| `backend` | String | **Required** | `"process"` or `"dll"`. |
| `capabilities` | Array | **Required** | Must contain `["preview"]`. |
| `extensions` | Array | **Required** | Non-empty lowercase extensions without leading dots (e.g. `["ipynb"]`, NOT `[".ipynb"]`). `${type_*}` matcher tokens are **not** allowed for Preview. |
| `invocations` | Object | **Recommended** | Object mapping `"preview"` to its invocation fields below (required for multi-capability manifests; single-capability manifests may also place fields at top level). |
| `description` | String | Optional | Short description. |
| `author` | String | Optional | Developer's name. |
| `homepage` | String | Optional | Project URL. |
| `release_date` | String | Optional | Release date in `YYYY-MM-DD` format (`releaseDate` also accepted). |
| `icon_path` | String | Optional | Relative icon path inside package root (`iconPath` also accepted). |

### `invocations.preview` Fields

| Field Name | Type | Backend | Description |
| :--- | :--- | :--- | :--- |
| `command` | String | **Process (Required)** | Executable filename relative to package root, or `${seer_exe}` / `${seerviewer_exe}` / `${7z}`. Rejected for `dll`. |
| `arguments` | Array | Process (Optional) | String array of CLI arguments (e.g. `["--input", "${input_file}", "--output", "${output_file}.html"]`). Rejected for `dll`. |
| `interpreter` | Object | Process (Optional) | `{ "kind": "<runtime>", "entry": "<relative-path>" }`. `entry` must exist inside package root and is prepended before `arguments`. Rejected for `dll`. |
| `no_cache` | Boolean | Process (Optional) | `true` disables output reuse (`default: false`; no-op on DLL, and Canonical v1 Process Preview already isolates each load per request). Preview-only; rejected if declared at root of a multi-capability manifest. |
| `timeout_ms` | Integer | Process (Optional) | Timeout in milliseconds (`>= -1`; `-1` disables timeout). Rejected for `dll`. |
| `success_exit_codes` | Array | Process (Optional) | Non-empty array of integer exit codes indicating success (default `[0]`). Rejected for `dll`. |
| `entry` | String | **DLL (Required)** | Relative `.dll` path inside package root (must exist and end with `.dll`). |

> Note: `result_schema` is Property-only and `close_after_success` is Control-only; both are rejected for Preview.

---

## 📋 Canonical v1 `plugin.json` Examples

### Example 1: Process (Convert) Preview Plugin
```json
{
  "schema_version": 1,
  "id": "io.1218.seer.ipynb-viewer",
  "name": "Jupyter Notebook",
  "description": "Renders .ipynb notebooks as HTML for preview.",
  "version": "1.2.0",
  "appMinVersion": "4.5.10",
  "backend": "process",
  "capabilities": [
    "preview"
  ],
  "extensions": [
    "ipynb"
  ],
  "invocations": {
    "preview": {
      "command": "ipynb_converter.exe",
      "arguments": [
        "-i",
        "${input_file}",
        "-o",
        "${output_file}.html"
      ],
      "no_cache": false,
      "timeout_ms": 30000,
      "success_exit_codes": [
        0
      ]
    }
  }
}
```

### Example 2: Process Preview with `interpreter`
```json
{
  "schema_version": 1,
  "id": "io.1218.seer.py-preview",
  "name": "Sample Script Preview",
  "version": "1.0.0",
  "appMinVersion": "4.5.10",
  "backend": "process",
  "capabilities": [
    "preview"
  ],
  "extensions": [
    "xyz"
  ],
  "invocations": {
    "preview": {
      "command": "runtime/python.exe",
      "interpreter": {
        "kind": "python",
        "entry": "convert.py"
      },
      "arguments": [
        "--input",
        "${input_file}",
        "--output",
        "${output_file}.html"
      ],
      "no_cache": true,
      "timeout_ms": 15000,
      "success_exit_codes": [
        0
      ]
    }
  }
}
```

### Example 3: DLL Preview Plugin (SDK v3)
```json
{
  "schema_version": 1,
  "id": "io.1218.seer.json-tree-viewer",
  "name": "JsonTreeViewer",
  "description": "Interactive tree viewer for JSON files.",
  "version": "1.0.0",
  "appMinVersion": "4.5.10",
  "backend": "dll",
  "capabilities": [
    "preview"
  ],
  "extensions": [
    "json"
  ],
  "invocations": {
    "preview": {
      "entry": "JsonTreeViewer.dll"
    }
  }
}
```

---

## 🕰️ Legacy Compatibility Format (Read-Only Reference)

Seer still reads pre-Canonical manifests (`type`, `roles`, `entry`, `formats`, `args`) for backward compatibility, **but new plugins should not use this format** (IPC `seer.plugins.install` rejects Legacy packages).

- **Required fields**: `name`, `version`, `type` (`"convert"` or `"dll"`), `roles` (`["viewer"]`), `entry` (relative executable/script/DLL), `formats` (lowercase extensions without leading dots), `appMinVersion` (at least `"3.9.10"` — e.g. `"4.1.3"` for Convert or `"4.2.9"` for SDK v3 DLL; if missing or below `"3.9.10"`, Seer routes the manifest through an older pre-3.9.10 legacy parser), and `args` (required non-empty array for `"convert"`; optional config array passed via `ViewOptionsKeys::kKeyPluginCmd` for `"dll"`).
- **Packaging difference**: Canonical v1 archives always use a **flat root** (`plugin.json` at the root of the `.zip`). Legacy online-catalog Convert archives historically wrapped files inside `<archive-name>/`; never mix flat and nested entries, and always use a flat root for Canonical v1 packages.

---

## 🤖 AI Agent Delivery Requirements

When implementing a plugin from a user request, the AI Agent must:

1. **Confirm the Requirement**:
   - Do not start if the request is missing, still contains placeholder text, or lacks enough detail to identify the target format and desired preview behavior.
   - Ask one clarifying question and wait instead of inventing the missing requirement.
2. **Choose the Architecture**:
   - Select Process (Convert) or DLL based on format, interactivity, performance needs, and available toolchain. State the choice and a brief technical reason before implementation.
3. **Deliver the Complete Plugin**:
   - Create the plugin in a new, appropriately named directory without modifying Seer itself.
   - Include every required source file, `plugin.json`, `README.md` (or `PACKAGE_README.md` staged as `README.md`), assets, representative sample, and build configuration. Do not stop at a plan or isolated snippets.
4. **Verify the Result**:
   - Run every applicable check in the validation checklist below and report exact commands and results.
   - When a compatible Seer installation is available, install the plugin and complete an in-app preview smoke test with the representative sample; otherwise state explicitly that in-app verification remains outstanding.

---

## 🤖 Validation, Packaging & Safety Checklist

### 1. Strict Metadata Verification
- Parse `plugin.json` with a strict JSON parser (e.g. Python `json.loads`) to confirm zero syntax errors, comments, or trailing commas.
- Confirm `id` matches the reverse-domain regex, `appMinVersion` has 3 segments (`major.minor.patch`), and `extensions` entries are lowercase without leading dots or `${type_*}` tokens.
- Confirm `command` / `entry` / `interpreter.entry` match actual files in the package root.

### 2. Sandbox Testing (Process Plugins)
Test the converter locally in PowerShell using a temporary output path outside the input file's directory:
```powershell
# Executable converter:
.\ipynb_converter.exe -i "C:\Test\sample.ipynb" -o "C:\Temp\out_base.html"
$LASTEXITCODE  # Must be 0 (or listed in success_exit_codes); verify C:\Temp\out_base.html exists

# Interpreter + script:
.\runtime\python.exe .\convert.py --input "C:\Test\sample.xyz" --output "C:\Temp\out_base.html"
$LASTEXITCODE
```
- Confirm **no output or temporary files are written next to the source input file**.

### 3. Packaging (Canonical v1 Flat Root ZIP)
Stage only runtime files (`plugin.json`, binary/DLL/script, `README.md`, and required assets — never source or build trees) into a clean `dist/` folder, then pack from **inside** `dist/` with an absolute archive path:
```powershell
Push-Location dist
7z a -tzip -mx=9 "C:\Output\my-viewer-plugin-1.0.0.zip" *
# If 7z is unavailable, use PowerShell's highest Deflate level:
# Compress-Archive -Path * -DestinationPath "C:\Output\my-viewer-plugin-1.0.0.zip" -CompressionLevel Optimal -Force
Pop-Location
7z l "C:\Output\my-viewer-plugin-1.0.0.zip"
```
- Confirm `plugin.json` is at the archive root (`plugin.json`, not `dist/plugin.json` or mixed levels) and uses standard Deflate compression (`-tzip -mx=9`).
- Verify installation via **Seer Settings > Viewers > Local > +** (or via IPC `seer.plugins.install`).

### 4. Dependency Declaration & HTML Sanitization
- Document any external runtime in `README.md` (prefer self-contained `.exe` or bundled runtime).
- If generating HTML output, escape/sanitize all untrusted data extracted from source files before embedding it into the HTML template.

---

Rendered documentation for the same capability: https://1218.io/docs/seer/create-plugin.html#viewers
