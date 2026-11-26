#pragma once

#include <qt_windows.h>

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
// Requires UNICODE; paths exceeding MAX_PATH are silently truncated.
inline QString getDLLPath()
{
    MEMORY_BASIC_INFORMATION mbi = {};
    VirtualQuery((void *)getDLLPath, &mbi, sizeof(mbi));
    HMODULE hm = (HMODULE)mbi.AllocationBase;

    QString dir;
    TCHAR path[MAX_PATH] = {};
    if (hm && GetModuleFileName(hm, path, MAX_PATH)) {
        dir = QString::fromWCharArray(path);
        dir = QFileInfo(dir).absoluteDir().absolutePath();
    }
    else {
        qDebug() << Q_FUNC_INFO << GetLastError();
    }
    return dir;
}

}  // namespace seer
