# Seer SDK

The Seer SDK exposes two interfaces for integrating with [Seer](https://1218.io) on Windows.

| Interface | Runs in | Prompt to copy | Contract |
| :--- | :--- | :--- | :--- |
| Out-of-process IPC | Your own process, in any language with Win32 FFI | [Integrate Seer with an AI Agent](https://1218.io/docs/seer/app-compatibility.html#ai-agent-prompt) | [IPC_PROMPT.md](IPC_PROMPT.md) |
| Preview plugins (viewers) | Convert plugins run as an external process; DLL plugins run inside Seer as a Qt DLL (C++17, Qt 6.8) | [Build a Preview Plugin with an AI Agent](https://1218.io/docs/seer/create-plugin.html#viewers) | [Viewer_Plugin_PROMPT.md](Viewer_Plugin_PROMPT.md) |

The documentation page holds the instruction you give an AI coding agent; the contract file here is what that instruction points at.

C++ headers for both interfaces are in [`seer/`](seer/): the IPC protocol constants and the DLL plugin ABI. Runnable IPC samples are in [`examples/`](examples/); Canonical v1 DLL viewer reference projects include [CertViewer](https://github.com/ccseer/CertViewer) and [PatchViewer](https://github.com/ccseer/PatchViewer), and additional preview plugin samples are in [Seer-plugins](https://github.com/ccseer/Seer-plugins) and on the [documentation page](https://1218.io/docs/seer/create-plugin.html#viewers).

Issues: https://github.com/ccseer/Seer/issues
