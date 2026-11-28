#pragma once

// Pure Seer IPC Business Logic Layer (Decoupled from Win32 UI layout/controls).
//
// Encapsulates:
//   - Dynamic Explorer registration & SEER_CORE_READY / 4000->4001 handling
//   - Overlapped Named Pipe JSON-RPC 2.0 (via AsyncPipeClient)
//   - WM_COPYDATA 6000/6001 JSON-RPC 2.0 transport switching
//   - Typed wrappers for all v2 methods & legacy WM_COPYDATA (5000-5010)
//   - Escape/surrogate-aware JSON response parsing and request-id tracking

#include <Windows.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "async_pipe_client.h"
#include "seer/ipc.h"
#include "seer/ipclegacyhelper.h"
#include "seer/ipcv2helper.h"

namespace seer_example {

enum class RpcTransport {
    Pipe,
    WmCopyData6000,
};

struct PreviewOpenRequest {
    std::wstring path;
    std::string mode = "main";
    std::string ifAlreadyOpen;
    std::string viewer;
    std::string seekMs;
    std::optional<RECT> rect;
    std::optional<bool> fullscreen;
    bool focus = true;
};

struct SeerIpcCallbacks {
    std::function<void(const std::wstring &)> onLog;
    std::function<void()> onStatusChanged;
    std::function<void(const std::string &)> onSessionIdUpdated;
    std::function<void(const std::vector<std::string> &)>
        onViewerActionsUpdated;
    std::function<void(const std::string &)> onResponse;
    std::function<void(const std::string &)> onEvent;

