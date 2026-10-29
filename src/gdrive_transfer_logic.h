// Pure helpers for Drive <-> disk transfers (no Salamander / WinAPI dependency,
// so they can be unit tested standalone: see test\build_test_transfer_logic.bat).
#pragma once

#include <windows.h>
#include <string>
#include <cwctype>
#include <cstdint>
#include <set>

namespace GDriveXfer
{

// Outcome of one transfer step. Skipped (user chose Skip, or the item was refused)
// must never be treated as transferred: the source must be kept.
enum class XferResult
{
    Done,
    Skipped,
    Failed
};

// Aggregates results of the children of a folder.
struct TreeOutcome
{
    bool anyFailed = false;
    bool anySkipped = false;

    void Add(XferResult r)
    {
        if (r == XferResult::Failed) anyFailed = true;
        else if (r == XferResult::Skipped) anySkipped = true;
    }

    // Folder result: Failed beats Skipped beats Done.
    XferResult Result() const
    {
        if (anyFailed) return XferResult::Failed;
        if (anySkipped) return XferResult::Skipped;
        return XferResult::Done;
    }

    // Source folder (local dir for upload / remote folder for download) may be
    // removed only when every child was transferred completely.
    bool ShouldRemoveSourceFolder() const { return !anyFailed && !anySkipped; }
};

// Whether a (Move) source item may be deleted after the step.
inline bool ShouldDeleteSource(XferResult r) { return r == XferResult::Done; }

inline bool IsReservedDeviceName(const std::wstring& name)
{
    // base name = part before the first dot, trailing spaces ignored
    size_t dot = name.find(L'.');
    std::wstring base = name.substr(0, dot);
    while (!base.empty() && base.back() == L' ') base.pop_back();
    if (base.empty()) return false;
    std::wstring up;
    for (wchar_t c : base) up += (wchar_t)towupper(c);
    if (up == L"CON" || up == L"PRN" || up == L"AUX" || up == L"NUL" ||
        up == L"CONIN$" || up == L"CONOUT$")
        return true;
    // COM1-9 / LPT1-9 plus the superscript digits U+00B9, U+00B2, U+00B3 (also reserved by Windows)
    if (up.size() == 4 && (up.compare(0, 3, L"COM") == 0 || up.compare(0, 3, L"LPT") == 0) &&
        ((up[3] >= L'1' && up[3] <= L'9') || up[3] == 0x00B9 || up[3] == 0x00B2 || up[3] == 0x00B3))
        return true;
    return false;
}

// True when the name can be used verbatim as ONE local path component.
inline bool IsSafeLocalComponent(const std::wstring& name)
{
    if (name.empty() || name == L"." || name == L"..") return false;
    for (wchar_t c : name)
    {
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' ||
            c == L'"' || c == L'<' || c == L'>' || c == L'|' || c < 32)
            return false;
    }
    if (name.back() == L' ' || name.back() == L'.') return false;
    if (IsReservedDeviceName(name)) return false;
    return true;
}

// Sanitizes a name into a safe single component (used when the option is on).
inline std::wstring SanitizeLocalComponent(const std::wstring& name, wchar_t repl)
{
    std::wstring r = name;
    for (wchar_t& c : r)
    {
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' ||
            c == L'"' || c == L'<' || c == L'>' || c == L'|' || c < 32)
            c = repl;
    }
    while (!r.empty() && (r.back() == L' ' || r.back() == L'.')) r.pop_back();
    if (r.empty()) r = L"_";
    if (IsReservedDeviceName(r)) r.insert(r.begin(), repl);
    return r;
}

// Produces the local component for a remote name. With sanitizing on it always
// succeeds; with it off, unsafe names are refused (returns false, out untouched).
inline bool ResolveLocalComponent(const std::wstring& remoteName, bool sanitizeOn, wchar_t repl, std::wstring& out)
{
    if (sanitizeOn)
    {
        if (repl == 0 || repl == L'\\' || repl == L'/' || repl == L':' || repl == L'*' || repl == L'?' ||
            repl == L'"' || repl == L'<' || repl == L'>' || repl == L'|' || repl < 32 ||
            repl == L' ' || repl == L'.')
            repl = L'_';
        out = SanitizeLocalComponent(remoteName, repl);
        return true;
    }
    if (!IsSafeLocalComponent(remoteName)) return false;
    out = remoteName;
    return true;
}

// ---- Name / path length limits (the plugin uses plain MAX_PATH paths, no \?\ prefix)
inline bool IsNameTooLong(const std::wstring& component) { return component.size() > 255; }

// reserve = extra characters that will be appended later (e.g. ".gdpart" temp suffix).
// A file path must stay below MAX_PATH (260 incl. NUL); a directory must leave room for 8.3 file names.
inline bool IsLocalPathTooLong(const std::wstring& path, size_t reserve = 0, bool isDir = false)
{
    size_t limit = isDir ? 247 : 259;
    return path.size() + reserve > limit;
}

