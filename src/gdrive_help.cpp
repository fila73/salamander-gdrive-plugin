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
const UINT kHhCloseAll = 0x0012;

typedef HWND(WINAPI* FHtmlHelpW)(HWND, LPCWSTR, UINT, DWORD_PTR);

HMODULE s_hhctrl = NULL;
FHtmlHelpW s_htmlHelpW = NULL;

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
        if (helpID != 0 && s_htmlHelpW(owner, chm.c_str(), kHhHelpContext, (DWORD_PTR)helpID) != NULL)
            return;
        s_htmlHelpW(owner, chm.c_str(), kHhDisplayToc, 0);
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
    if (s_htmlHelpW != NULL)
        s_htmlHelpW(NULL, NULL, kHhCloseAll, 0);
    s_htmlHelpW = NULL;
    if (s_hhctrl != NULL)
    {
        FreeLibrary(s_hhctrl);
        s_hhctrl = NULL;
    }
}
