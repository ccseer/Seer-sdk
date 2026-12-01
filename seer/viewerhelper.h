#pragma once

#include <qt_windows.h>

#include <string>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QScreen>
#include <QSize>

namespace seer {
// Directory of the calling plugin DLL (without trailing separator; empty on failure).
// Use this instead of QCoreApplication::applicationDirPath() to locate plugin-adjacent assets.
// Must remain inline so VirtualQuery resolves the caller's own module image.
// Requires UNICODE; long paths are handled by growing the buffer until it fits.
inline QString getDLLPath()
{
    MEMORY_BASIC_INFORMATION mbi = {};
    VirtualQuery((void *)getDLLPath, &mbi, sizeof(mbi));
    HMODULE hm = (HMODULE)mbi.AllocationBase;

    QString dir;
    if (hm) {
        std::wstring path(MAX_PATH, L'\0');
        for (;;) {
            const DWORD len = GetModuleFileNameW(
                hm, path.data(), static_cast<DWORD>(path.size()));
            if (len == 0) {
                qDebug() << Q_FUNC_INFO << GetLastError();
                return dir;
            }
            if (len < path.size()) {
                path.resize(len);
                break;
            }
            path.resize(path.size() * 2);
        }
        dir = QFileInfo(QString::fromWCharArray(path.data(), static_cast<int>(path.size())))
                  .absoluteDir()
                  .absolutePath();
    }
    else {
        qDebug() << Q_FUNC_INFO << GetLastError();
    }
    return dir;
}

}  // namespace seer