// ---- Unique download temp file: <target>.<8 hex digits>.gdpart (created with CREATE_NEW, never an existing file)
constexpr size_t kTempSuffixReserve = 1 + 8 + 7; // "." + 8 hex digits + ".gdpart"

inline std::wstring MakeTempPartPath(const std::wstring& target, uint32_t nonce)
{
    static const wchar_t* hex = L"0123456789abcdef";
    std::wstring r = target + L".";
    for (int shift = 28; shift >= 0; shift -= 4)
        r += hex[(nonce >> shift) & 0xF];
    r += L".gdpart";
    return r;
}

// ---- Verification of transfers before a Move deletes its source
// Upload: the server must have returned an id and the stored size must equal the local size.
inline bool IsUploadVerified(const std::string& remoteId, int64_t remoteSize, int64_t localSize)
{
    return !remoteId.empty() && remoteSize == localSize;
}

// Download of a binary item: when the expected size is known (>= 0) the received bytes must match.
inline bool IsDownloadSizeOk(int64_t expectedSize, int64_t receivedBytes)
{
    return expectedSize < 0 || expectedSize == receivedBytes;
}

// Google-native items (Docs, Sheets, ...) are exported lossy: a Move must never trash the original.
inline bool IsGoogleNativeMime(const std::string& mimeType)
{
    return mimeType.compare(0, 28, "application/vnd.google-apps.") == 0;
}

// Multipart upload sends the whole body with a 32-bit Content-Length.
inline bool FitsMultipartUpload(int64_t totalBodyLength)
{
    return totalBodyLength >= 0 && totalBodyLength <= 0xFFFFFFFFLL;
}

// ---- Name collisions within one download operation
// Normalizes a local path for comparison: case-insensitive, slash == backslash, no trailing separators.
inline std::wstring NormalizeLocalPathForCompare(const std::wstring& path)
{
    std::wstring r = path;
    for (wchar_t& c : r)
        if (c == L'/') c = L'\\';
    // NTFS-like folding: invariant-locale uppercase (C/c with caron, E/e acute, Cyrillic equal; sharp s != ss).
    // Fallback if LCMapStringEx fails: towupper, so at least ASCII clashes are still detected.
    if (!r.empty())
    {
        for (wchar_t& c : r)
            c = (wchar_t)towupper(c);
        int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, r.c_str(), (int)r.size(), NULL, 0,
                              NULL, NULL, 0);
        if (n > 0)
        {
            std::wstring u((size_t)n, L'\0');
            n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, r.c_str(), (int)r.size(), &u[0], n,
                              NULL, NULL, 0);
            if (n > 0)
            {
                u.resize((size_t)n);
                r = u;
            }
        }
    }
    while (r.size() > 1 && r.back() == L'\\') r.pop_back();
    return r;
}

// Local paths written by one operation. TryAdd returns false when the path was already used
// (the later item must then be skipped, never overwrite).
class WrittenPathSet
{
public:
    bool Contains(const std::wstring& path) const { return m_set.count(NormalizeLocalPathForCompare(path)) != 0; }
    bool TryAdd(const std::wstring& path) { return m_set.insert(NormalizeLocalPathForCompare(path)).second; }
    void Clear() { m_set.clear(); }

private:
    std::set<std::wstring> m_set;
};

// ---- Local source classification for Disk -> Drive (Move must not follow / delete reparse points)
constexpr uint32_t kAttrDirectory = 0x00000010;    // FILE_ATTRIBUTE_DIRECTORY
constexpr uint32_t kAttrReparsePoint = 0x00000400; // FILE_ATTRIBUTE_REPARSE_POINT

struct LocalEntryPolicy
{
    bool recurse;       // descend into the directory
    bool upload;        // upload (the content of) the item
    bool mayDelete;     // Move may delete the local item after it was transferred
    bool reportSkipped; // tell the user the item was skipped / not deleted
};

constexpr uint32_t kReparseTagNameSurrogate = 0x20000000; // IsReparseTagNameSurrogate bit

// A reparse point is a real link (junction, symlink, ...) only when its tag is a name surrogate.
// Cloud-files placeholders (OneDrive, tag 0x9000xxxx) are ordinary files/folders for us.
// reparseTag 0 = unknown / unreadable -> treated as a link (safe).
inline bool IsLinkReparseTag(uint32_t reparseTag)
{
    return reparseTag == 0 || (reparseTag & kReparseTagNameSurrogate) != 0;
}

inline LocalEntryPolicy ClassifyLocalEntry(uint32_t attrs, uint32_t reparseTag = 0)
{
    bool dir = (attrs & kAttrDirectory) != 0;
    bool reparse = (attrs & kAttrReparsePoint) != 0 && IsLinkReparseTag(reparseTag);
    if (dir && reparse) return {false, false, false, true}; // junction / symlinked dir: never followed
    if (dir) return {true, false, true, false};
    if (reparse) return {false, true, false, true};         // link / reparse point file: content uploaded, item kept
    return {false, true, true, false};
}

} // namespace GDriveXfer
