#pragma once

// Pure Win32 Filesystem Enumeration & Selection Model (Zero UI / HWND
// dependencies). Handles path normalization/canonicalization (drive, UNC,
// \\?\), directory/drive enumeration, sorting, size/time formatting, and active
// Tree/List selection state.

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace seer_example {

struct FileEntry {
    std::wstring name;
    std::wstring fullPath;
    std::wstring typeLabel;
    std::wstring sizeText;
    std::wstring modifiedText;
    bool isDir    = false;
    bool isParent = false;
};

inline bool ciLess(const std::wstring &a, const std::wstring &b)
{
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE)
           == CSTR_LESS_THAN;
}

inline bool isExistingDirectory(const std::wstring &path)
{
    if (path.empty()) {
        return false;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES
           && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

inline bool hasExtendedPrefix(const std::wstring &path)
{
    return path.size() >= 4 && path.compare(0, 4, L"\\\\?\\") == 0;
}

inline bool hasExtendedUncPrefix(const std::wstring &path)
{
    return path.size() >= 8 && hasExtendedPrefix(path)
           && CompareStringOrdinal(path.data() + 4, 4, L"UNC\\", 4, TRUE)
                  == CSTR_EQUAL;
}

inline bool isUncPath(const std::wstring &path)
{
    if (hasExtendedPrefix(path)) {
        return hasExtendedUncPrefix(path);
    }
    return path.size() >= 2 && (path[0] == L'\\' || path[0] == L'/')
           && (path[1] == L'\\' || path[1] == L'/');
}

inline std::wstring normalizeDirPath(std::wstring path)
{
    std::replace(path.begin(), path.end(), L'/', L'\\');
    const bool extUnc = hasExtendedUncPrefix(path);
    const bool extDrv = hasExtendedPrefix(path) && !extUnc && path.size() >= 6
                        && path[5] == L':';
    const bool unc    = isUncPath(path);
    while (!path.empty() && path.back() == L'\\') {
        if ((extDrv && path.size() == 7)
            || (!extDrv && !unc && path.size() == 3 && path[1] == L':')
            || (unc && !extUnc && path.size() <= 2)
            || (extUnc && path.size() <= 8)) {
            break;
        }
        path.pop_back();
    }
    if ((path.size() == 2 && path[1] == L':') || (extDrv && path.size() == 6)) {
        path.push_back(L'\\');
    }
    return path;
}

inline std::wstring canonicalizePath(const std::wstring &path)
{
    if (path.empty()) {
        return {};
    }
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return normalizeDirPath(path);
    }
    std::wstring buf(static_cast<size_t>(needed), L'\0');
    const DWORD len
        = GetFullPathNameW(path.c_str(), needed, buf.data(), nullptr);
    if (len == 0 || len >= needed) {
        return normalizeDirPath(path);
    }
    buf.resize(static_cast<size_t>(len));
    return normalizeDirPath(std::move(buf));
}

inline std::wstring joinPath(const std::wstring &dir, const std::wstring &child)
{
    if (dir.empty()) {
        return child;
    }
    return (dir.back() == L'\\' || dir.back() == L'/') ? (dir + child)
                                                       : (dir + L"\\" + child);
}

inline std::wstring parentDir(const std::wstring &dir)
{
    const std::wstring norm = normalizeDirPath(dir);
    if (norm.empty()) {
        return {};
    }
    if (isUncPath(norm)) {
        const size_t start     = hasExtendedUncPrefix(norm) ? 8 : 2;
        const size_t serverEnd = norm.find(L'\\', start);
        const size_t shareEnd  = (serverEnd == std::wstring::npos)
                                     ? std::wstring::npos
                                     : norm.find(L'\\', serverEnd + 1);
        const size_t lastSep   = norm.find_last_of(L'\\');
        return (shareEnd == std::wstring::npos || lastSep <= serverEnd)
                   ? std::wstring{}
                   : norm.substr(0, lastSep);
    }
    if (hasExtendedPrefix(norm) && norm.size() >= 7 && norm[5] == L':') {
        if (norm.size() <= 7) {
            return {};
        }
        const size_t pos = norm.find_last_of(L'\\');
        return (pos == std::wstring::npos || pos < 6)
                   ? std::wstring{}
                   : norm.substr(0, pos == 6 ? 7 : pos);
    }
    if (norm.size() <= 3 && norm.size() >= 2 && norm[1] == L':') {
        return {};
    }
    const size_t pos = norm.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return {};
    }
    return (pos == 2 && norm[1] == L':') ? norm.substr(0, 3)
                                         : norm.substr(0, pos);
}