    // Background-thread hooks for marshaling pipe frames onto the UI thread.
    std::function<void(const std::string &)> postPipeResponse;
    std::function<void(const std::string &)> postPipeEvent;
    std::function<void(DWORD)> postPipeDisconnected;
};

namespace detail {

inline bool isAsciiWs(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline std::string trimAscii(const std::string &s)
{
    size_t start = 0;
    while (start < s.size() && isAsciiWs(s[start])) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && isAsciiWs(s[end - 1])) {
        --end;
    }
    return s.substr(start, end - start);
}

inline bool parseStrictUint64(const std::string &text, std::uint64_t &out)
{
    const std::string trimmed = trimAscii(text);
    if (trimmed.empty()) {
        return false;
    }
    const char *begin = trimmed.data();
    const char *end   = begin + trimmed.size();
    std::uint64_t val = 0;
    const auto res    = std::from_chars(begin, end, val, 10);
    if (res.ec != std::errc{} || res.ptr != end) {
        return false;
    }
    out = val;
    return true;
}

inline size_t skipJsonWs(const std::string &json, size_t pos)
{
    while (pos < json.size() && isAsciiWs(json[pos])) {
        ++pos;
    }
    return pos;
}

inline void appendUtf8CodePoint(std::string &out, std::uint32_t cp)
{
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    }
    else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline bool parseHex4(const std::string &json, size_t pos, std::uint32_t &out)
{
    if (pos + 4 > json.size()) {
        return false;
    }
    const char *p  = json.data() + pos;
    const auto res = std::from_chars(p, p + 4, out, 16);
    return res.ec == std::errc{} && res.ptr == p + 4;
}

inline bool parseJsonString(const std::string &json,
                            size_t pos,
                            std::string &outVal,
                            size_t &outNext)
{
    pos = skipJsonWs(json, pos);
    if (pos >= json.size() || json[pos] != '"') {
        return false;
    }
    ++pos;
    std::string val;
    while (pos < json.size()) {
        const char ch = json[pos++];
        if (ch == '"') {
            outVal  = std::move(val);
            outNext = pos;
            return true;
        }
        if (ch != '\\') {
            val.push_back(ch);
            continue;
        }
        if (pos >= json.size()) {
            return false;
        }
        const char esc = json[pos++];
        switch (esc) {
        case '"':
        case '\\':
        case '/':
            val.push_back(esc);
            break;
        case 'b':
            val.push_back('\b');
            break;
        case 'f':
            val.push_back('\f');
            break;
        case 'n':
            val.push_back('\n');
            break;
        case 'r':
            val.push_back('\r');
            break;
        case 't':
            val.push_back('\t');
            break;
        case 'u': {
            std::uint32_t cp = 0;
            if (!parseHex4(json, pos, cp)) {
                return false;
            }
            pos += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                std::uint32_t low = 0;
                if (pos + 6 <= json.size() && json[pos] == '\\'
                    && json[pos + 1] == 'u' && parseHex4(json, pos + 2, low)
                    && low >= 0xDC00 && low <= 0xDFFF) {
                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    pos += 6;
                }
                else {
                    cp = 0xFFFD;
                }
            }
            else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                cp = 0xFFFD;
            }
            appendUtf8CodePoint(val, cp);
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

inline bool skipJsonValue(const std::string &json, size_t pos, size_t &outNext)
{
    pos = skipJsonWs(json, pos);
    if (pos >= json.size()) {
        return false;
    }
    if (json[pos] == '"') {
        std::string unused;
        return parseJsonString(json, pos, unused, outNext);
    }
    if (json[pos] == '{' || json[pos] == '[') {
        int depth     = 0;
        bool inString = false;
        bool escaped  = false;
        for (; pos < json.size(); ++pos) {
            const char ch = json[pos];
            if (inString) {
                escaped  = (!escaped && ch == '\\');
                inString = escaped || (ch != '"');
                continue;
            }
            if (ch == '"') {
                inString = true;
            }
            else if (ch == '{' || ch == '[') {
                ++depth;
            }
            else if ((ch == '}' || ch == ']') && --depth == 0) {
                outNext = pos + 1;
                return true;
            }
        }
        return false;
    }
    const size_t start = pos;
    while (pos < json.size() && json[pos] != ',' && json[pos] != '}'
           && json[pos] != ']' && !isAsciiWs(json[pos])) {
        ++pos;
    }
    outNext = pos;
    return pos > start;
}

inline bool findObjectMemberValue(const std::string &json,
                                  size_t objStart,
                                  const std::string &targetKey,
                                  size_t &outValStart)
{
    size_t pos = skipJsonWs(json, objStart);
    if (pos >= json.size() || json[pos] != '{') {
        return false;
    }
    ++pos;
    for (;;) {
        pos = skipJsonWs(json, pos);
        if (pos >= json.size() || json[pos] == '}') {
            return false;
        }
        std::string key;
        if (!parseJsonString(json, pos, key, pos)) {
            return false;
        }
        pos = skipJsonWs(json, pos);
        if (pos >= json.size() || json[pos] != ':') {
            return false;
        }
        pos = skipJsonWs(json, pos + 1);
        if (key == targetKey) {
            outValStart = pos;
            return true;
        }
        if (!skipJsonValue(json, pos, pos)) {
            return false;
        }
        pos = skipJsonWs(json, pos);
        if (pos < json.size() && json[pos] == ',') {
            ++pos;
            continue;
        }
        return false;
    }
}

inline bool extractObjectStringMember(const std::string &json,
                                      size_t objStart,
                                      const std::string &key,
                                      std::string &outVal)
{
    size_t valStart = 0;
    size_t next     = 0;
    return findObjectMemberValue(json, objStart, key, valStart)
           && parseJsonString(json, valStart, outVal, next);
}

template <typename Fn>
inline bool forEachJsonArrayElement(const std::string &json,
                                    size_t objStart,
                                    const std::string &key,
                                    Fn &&visitor)
{
    size_t pos = 0;
    if (!findObjectMemberValue(json, objStart, key, pos)) {
        return false;
    }
    pos = skipJsonWs(json, pos);
    if (pos >= json.size() || json[pos] != '[') {
        return false;
    }
    ++pos;
    for (;;) {
        pos = skipJsonWs(json, pos);
        if (pos >= json.size()) {
            return false;
        }
        if (json[pos] == ']') {
            return true;
        }
        if (!visitor(pos)) {
            return false;
        }
        pos = skipJsonWs(json, pos);
        if (pos < json.size() && json[pos] == ',') {
            ++pos;
            continue;
        }
        return pos < json.size() && json[pos] == ']';
    }
}

inline bool extractObjectStringArrayMember(const std::string &json,
                                           size_t objStart,
                                           const std::string &key,
                                           std::vector<std::string> &out)
{
    out.clear();
    return forEachJsonArrayElement(json, objStart, key, [&](size_t &pos) {
        if (json[pos] == '"') {
            std::string item;
            if (!parseJsonString(json, pos, item, pos)) {
                return false;
            }
            if (!item.empty()) {
                out.push_back(std::move(item));
            }
            return true;
        }
        return skipJsonValue(json, pos, pos);
    });
}

inline bool extractActionIdsFromResult(const std::string &json,
                                       size_t resultStart,
                                       std::vector<std::string> &outIds)
{
    outIds.clear();
    return forEachJsonArrayElement(
        json, resultStart, "actions", [&](size_t &pos) {
            if (json[pos] == '{') {
                std::string id;
                if (extractObjectStringMember(json, pos, "id", id)
                    && !id.empty()
                    && std::find(outIds.begin(), outIds.end(), id)
                           == outIds.end()) {
                    outIds.push_back(std::move(id));
                }
            }
            return skipJsonValue(json, pos, pos);
        });
}

}  // namespace detail

class SeerIpcService {
public:
    static std::wstring formatWin32Error(DWORD err)
    {
        wchar_t *msgBuf = nullptr;
        const DWORD len = FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
                | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
        std::wstring out = std::to_wstring(err);
        if (len > 0 && msgBuf) {
            std::wstring msg(msgBuf, len);
            while (!msg.empty()
                   && (msg.back() == L'\r' || msg.back() == L'\n')) {
                msg.pop_back();
            }
            out += L" (" + msg + L")";
            LocalFree(msgBuf);
        }
        return out;
    }

    void attachHost(HWND hostHwnd, SeerIpcCallbacks callbacks)
    {
        m_hostHwnd  = hostHwnd;
        m_callbacks = std::move(callbacks);
        m_pipe.setCallbacks(
            [this](const std::string &r) {
                if (m_callbacks.postPipeResponse) {
                    m_callbacks.postPipeResponse(r);
                }
            },
            [this](const std::string &e) {
                if (m_callbacks.postPipeEvent) {
                    m_callbacks.postPipeEvent(e);
                }
            },
            [this](DWORD err) {
                if (m_callbacks.postPipeDisconnected) {
                    m_callbacks.postPipeDisconnected(err);
                }
            });
    }

    void setTransport(RpcTransport t) noexcept
    {
        m_transport = t;
    }
    RpcTransport transport() const noexcept
    {
        return m_transport;
    }
    bool isPipeConnected() const noexcept
    {
        return m_pipe.isConnected();
    }
    bool isRegistered4002() const noexcept
    {
        return m_registered4002;
    }

    void startup()
    {
        if (HWND seerHwnd = seer::v2::findSeerWindow()) {
            m_registered4002 = seer::v2::registerExplorer(seerHwnd, m_hostHwnd);
            log(std::wstring(L"[4002] Startup registerExplorer -> ")
                + (m_registered4002 ? L"TRUE" : L"FALSE"));
        }
        else {
            log(L"[Startup] SeerWindowClass not found; waiting for "
                L"SEER_CORE_READY or manual connect.");
        }
        connectPipeInternal(L"[Pipe] Initial connect failed: ");
        notifyStatus();
    }

    void shutdown()
    {
        if (HWND seerHwnd = seer::v2::findSeerWindow();
            seerHwnd && m_hostHwnd) {
            seer::v2::unregisterExplorer(seerHwnd, m_hostHwnd);
        }
        m_registered4002 = false;
        {
            std::lock_guard<std::mutex> lock(m_pendingMutex);
            m_pendingMethods.clear();
            m_pendingOrder.clear();
        }
        m_pipe.disconnect();
    }

    void onSeerCoreReady()
    {
        m_registered4002 = seer::v2::registerExplorer(
            seer::v2::findSeerWindow(), m_hostHwnd);
        log(std::wstring(L"[SEER_CORE_READY] Re-registered 4002 -> ")
            + (m_registered4002 ? L"TRUE" : L"FALSE"));
        if (m_pipe.isConnected()) {
            m_pipe.disconnect();
        }
        connectPipeInternal(L"[SEER_CORE_READY] Reconnect failed: ");
        notifyStatus();
    }

    LRESULT handleWmCopyData(const COPYDATASTRUCT *pcds,
                             const std::wstring &selectedPath)
    {
        if (!pcds) {
            return FALSE;
        }
        if (pcds->dwData == SEER_REQUEST_PATH) {
            const bool ok = seer::v2::replyExplorerPath(
                seer::v2::findSeerWindow(), m_hostHwnd, selectedPath, 150);
            log(L"[4000 -> 4001] Spacebar path reply ("
                + std::wstring(ok ? L"OK" : L"FAILED") + L"): " + selectedPath);
            return TRUE;
        }
        if (pcds->dwData == SEER_V2_RESPONSE) {
            if (pcds->lpData && pcds->cbData > 0
                && pcds->cbData <= seer::v2::kMaxFrameBytes) {
                std::string json(static_cast<const char *>(pcds->lpData),
                                 pcds->cbData);
                while (!json.empty() && json.back() == '\0') {
                    json.pop_back();
                }
                logUtf8(L"[6001 <-] ", json);
                handleJsonRpcResponse(json);
            }
            return TRUE;
        }
        return FALSE;
    }

    void handlePipeResponse(const std::string &json)
    {
        logUtf8(L"[Pipe <-] ", json);
        handleJsonRpcResponse(json);
    }

    void handlePipeEvent(const std::string &json)
    {
        logUtf8(L"[Event] ", json);
        if (m_callbacks.onEvent) {
            m_callbacks.onEvent(json);
        }
    }

    void handlePipeDisconnected(DWORD err)
    {
        if (m_pipe.isConnected()) {
            return;
        }
        m_pipe.disconnect();
        clearPendingByPrefix(false);
        log(L"[Pipe] Server disconnected: " + formatWin32Error(err));
        notifyStatus();
    }

    // --- Connection & Dynamic Explorer ---
    void connectPipe()
    {
        connectPipeInternal(L"[Pipe] Connect failed: ");
        notifyStatus();
    }

    void disconnectPipe()
    {
        m_pipe.disconnect();
        clearPendingByPrefix(false);
        log(L"[Pipe] Disconnected.");
        notifyStatus();
    }

    void registerExplorer4002()
    {
        m_registered4002 = seer::v2::registerExplorer(
            seer::v2::findSeerWindow(), m_hostHwnd);
        log(std::wstring(L"[4002] SEER_REGISTER_EXPLORER -> ")
            + (m_registered4002 ? L"TRUE" : L"FALSE"));
        notifyStatus();
    }

    void unregisterExplorer4003()
    {
        HWND seerHwnd = seer::v2::findSeerWindow();
        if (!seerHwnd) {
            m_registered4002 = false;
            log(L"[4003] SeerWindowClass not found; cleared registration "
                L"state.");
            notifyStatus();
            return;
        }
        const bool ok = seer::v2::unregisterExplorer(seerHwnd, m_hostHwnd);
        if (ok) {
            m_registered4002 = false;
        }
        log(std::wstring(L"[4003] SEER_UNREGISTER_EXPLORER -> ")
            + (ok ? L"TRUE" : L"FALSE"));
        notifyStatus();
    }

    void rpcExplorerRegister(const std::string &name = {})
    {
        std::string p = R"({"topHwnd":)" + std::to_string(hostHwndUint32());
        if (!name.empty()) {
            p += R"(,"name":")" + seer::v2::escapeJson(name) + "\"";
        }
        sendRpc("seer.explorer.register", p + "}");
    }

    void rpcExplorerUnregister()
    {
        sendRpc("seer.explorer.unregister",
                R"({"topHwnd":)" + std::to_string(hostHwndUint32()) + "}");
    }

    void rpcExplorerSuspend(bool suspended)
    {
        sendRpc("seer.explorer.suspend",
                R"({"topHwnd":)" + std::to_string(hostHwndUint32())
                    + R"(,"suspended":)" + (suspended ? "true" : "false")
                    + "}");
    }

    // --- Discovery, Events, Preview, Window & Plugins ---
    void viewersList(bool includeDisabled)
    {
        sendRpc("seer.viewers.list",
                includeDisabled ? R"({"includeDisabled":true})" : "{}");
    }

    void viewersResolve(const std::wstring &path, bool detectMime)
    {
        if (path.empty()) {
            log(L"[UI] No file or directory selected.");
            return;
        }
        sendRpc("seer.viewers.resolve",
                std::string(R"({"path":")") + seer::v2::escapeJsonWide(path)
                    + R"(","detectMime":)" + (detectMime ? "true" : "false")
                    + "}");
    }

