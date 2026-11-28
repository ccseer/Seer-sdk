#pragma once

// Asynchronous Overlapped Named Pipe JSON-RPC 2.0 Client for Seer IPC v2.
//
// Security & concurrency contract (IPC_PROMPT.md):
//   - Pipe: \\.\pipe\Seer.IPC.v2.<SessionId>
//   - Access: 0x0012018B (seer::v2::kClientDesiredAccess, never GENERIC_WRITE)
//   - Flags: SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION |
//     FILE_FLAG_OVERLAPPED
//   - Fail-closed verification: GetNamedPipeServerSessionId + owner SID check
//   - Mode: PIPE_READMODE_MESSAGE with ERROR_MORE_DATA reassembly (<= 64 KiB)
//   - Dedicated reader thread with WaitForMultipleObjects + CancelIoEx.
//
// Threading note: Callbacks run on the reader thread; do not destroy
// AsyncPipeClient from inside a callback.

#include <Windows.h>
#include <aclapi.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "seer/ipc.h"
#include "seer/ipcv2helper.h"

namespace seer_example {

class AsyncPipeClient {
public:
    using FrameCallback      = std::function<void(const std::string &)>;
    using DisconnectCallback = std::function<void(DWORD win32Error)>;

    AsyncPipeClient() = default;
    ~AsyncPipeClient()
    {
        disconnect();
    }

    AsyncPipeClient(const AsyncPipeClient &)            = delete;
    AsyncPipeClient &operator=(const AsyncPipeClient &) = delete;

    void setCallbacks(FrameCallback onResponse,
                      FrameCallback onEvent,
                      DisconnectCallback onDisconnected)
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        m_onResponse     = std::move(onResponse);
        m_onEvent        = std::move(onEvent);
        m_onDisconnected = std::move(onDisconnected);
    }

    bool isConnected() const noexcept
    {
        return m_connected.load();
    }

    DWORD sessionId() const noexcept
    {
        return m_sessionId.load();
    }