template <typename Fn>
inline void forEachDirectoryEntry(const std::wstring &dir, Fn &&visitor)
{
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(joinPath(dir, L"*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (wcscmp(fd.cFileName, L".") != 0
            && wcscmp(fd.cFileName, L"..") != 0) {
            if (!visitor(fd)) {
                break;
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

inline bool hasSubdirectories(const std::wstring &dir)
{
    bool found = false;
    forEachDirectoryEntry(dir, [&](const WIN32_FIND_DATAW &fd) {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            found = true;
            return false;
        }
        return true;
    });
    return found;
}

inline std::vector<std::wstring> listSubdirectories(const std::wstring &dir)
{
    std::vector<std::wstring> subdirs;
    forEachDirectoryEntry(dir, [&](const WIN32_FIND_DATAW &fd) {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            subdirs.emplace_back(fd.cFileName);
        }
        return true;
    });
    std::sort(subdirs.begin(), subdirs.end(), ciLess);
    return subdirs;
}

inline std::vector<std::wstring> listLogicalDrives()
{
    std::vector<std::wstring> out;
    wchar_t drives[512]{};
    if (GetLogicalDriveStringsW(511, drives) == 0) {
        return out;
    }
    for (const wchar_t *p = drives; *p;) {
        std::wstring d(p);
        p += d.size() + 1;
        out.push_back(std::move(d));
    }
    return out;
}

inline std::wstring formatSize(ULONGLONG bytes)
{
    if (bytes < 1024) {
        return std::to_wstring(bytes) + L" B";
    }
    const ULONGLONG kb = (bytes + 512) / 1024;
    if (kb < 1024) {
        return std::to_wstring(kb) + L" KB";
    }
    const ULONGLONG mb = (bytes + 512 * 1024) / (1024ULL * 1024ULL);
    if (mb < 1024) {
        return std::to_wstring(mb) + L" MB";
    }
    wchar_t buf[64]{};
    std::swprintf(buf, 64, L"%.2f GB",
                  static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

inline std::wstring formatFileTime(const FILETIME &ft)
{
    SYSTEMTIME utcSt{};
    SYSTEMTIME localSt{};
    if (!FileTimeToSystemTime(&ft, &utcSt)) {
        return {};
    }
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &utcSt, &localSt)) {
        FILETIME localFt{};
        if (!FileTimeToLocalFileTime(&ft, &localFt)
            || !FileTimeToSystemTime(&localFt, &localSt)) {
            return {};
        }
    }
    wchar_t buf[64]{};
    std::swprintf(buf, 64, L"%04u-%02u-%02u %02u:%02u", localSt.wYear,
                  localSt.wMonth, localSt.wDay, localSt.wHour, localSt.wMinute);
    return buf;
}

inline std::vector<FileEntry> listDirectoryEntries(const std::wstring &dirPath)
{
    const std::wstring norm = normalizeDirPath(dirPath);
    std::vector<FileEntry> result;
    const std::wstring up = parentDir(norm);
    if (!up.empty()) {
        result.push_back({L"..", up, L"Parent", L"", L"", true, true});
    }

    std::vector<FileEntry> dirs;
    std::vector<FileEntry> files;
    forEachDirectoryEntry(norm, [&](const WIN32_FIND_DATAW &fd) {
        const bool isDir
            = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        FileEntry entry{
            fd.cFileName,
            joinPath(norm, fd.cFileName),
            isDir ? L"Folder" : L"File",
            isDir ? std::wstring{}
                  : formatSize((static_cast<ULONGLONG>(fd.nFileSizeHigh) << 32)
                               | fd.nFileSizeLow),
            formatFileTime(fd.ftLastWriteTime),
            isDir,
            false,
        };
        (isDir ? dirs : files).push_back(std::move(entry));
        return true;
    });

    auto byName = [](const FileEntry &a, const FileEntry &b) {
        return ciLess(a.name, b.name);
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    result.reserve(result.size() + dirs.size() + files.size());
    std::move(dirs.begin(), dirs.end(), std::back_inserter(result));
    std::move(files.begin(), files.end(), std::back_inserter(result));
    return result;
}

inline std::wstring resolveInitialDirectory(const std::wstring &candidate)
{
    auto pickFallback = []() -> std::wstring {
        const DWORD needed = GetCurrentDirectoryW(0, nullptr);
        if (needed > 0) {
            std::wstring cwd(static_cast<size_t>(needed), L'\0');
            const DWORD len = GetCurrentDirectoryW(needed, cwd.data());
            if (len > 0 && len < needed) {
                cwd.resize(static_cast<size_t>(len));
                cwd = canonicalizePath(cwd);
                if (isExistingDirectory(cwd)) {
                    return cwd;
                }
            }
        }
        for (const auto &drive : listLogicalDrives()) {
            if (isExistingDirectory(drive)) {
                return normalizeDirPath(drive);
            }
        }
        return L"C:\\";
    };

    std::wstring root
        = candidate.empty() ? std::wstring{} : canonicalizePath(candidate);
    DWORD attrs = root.empty() ? INVALID_FILE_ATTRIBUTES
                               : GetFileAttributesW(root.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return pickFallback();
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        root = parentDir(root);
        if (!isExistingDirectory(root)) {
            return pickFallback();
        }
    }
    return normalizeDirPath(root);
}

class FileBrowserModel {
public:
    bool loadDirectory(const std::wstring &dirPath)
    {
        const std::wstring norm = canonicalizePath(dirPath);
        if (!isExistingDirectory(norm)) {
            return false;
        }
        m_currentDir     = norm;
        m_entries        = listDirectoryEntries(norm);
        const int defIdx = defaultSelectedListIndex();
        m_selectedPath   = (defIdx >= 0)
                               ? m_entries[static_cast<size_t>(defIdx)].fullPath
                               : norm;
        return true;
    }

    void selectListIndex(int idx)
    {
        if (idx >= 0 && static_cast<size_t>(idx) < m_entries.size()) {
            const FileEntry &e = m_entries[static_cast<size_t>(idx)];
            m_selectedPath     = e.isParent ? m_currentDir : e.fullPath;
        }
        else {
            m_selectedPath = m_currentDir;
        }
    }

    void selectDirectoryPath(const std::wstring &dirPath)
    {
        const std::wstring norm = canonicalizePath(dirPath);
        m_selectedPath          = norm.empty() ? m_currentDir : norm;
    }

    int defaultSelectedListIndex() const
    {
        if (m_entries.empty()) {
            return -1;
        }
        return m_entries[0].isParent ? (m_entries.size() > 1 ? 1 : -1) : 0;
    }

    const std::wstring &currentDir() const noexcept
    {
        return m_currentDir;
    }
    const std::wstring &selectedPath() const noexcept
    {
        return m_selectedPath;
    }
    const std::wstring &effectivePath() const noexcept
    {
        return m_selectedPath.empty() ? m_currentDir : m_selectedPath;
    }
    const std::vector<FileEntry> &entries() const noexcept
    {
        return m_entries;
    }

private:
    std::wstring m_currentDir;
    std::wstring m_selectedPath;
    std::vector<FileEntry> m_entries;
};

}  // namespace seer_example
