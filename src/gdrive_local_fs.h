// Small WinAPI helpers for local sources of Disk -> Drive transfers. Header-only and free of
// Salamander / Drive dependencies so the junction rules can be tested on real files
// (see test\test_transfer_logic.cpp).
#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "gdrive_transfer_logic.h"

namespace GDriveXfer
{

// Policy for a local path, looked at WITHOUT following reparse points.
// If the attributes cannot be read the item is treated as not deletable and not recursable.
inline LocalEntryPolicy GetLocalEntryPolicy(const std::wstring& path)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(path.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return {false, false, false, false};
    FindClose(h);
    return ClassifyLocalEntry((uint32_t)fd.dwFileAttributes, (uint32_t)fd.dwReserved0);
}

struct LocalChild
{
    std::wstring name;
    LocalEntryPolicy policy;
};

// Lists the children of a directory (without "." and ".."), classified by ClassifyLocalEntry.
// Returns false when the directory cannot be enumerated (an empty directory returns true).
inline bool EnumerateLocalDir(const std::wstring& dir, std::vector<LocalChild>& out)
{
    out.clear();
    std::wstring pattern = dir;
    if (!pattern.empty() && pattern.back() != L'\\') pattern += L"\\";
    pattern += L"*";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        out.push_back({fd.cFileName, ClassifyLocalEntry((uint32_t)fd.dwFileAttributes, (uint32_t)fd.dwReserved0)});
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return true;
}

// Deletes a local file (isDir=false) or an EMPTY directory (isDir=true; never recursive).
// Read-only is cleared only right before the delete and restored when the delete fails.
inline bool DeleteLocalSource(const std::wstring& path, bool isDir)
{
    DWORD orig = GetFileAttributesW(path.c_str());
    if (orig == INVALID_FILE_ATTRIBUTES) return false;
    if (orig & FILE_ATTRIBUTE_READONLY)
        SetFileAttributesW(path.c_str(), orig & ~FILE_ATTRIBUTE_READONLY);
    BOOL ok = isDir ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str());
    if (!ok)
    {
        DWORD err = GetLastError();
        if (orig & FILE_ATTRIBUTE_READONLY)
            SetFileAttributesW(path.c_str(), orig);
        SetLastError(err);
        return false;
    }
    return true;
}

} // namespace GDriveXfer