    void eventsSubscribeAll()
    {
        sendEventsCommand("seer.events.subscribe");
    }
    void eventsUnsubscribeAll()
    {
        sendEventsCommand("seer.events.unsubscribe");
    }

    bool sendSessionRpc(const std::string &method, const std::string &sid)
    {
        return sendRpc(method, sessionOnlyParams(sid));
    }

    void sendSessionStringRpc(const std::string &method,
                              const std::string &sid,
                              const std::string &field,
                              const std::string &value,
                              const wchar_t *emptyHint = nullptr)
    {
        if (emptyHint && value.empty()) {
            log(emptyHint);
            return;
        }
        sendRpc(method, withOptionalSession(
                            sid, "\"" + field + "\":\""
                                     + seer::v2::escapeJson(value) + "\""));
    }

    void windowSetBool(const std::string &method,
                       const std::string &sid,
                       const std::string &field,
                       bool value)
    {
        sendRpc(method,
                withOptionalSession(
                    sid, "\"" + field + "\":" + (value ? "true" : "false")));
    }

    void windowSetBounds(const std::string &sid, int x, int y, int w, int h)
    {
        sendRpc("seer.window.setBounds",
                withOptionalSession(
                    sid, R"("rect":{"x":)" + std::to_string(x) + R"(,"y":)"
                             + std::to_string(y) + R"(,"width":)"
                             + std::to_string(w) + R"(,"height":)"
                             + std::to_string(h) + "}"));
    }