    bool connect(DWORD *outErr = nullptr)
    {
        std::lock_guard<std::recursive_mutex> lifecycleLock(m_lifecycleMutex);
        disconnectLocked();

        DWORD sessionId = 0;
        const std::wstring pipeName
            = seer::v2::pipeNameForCurrentSession(&sessionId);
        if (pipeName.empty()) {
            return fail(outErr, GetLastError());
        }

        const DWORD flags = SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION
                            | FILE_FLAG_OVERLAPPED;
        seer::v2::detail::HandleGuard pipeGuard{
            CreateFileW(pipeName.c_str(), seer::v2::kClientDesiredAccess, 0,
                        nullptr, OPEN_EXISTING, flags, nullptr)};
        if (pipeGuard.h == INVALID_HANDLE_VALUE) {
            return fail(outErr, GetLastError());
        }

        DWORD verifyErr = ERROR_SUCCESS;
        if (!seer::v2::detail::verifyPipeServer(pipeGuard.h, sessionId,
                                                &verifyErr)) {
            return fail(outErr, verifyErr);
        }

        DWORD mode = PIPE_READMODE_MESSAGE;
        if (!SetNamedPipeHandleState(pipeGuard.h, &mode, nullptr, nullptr)) {
            return fail(outErr, GetLastError());
        }

        seer::v2::detail::HandleGuard stopGuard{
            CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        seer::v2::detail::HandleGuard readGuard{
            CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        if (!stopGuard.h || !readGuard.h) {
            return fail(outErr, GetLastError());
        }

        auto stopFlag    = std::make_shared<std::atomic<bool>>(false);
        HANDLE rawPipe   = pipeGuard.h;
        HANDLE stopEvent = stopGuard.h;
        HANDLE readEvent = readGuard.h;
        {
            std::lock_guard<std::mutex> writeLock(m_writeMutex);
            m_pipe           = rawPipe;
            m_stopEvent      = stopEvent;
            m_readEvent      = readEvent;
            m_readerStopFlag = stopFlag;
            m_sessionId.store(sessionId);
            m_connectionGen.fetch_add(1);
            m_connected.store(true);
        }
        pipeGuard.h = INVALID_HANDLE_VALUE;
        stopGuard.h = nullptr;
        readGuard.h = nullptr;

        try {
            m_readerThread
                = std::thread(&AsyncPipeClient::readerLoop, this, rawPipe,
                              stopEvent, readEvent, stopFlag);
        }
        catch (...) {
            disconnectLocked();
            return fail(outErr, ERROR_OUTOFMEMORY);
        }
        return true;
    }

    void disconnect()
    {
        std::lock_guard<std::recursive_mutex> lifecycleLock(m_lifecycleMutex);
        disconnectLocked();
    }

    std::uint64_t allocateRequestId() noexcept
    {
        return m_nextId.fetch_add(1);
    }

    bool sendRequest(const std::string &method,
                     const std::string &paramsJson,
                     std::uint64_t *outId    = nullptr,
                     DWORD *outErr           = nullptr,
                     std::string *outReqJson = nullptr)
    {
        const std::uint64_t id = allocateRequestId();
        if (outId) {
            *outId = id;
        }
        return sendRequestWithId(id, method, paramsJson, outErr, outReqJson);
    }

    bool sendRequestWithId(std::uint64_t id,
                           const std::string &method,
                           const std::string &paramsJson,
                           DWORD *outErr           = nullptr,
                           std::string *outReqJson = nullptr)
    {
        const std::uint64_t gen = m_connectionGen.load();
        if (!m_connected.load() || gen == 0) {
            return fail(outErr, ERROR_PIPE_NOT_CONNECTED);
        }

        const std::string req = seer::v2::buildRequest(id, method, paramsJson);
        const std::string frame = req + "\n";
        if (frame.size() > seer::v2::kMaxFrameBytes) {
            return fail(outErr, ERROR_INVALID_PARAMETER);
        }
        if (outReqJson) {
            *outReqJson = req;
        }

        std::lock_guard<std::mutex> lock(m_writeMutex);
        if (!m_connected.load() || m_connectionGen.load() != gen
            || m_pipe == INVALID_HANDLE_VALUE || !m_stopEvent) {
            return fail(outErr, ERROR_PIPE_NOT_CONNECTED);
        }

        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ov.hEvent) {
            return fail(outErr, GetLastError());
        }
        seer::v2::detail::HandleGuard evGuard{ov.hEvent};

        DWORD written = 0;
        if (!WriteFile(m_pipe, frame.data(), static_cast<DWORD>(frame.size()),
                       &written, &ov)) {
            const DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                return fail(outErr, err);
            }
            HANDLE waits[2] = {m_stopEvent, ov.hEvent};
            const DWORD waitRes
                = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (waitRes != WAIT_OBJECT_0 + 1) {
                const DWORD waitErr = (waitRes == WAIT_FAILED)
                                          ? GetLastError()
                                          : ERROR_OPERATION_ABORTED;
                CancelIoEx(m_pipe, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(m_pipe, &ov, &dummy, TRUE);
                return fail(outErr, waitErr);
            }
            if (!GetOverlappedResult(m_pipe, &ov, &written, FALSE)) {
                return fail(outErr, GetLastError());
            }
        }
        return (written == frame.size()) ? true
                                         : fail(outErr, ERROR_WRITE_FAULT);
    }

private:
    static bool fail(DWORD *outErr, DWORD val)
    {
        if (outErr) {
            *outErr = val;
        }
        return false;
    }

    static bool isRpcResponseFrame(const std::string &json)
    {
        int depth      = 0;
        bool inString  = false;
        bool escaped   = false;
        const size_t n = json.size();
        for (size_t i = 0; i < n; ++i) {
            const char ch = json[i];
            if (inString) {
                escaped  = (!escaped && ch == '\\');
                inString = escaped || (ch != '"');
                continue;
            }
            if (ch == '"') {
                if (depth == 1) {
                    for (const char *k :
                         {"\"id\"", "\"result\"", "\"error\""}) {
                        const size_t klen = std::char_traits<char>::length(k);
                        if (i + klen <= n && json.compare(i, klen, k) == 0) {
                            size_t j = i + klen;
                            while (j < n
                                   && (json[j] == ' ' || json[j] == '\t'
                                       || json[j] == '\r' || json[j] == '\n')) {
                                ++j;
                            }
                            if (j < n && json[j] == ':') {
                                return true;
                            }
                        }
                    }
                }
                inString = true;
            }
            else if (ch == '{' || ch == '[') {
                ++depth;
            }
            else if (ch == '}' || ch == ']') {
                --depth;
            }
        }
        return false;
    }

    void disconnectLocked()
    {
        m_connected.store(false);
        if (m_readerStopFlag) {
            m_readerStopFlag->store(true);
            m_readerStopFlag.reset();
        }
        if (m_stopEvent) {
            SetEvent(m_stopEvent);
        }
        if (m_pipe != INVALID_HANDLE_VALUE) {
            CancelIoEx(m_pipe, nullptr);
        }
        if (m_readerThread.joinable()) {
            if (m_readerThread.get_id() == std::this_thread::get_id()) {
                m_readerThread.detach();
            }
            else {
                m_readerThread.join();
            }
        }
        {
            std::lock_guard<std::mutex> lock(m_writeMutex);
            if (m_pipe != INVALID_HANDLE_VALUE) {
                CloseHandle(m_pipe);
                m_pipe = INVALID_HANDLE_VALUE;
            }
            if (m_stopEvent) {
                CloseHandle(m_stopEvent);
                m_stopEvent = nullptr;
            }
        }
        if (m_readEvent) {
            CloseHandle(m_readEvent);
            m_readEvent = nullptr;
        }
    }

    void readerLoop(HANDLE pipe,
                    HANDLE stopEvent,
                    HANDLE readEvent,
                    std::shared_ptr<std::atomic<bool>> stopFlag)
    {
        std::vector<char> buf(seer::v2::kMaxFrameBytes);
        std::string frame;
        DWORD disconnectErr = ERROR_SUCCESS;

        for (;;) {
            if (stopFlag->load()
                || WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) {
                break;
            }

            ResetEvent(readEvent);
            OVERLAPPED ov{};
            ov.hEvent       = readEvent;
            DWORD readBytes = 0;
            BOOL ok   = ReadFile(pipe, buf.data(), seer::v2::kMaxFrameBytes,
                                 &readBytes, &ov);
            DWORD err = ok ? ERROR_SUCCESS : GetLastError();

            if (!ok && err == ERROR_IO_PENDING) {
                HANDLE waits[2] = {stopEvent, readEvent};
                const DWORD waitRes
                    = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (waitRes != WAIT_OBJECT_0 + 1) {
                    if (waitRes != WAIT_OBJECT_0) {
                        disconnectErr = (waitRes == WAIT_FAILED)
                                            ? GetLastError()
                                            : ERROR_OPERATION_ABORTED;
                    }
                    CancelIoEx(pipe, &ov);
                    DWORD dummy = 0;
                    GetOverlappedResult(pipe, &ov, &dummy, TRUE);
                    break;
                }
                ok  = GetOverlappedResult(pipe, &ov, &readBytes, FALSE);
                err = ok ? ERROR_SUCCESS : GetLastError();
            }

            if (readBytes > 0) {
                if (frame.size() + readBytes > seer::v2::kMaxFrameBytes) {
                    disconnectErr = ERROR_INSUFFICIENT_BUFFER;
                    break;
                }
                frame.append(buf.data(), readBytes);
            }

            if (ok) {
                while (!frame.empty()
                       && (frame.back() == '\n' || frame.back() == '\r')) {
                    frame.pop_back();
                }
                if (!frame.empty()) {
                    dispatchFrame(frame);
                }
                frame.clear();
                if (stopFlag->load()) {
                    break;
                }
                continue;
            }

            if (err == ERROR_MORE_DATA) {
                if (frame.size() >= seer::v2::kMaxFrameBytes) {
                    disconnectErr = ERROR_INSUFFICIENT_BUFFER;
                    break;
                }
                continue;
            }

            if (err == ERROR_OPERATION_ABORTED
                && WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) {
                break;
            }

            disconnectErr = err;
            break;
        }

        if (!stopFlag->load()
            && WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
            if (m_connected.exchange(false)) {
                DisconnectCallback cb;
                {
                    std::lock_guard<std::mutex> lock(m_cbMutex);
                    cb = m_onDisconnected;
                }
                if (cb) {
                    cb(disconnectErr);
                }
            }
        }
    }

    void dispatchFrame(const std::string &frame)
    {
        FrameCallback cb;
        {
            std::lock_guard<std::mutex> lock(m_cbMutex);
            cb = isRpcResponseFrame(frame) ? m_onResponse : m_onEvent;
        }
        if (cb) {
            cb(frame);
        }
    }

    HANDLE m_pipe      = INVALID_HANDLE_VALUE;
    HANDLE m_stopEvent = nullptr;
    HANDLE m_readEvent = nullptr;
    std::atomic<DWORD> m_sessionId{0};
    std::atomic<bool> m_connected{false};
    std::atomic<std::uint64_t> m_connectionGen{0};
    std::atomic<std::uint64_t> m_nextId{1};
    std::recursive_mutex m_lifecycleMutex;
    std::mutex m_writeMutex;
    std::mutex m_cbMutex;
    std::shared_ptr<std::atomic<bool>> m_readerStopFlag;
    std::thread m_readerThread;
    FrameCallback m_onResponse;
    FrameCallback m_onEvent;
    DisconnectCallback m_onDisconnected;
};

}  // namespace seer_example
