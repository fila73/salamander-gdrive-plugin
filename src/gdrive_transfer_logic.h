// Pure helpers for Drive <-> disk transfers (no Salamander / WinAPI dependency,
// so they can be unit tested standalone: see test\build_test_transfer_logic.bat).
#pragma once

#include <string>
#include <cwctype>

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
    if (up == L"CON" || up == L"PRN" || up == L"AUX" || up == L"NUL") return true;
    if (up.size() == 4 && (up.compare(0, 3, L"COM") == 0 || up.compare(0, 3, L"LPT") == 0) &&
        up[3] >= L'1' && up[3] <= L'9')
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

} // namespace GDriveXfer