    void previewOpen(const PreviewOpenRequest &req)
    {
        if (req.path.empty()) {
            log(L"[UI] No file or directory selected.");
            return;
        }
        const std::string mode
            = req.mode.empty() ? std::string("main") : req.mode;
        std::string p = std::string(R"({"path":")")
                        + seer::v2::escapeJsonWide(req.path) + R"(","mode":")"
                        + seer::v2::escapeJson(mode) + "\"";
        if (mode == "main" && !req.ifAlreadyOpen.empty()) {
            p += R"(,"ifAlreadyOpen":")"
                 + seer::v2::escapeJson(req.ifAlreadyOpen) + "\"";
        }
        if (mode != "standalone") {
            if (req.rect.has_value()) {
                p += R"(,"rect":{"x":)" + std::to_string(req.rect->left)
                     + R"(,"y":)" + std::to_string(req.rect->top)
                     + R"(,"width":)"
                     + std::to_string(req.rect->right - req.rect->left)
                     + R"(,"height":)"
                     + std::to_string(req.rect->bottom - req.rect->top) + "}";
            }
            p += std::string(R"(,"focus":)") + (req.focus ? "true" : "false");
            if (!req.viewer.empty()) {
                p += R"(,"viewer":")" + seer::v2::escapeJson(req.viewer) + "\"";
            }
        }
        if (req.fullscreen.has_value()) {
            p += std::string(R"(,"fullscreen":)")
                 + (*req.fullscreen ? "true" : "false");
        }
        if (!req.seekMs.empty()) {
            std::uint64_t ms = 0;
            if (!detail::parseStrictUint64(req.seekMs, ms)) {
                log(L"[UI] Invalid seekMs; enter a non-negative integer.");
                return;
            }
            p += R"(,"seekMs":)" + std::to_string(ms);
        }
        sendRpc("seer.preview.open", p + "}");
    }

    void pluginsList(const std::string &capability = {},
                     bool managedOnly              = false)
    {
        std::string inner;
        if (!capability.empty()) {
            inner += R"("capability":")" + seer::v2::escapeJson(capability)
                     + "\"";
        }
        if (managedOnly) {
            if (!inner.empty()) {
                inner += ",";
            }
            inner += R"("managedOnly":true)";
        }
        sendRpc("seer.plugins.list", "{" + inner + "}");
    }

    void pluginsInstall(const std::wstring &zipPath, bool dryRun)
    {
        if (zipPath.empty()) {
            log(L"[UI] Provide a local absolute .zip path for "
                L"plugins.install.");
            return;
        }
        sendRpc("seer.plugins.install",
                std::string(R"({"zipPath":")")
                    + seer::v2::escapeJsonWide(zipPath) + R"(","dryRun":)"
                    + (dryRun ? "true" : "false") + "}");
    }

    void pluginsUpgrade(const std::wstring &zipPath,
                        const std::string &expectedId,
                        bool dryRun,
                        bool allowDowngrade = false)
    {
        if (zipPath.empty()) {
            log(L"[UI] Provide a local absolute .zip path for "
                L"plugins.upgrade.");
            return;
        }
        std::string p = std::string(R"({"zipPath":")")
                        + seer::v2::escapeJsonWide(zipPath) + R"(","dryRun":)"
                        + (dryRun ? "true" : "false");
        if (!expectedId.empty()) {
            p += R"(,"expectedId":")" + seer::v2::escapeJson(expectedId) + "\"";
        }
        if (allowDowngrade) {
            p += R"(,"allowDowngrade":true)";
        }
        sendRpc("seer.plugins.upgrade", p + "}");
    }

    void pluginsRemove(const std::string &id, bool dryRun)
    {
        if (id.empty()) {
            log(L"[UI] Enter a plugin ID for plugins.remove.");
            return;
        }
        sendRpc("seer.plugins.remove",
                std::string(R"({"id":")") + seer::v2::escapeJson(id)
                    + R"(","dryRun":)" + (dryRun ? "true" : "false") + "}");
    }

    bool sendRpc(const std::string &method,
                 const std::string &paramsJson = "{}",
                 std::uint64_t *outId          = nullptr)
    {
        if (m_transport == RpcTransport::WmCopyData6000) {
            HWND seerHwnd = seer::v2::findSeerWindow();
            if (!seerHwnd) {
                log(L"[6000] SeerWindowClass not found.");
                return false;
            }
            const std::uint64_t id = m_wm6000NextId++;
            const std::string req
                = seer::v2::buildRequest(id, method, paramsJson);
            if (outId) {
                *outId = id;
            }
            recordPendingMethod(id, method, true);
            logUtf8(L"[6000 ->] ", req);
            DWORD_PTR res = 0;
            if (!seer::v2::sendV2JsonRpc(seerHwnd, m_hostHwnd, req, 500,
                                         &res)) {
                erasePendingMethod(id);
                log(L"[6000] SendMessageTimeoutW failed or Seer rejected "
                    L"request.");
                return false;
            }
            return true;
        }

        if (!m_pipe.isConnected()) {
            log(L"[Pipe] Not connected. Click 'Connect Pipe' or check 'Use "
                L"WM_COPYDATA 6000'.");
            return false;
        }
        return sendPipeRpc(method, paramsJson, outId);
    }

    // --- Legacy WM_COPYDATA (5000-5010) ---
    void legacyInvoke(int cmd, const std::wstring &path)
    {
        HWND seerHwnd = seer::findSeerWindow();
        if (path.empty() || !seerHwnd) {
            log(L"[Legacy] Missing selected path or SeerWindowClass.");
            return;
        }
        const ULONGLONG now = GetTickCount64();
        if (m_lastLegacyInvokeTick != 0
            && (now - m_lastLegacyInvokeTick) < 200) {
            log(L"[Legacy] Warning: SEER_INVOKE_* calls should be spaced by "
                L">= 200 ms.");
        }
        m_lastLegacyInvokeTick = now;
        const bool ok          = seer::sendPathCommand(seerHwnd, cmd, path);
        log(L"[Legacy " + std::to_wstring(cmd) + L"] -> "
            + (ok ? L"TRUE" : L"FALSE"));
    }

    void legacySimple(int cmd)
    {
        HWND seerHwnd = seer::findSeerWindow();
        if (!seerHwnd) {
            log(L"[Legacy " + std::to_wstring(cmd)
                + L"] SeerWindowClass not found.");
            return;
        }
        if (cmd == SEER_GET_CURRENT_FILE) {
            std::wstring cur;
            const bool ok = seer::requestCurrentFile(seerHwnd, cur);
            log(L"[Legacy 5006 SEER_GET_CURRENT_FILE] -> "
                + (ok ? cur : L"(empty / FALSE)"));
            return;
        }
        const LRESULT res = seer::sendSimpleCommand(seerHwnd, cmd);
        log(L"[Legacy " + std::to_wstring(cmd) + L"] -> "
            + std::to_wstring(static_cast<long long>(res)));
    }

