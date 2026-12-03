// SPDX-FileCopyrightText: 2026 fila73
// SPDX-License-Identifier: GPL-2.0-or-later

#include "precomp.h"
#include "gdrive.h"
#include "gdrive.rh2"
#include "gdrive_help.h"

// The host's OpenHtmlHelp() picks the folder from Salamander's own language file (its Czech .slt
// says HELPDIR "ENGLISH") and shows its own error box when the file is missing, so the plugin
// resolves and opens its CHM itself through HtmlHelpW from hhctrl.ocx (loaded on first use).

namespace
{
const wchar_t* kChmName = L"gdrive.chm";

// values from htmlhelp.h
const UINT kHhDisplayToc = 0x0001;
const UINT kHhHelpContext = 0x000F;

typedef HWND(WINAPI* FHtmlHelpW)(HWND, LPCWSTR, UINT, DWORD_PTR);

HMODULE s_hhctrl = NULL;
FHtmlHelpW s_htmlHelpW = NULL;
HWND s_helpWnd = NULL; // the help window this plugin opened (HTML Help reuses it for the same CHM)

std::wstring ModuleDir(HMODULE module)
{
    std::vector<wchar_t> buf(32768);
    DWORD len = GetModuleFileNameW(module, buf.data(), (DWORD)buf.size());
    if (len == 0 || len >= buf.size())
        return L"";
    std::wstring path(buf.data(), len);
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

// "czech" when the loaded language module is czech.slg, otherwise "english"
std::wstring HelpLanguage()
{
    if (HLanguage == NULL || HLanguage == DLLInstance)
        return L"english";
    std::vector<wchar_t> buf(32768);
    DWORD len = GetModuleFileNameW(HLanguage, buf.data(), (DWORD)buf.size());
    if (len == 0 || len >= buf.size())
        return L"english";
    const wchar_t* name = PathFindFileNameW(buf.data());
    return _wcsicmp(name, L"czech.slg") == 0 ? L"czech" : L"english";
}

bool FileExists(const std::wstring& path)
{
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string WideToUtf8(const std::wstring& w)
{
    if (w.empty())
        return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.length(), NULL, 0, NULL, NULL);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.length(), &s[0], n, NULL, NULL);
    return s;
}

bool LoadHtmlHelp()
{
    if (s_htmlHelpW != NULL)
        return true;
    if (s_hhctrl == NULL)
        s_hhctrl = LoadLibraryW(L"hhctrl.ocx");
    if (s_hhctrl != NULL)
        s_htmlHelpW = (FHtmlHelpW)GetProcAddress(s_hhctrl, "HtmlHelpW");
    return s_htmlHelpW != NULL;
}
} // namespace

void GDriveOpenHelp(HWND parent, unsigned int helpID)
{
    std::wstring lang = HelpLanguage();
    std::wstring pluginDir = ModuleDir(DLLInstance);
    std::wstring salDir = ModuleDir(NULL);

    std::vector<std::wstring> candidates;
    candidates.push_back(pluginDir + L"\\help\\" + lang + L"\\" + kChmName);
    if (lang != L"english")
        candidates.push_back(pluginDir + L"\\help\\english\\" + kChmName);
    if (!salDir.empty())
    {
        candidates.push_back(salDir + L"\\help\\" + lang + L"\\" + kChmName);
        if (lang != L"english")
            candidates.push_back(salDir + L"\\help\\english\\" + kChmName);
    }

    HWND owner = SalamanderGeneral != NULL ? SalamanderGeneral->GetMainWindowHWND() : NULL;
    if (owner == NULL)
        owner = parent;

    for (const std::wstring& chm : candidates)
    {
        if (!FileExists(chm))
            continue;
        if (!LoadHtmlHelp())
            break;
        // ">main": the plugin's own window type (own Contents/Index), not the process-wide
        // $global_ssdefault shared with salamand.chm and other plugins
        std::wstring target = chm + L">main";
        HWND hh = NULL;
        if (helpID != 0)
            hh = s_htmlHelpW(owner, target.c_str(), kHhHelpContext, (DWORD_PTR)helpID);
        if (hh == NULL)
            hh = s_htmlHelpW(owner, target.c_str(), kHhDisplayToc, 0);
        if (hh != NULL)
            s_helpWnd = hh;
        return;
    }

    // not found (or hhctrl.ocx missing): name the folder where the plugin expects its CHM
    std::string folder = WideToUtf8(pluginDir + L"\\help\\" + lang);
    char msg[4096];
    _snprintf_s(msg, _TRUNCATE, LoadStr(IDS_HELP_NOT_FOUND), "gdrive.chm", folder.c_str());
    SalamanderGeneral->SalMessageBox(parent != NULL ? parent : owner, msg, LoadStr(IDS_PLUGINNAME),
                                     MB_OK | MB_ICONINFORMATION);
}

void GDriveCloseHelp()
{
    // close only our own window: HH_CLOSE_ALL would also close Salamander's and other plugins' help
    if (s_helpWnd != NULL && IsWindow(s_helpWnd))
        SendMessageW(s_helpWnd, WM_CLOSE, 0, 0);
    if (s_helpWnd != NULL && IsWindow(s_helpWnd))
        return; // still open (e.g. another thread owns it): keep hhctrl.ocx loaded
    s_helpWnd = NULL;
    s_htmlHelpW = NULL;
    if (s_hhctrl != NULL)
    {
        FreeLibrary(s_hhctrl);
        s_hhctrl = NULL;
    }
}