private:
    struct PendingRequest {
        std::string method;
        bool via6000 = false;
    };

    static const std::vector<std::string> &defaultAllEvents()
    {
        static const std::vector<std::string> kEvents = {
            "preview.opened",           "preview.fileChanged",
            "preview.loadStateChanged", "preview.viewerChanged",
            "preview.closed",           "preview.propertiesUpdated",
            "window.pinnedChanged",     "window.fullscreenChanged",
            "window.inspectorChanged",  "app.stateChanged",
            "plugins.changed",
        };
        return kEvents;
    }

    static std::string sessionOnlyParams(const std::string &sid)
    {
        return sid.empty() ? std::string("{}")
                           : (std::string(R"({"sessionId":")")
                              + seer::v2::escapeJson(sid) + "\"}");
    }

    static std::string withOptionalSession(const std::string &sid,
                                           const std::string &fields)
    {
        return sid.empty()
                   ? ("{" + fields + "}")
                   : (std::string(R"({"sessionId":")")
                      + seer::v2::escapeJson(sid) + "\"," + fields + "}");
    }

    std::uint32_t hostHwndUint32() const noexcept
    {
        return static_cast<std::uint32_t>(
            reinterpret_cast<std::uintptr_t>(m_hostHwnd));
    }

    bool connectPipeInternal(const wchar_t *errorPrefix)
    {
        clearPendingByPrefix(false);
        DWORD err = ERROR_SUCCESS;
        if (m_pipe.connect(&err)) {
            log(L"[Pipe] Connected to \\\\.\\pipe\\Seer.IPC.v2."
                + std::to_wstring(m_pipe.sessionId()));
            sendPipeRpc("seer.getInfo", "{}");
            return true;
        }
        log(std::wstring(errorPrefix) + formatWin32Error(err));
        return false;
    }

    bool sendPipeRpc(const std::string &method,
                     const std::string &paramsJson = "{}",
                     std::uint64_t *outId          = nullptr)
    {
        if (!m_pipe.isConnected()) {
            return false;
        }
        const std::uint64_t id = m_pipe.allocateRequestId();
        DWORD err              = ERROR_SUCCESS;
        std::string reqJson;
        recordPendingMethod(id, method, false);
        if (!m_pipe.sendRequestWithId(id, method, paramsJson, &err, &reqJson)) {
            erasePendingMethod(id);
            log(L"[Pipe] sendRequest(" + seer::v2::utf8ToWide(method)
                + L") failed: " + formatWin32Error(err));
            return false;
        }
        if (outId) {
            *outId = id;
        }
        logUtf8(L"[Pipe ->] ", reqJson);
        return true;
    }

    void recordPendingMethod(std::uint64_t id,
                             const std::string &method,
                             bool via6000)
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        if (m_pendingOrder.size() > 512) {
            m_pendingOrder.erase(
                std::remove_if(m_pendingOrder.begin(), m_pendingOrder.end(),
                               [this](std::uint64_t k) {
                                   return m_pendingMethods.find(k)
                                          == m_pendingMethods.end();
                               }),
                m_pendingOrder.end());
        }
        while (m_pendingMethods.size() >= 256 && !m_pendingOrder.empty()) {
            m_pendingMethods.erase(m_pendingOrder.front());
            m_pendingOrder.pop_front();
        }
        if (m_pendingMethods.find(id) == m_pendingMethods.end()) {
            m_pendingOrder.push_back(id);
        }
        m_pendingMethods[id] = PendingRequest{method, via6000};
    }

    void erasePendingMethod(std::uint64_t id)
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        m_pendingMethods.erase(id);
    }

    void clearPendingByPrefix(bool via6000)
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        for (auto it = m_pendingMethods.begin();
             it != m_pendingMethods.end();) {
            it = (it->second.via6000 == via6000) ? m_pendingMethods.erase(it)
                                                 : std::next(it);
        }
    }

    void sendEventsCommand(const std::string &method)
    {
        const auto &evs = m_supportedEvents.empty() ? defaultAllEvents()
                                                    : m_supportedEvents;
        std::string arr = "[";
        for (size_t i = 0; i < evs.size(); ++i) {
            if (i > 0) {
                arr += ",";
            }
            arr += "\"" + seer::v2::escapeJson(evs[i]) + "\"";
        }
        arr += "]";
        sendRpc(method, R"({"events":)" + arr + "}");
    }

    void handleJsonRpcResponse(const std::string &json)
    {
        std::string method;
        std::uint64_t respId = 0;
        if (seer::v2::detail::extractTopLevelUintId(json, respId)) {
            std::lock_guard<std::mutex> lock(m_pendingMutex);
            if (auto it = m_pendingMethods.find(respId);
                it != m_pendingMethods.end()) {
                method = std::move(it->second.method);
                m_pendingMethods.erase(it);
            }
        }

        size_t resStart = 0;
        if (detail::findObjectMemberValue(json, 0, "result", resStart)
            && resStart < json.size() && json[resStart] == '{') {
            std::string sid;
            if (detail::extractObjectStringMember(json, resStart, "sessionId",
                                                  sid)
                && !sid.empty() && m_callbacks.onSessionIdUpdated) {
                m_callbacks.onSessionIdUpdated(sid);
            }

            size_t protoPos = 0;
            if (method == "seer.getInfo"
                || (method.empty()
                    && detail::findObjectMemberValue(
                        json, resStart, "protocolVersion", protoPos))) {
                std::vector<std::string> events;
                if (detail::extractObjectStringArrayMember(json, resStart,
                                                           "events", events)
                    && !events.empty()) {
                    m_supportedEvents = std::move(events);
                    log(L"[Info] Cached "
                        + std::to_wstring(m_supportedEvents.size())
                        + L" supported event names from seer.getInfo.");
                }
            }

            std::vector<std::string> actions;
            if (detail::extractActionIdsFromResult(json, resStart, actions)
                && (method == "seer.preview.listViewerActions"
                    || method.empty())) {
                if (m_callbacks.onViewerActionsUpdated) {
                    m_callbacks.onViewerActionsUpdated(actions);
                }
                log(L"[Actions] Loaded " + std::to_wstring(actions.size())
                    + L" action IDs into dropdown.");
            }
        }

        if (m_callbacks.onResponse) {
            m_callbacks.onResponse(json);
        }
    }

    void log(const std::wstring &msg)
    {
        if (m_callbacks.onLog) {
            m_callbacks.onLog(msg);
        }
    }

    void logUtf8(const std::wstring &prefix, const std::string &utf8)
    {
        log(prefix + seer::v2::utf8ToWide(utf8));
    }

    void notifyStatus()
    {
        if (m_callbacks.onStatusChanged) {
            m_callbacks.onStatusChanged();
        }
    }

    HWND m_hostHwnd                  = nullptr;
    RpcTransport m_transport         = RpcTransport::Pipe;
    bool m_registered4002            = false;
    std::uint64_t m_wm6000NextId     = (1ULL << 62);
    ULONGLONG m_lastLegacyInvokeTick = 0;
    std::vector<std::string> m_supportedEvents;
    std::mutex m_pendingMutex;
    std::deque<std::uint64_t> m_pendingOrder;
    std::unordered_map<std::uint64_t, PendingRequest> m_pendingMethods;
    AsyncPipeClient m_pipe;
    SeerIpcCallbacks m_callbacks;
};

}  // namespace seer_example
