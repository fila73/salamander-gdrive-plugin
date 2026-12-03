// SPDX-FileCopyrightText: 2026 fila73
// SPDX-FileContributor: Inspired by Red Salamander
// SPDX-License-Identifier: GPL-2.0-or-later

#include "precomp.h"
#include <queue>
#include "dialogs.h"
#include "gdrive_auth.h"
#include "gdrive.h"
#include "gdrive_api.h"
#include "gdrive_cache.h"
#include "gdrive_log.h"

CCommonDialog::CCommonDialog(HINSTANCE hInstance, int resID, HWND hParent, CObjectOrigin origin)
    : CDialog(hInstance, resID, hParent, origin)
{
}

CCommonDialog::CCommonDialog(HINSTANCE hInstance, int resID, int helpID, HWND hParent, CObjectOrigin origin)
    : CDialog(hInstance, resID, helpID, hParent, origin)
{
}

INT_PTR CCommonDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (GDriveDarkMode::HandleDialogColors(uMsg, wParam, lParam, &colorResult))
    {
        return colorResult;
    }

    if (uMsg == WM_INITDIALOG)
    {
        GDriveDarkMode::ApplyWindowTheme(HWindow);
        if (Parent != NULL)
        {
            SalamanderGeneral->MultiMonCenterWindow(HWindow, Parent, TRUE);
        }
    }
    return CDialog::DialogProc(uMsg, wParam, lParam);
}

void CCommonDialog::NotifDlgJustCreated()
{
    SalamanderGUI->ArrangeHorizontalLines(HWindow);
}

void CCommonPropSheetPage::NotifDlgJustCreated()
{
    SalamanderGUI->ArrangeHorizontalLines(HWindow);
}

INT_PTR CCommonPropSheetPage::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (GDriveDarkMode::HandleDialogColors(uMsg, wParam, lParam, &colorResult))
    {
        return colorResult;
    }

    if (uMsg == WM_INITDIALOG)
    {
        GDriveDarkMode::ApplyWindowTheme(HWindow);
    }
    return CPropSheetPage::DialogProc(uMsg, wParam, lParam);
}

//
// CConfigPageAccounts
//

CConfigPageAccounts::CConfigPageAccounts()
    : CCommonPropSheetPage(LoadStr(IDS_CFG_PAGE_ACCOUNTS), HLanguage, IDD_CFGPAGEACCOUNTS, IDD_CFGPAGEACCOUNTS, PSP_HASHELP, NULL)
{
}

void CConfigPageAccounts::RefreshAccountsList()
{
    HWND hCombo = GetDlgItem(HWindow, IDC_CFG_ACCOUNTS_COMBO);
    if (!hCombo) return;

    SendMessage(hCombo, CB_RESETCONTENT, 0, 0);

    auto accounts = GDriveAuth::AuthManager::GetInstance().GetAccounts();
    int activeIndex = -1;

    for (size_t i = 0; i < accounts.size(); ++i)
    {
        std::string display = accounts[i].email;
        if (!accounts[i].displayName.empty() && accounts[i].displayName != accounts[i].email)
        {
            display += " (" + accounts[i].displayName + ")";
        }
        if (accounts[i].isActive)
        {
            display += " [Active]";
            activeIndex = (int)i;
        }

        int idx = (int)SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)display.c_str());
        SendMessage(hCombo, CB_SETITEMDATA, idx, (LPARAM)i);
    }

    if (accounts.empty())
    {
        SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_NOT_LOGGED_IN));
        SendMessage(hCombo, CB_SETCURSEL, 0, 0);
        EnableWindow(GetDlgItem(HWindow, IDC_CFG_ACCOUNT_SWITCH_BTN), FALSE);
        EnableWindow(GetDlgItem(HWindow, IDC_CFG_ACCOUNT_REMOVE_BTN), FALSE);
    }
    else
    {
        SendMessage(hCombo, CB_SETCURSEL, activeIndex >= 0 ? activeIndex : 0, 0);
        EnableWindow(GetDlgItem(HWindow, IDC_CFG_ACCOUNT_SWITCH_BTN), TRUE);
        EnableWindow(GetDlgItem(HWindow, IDC_CFG_ACCOUNT_REMOVE_BTN), TRUE);
    }
}

void CConfigPageAccounts::Transfer(CTransferInfo& ti)
{
    char szClientId[512] = {0};
    char szClientSecret[512] = {0};
    if (ti.Type == ttDataToWindow)
    {
        std::string id = GDriveAuth::AuthManager::GetInstance().GetClientId();
        strncpy(szClientId, id.c_str(), sizeof(szClientId) - 1);
        std::string sec = GDriveAuth::AuthManager::GetInstance().GetClientSecret();
        strncpy(szClientSecret, sec.c_str(), sizeof(szClientSecret) - 1);
    }

    ti.EditLine(IDC_CFG_CLIENTID, szClientId, sizeof(szClientId));
    ti.EditLine(IDC_CFG_CLIENTSECRET, szClientSecret, sizeof(szClientSecret));

    if (ti.Type == ttDataFromWindow)
    {
        GDriveAuth::AuthManager::GetInstance().SetClientId(szClientId);
        GDriveAuth::AuthManager::GetInstance().SetClientSecret(szClientSecret);
    }
}

INT_PTR CConfigPageAccounts::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_INITDIALOG)
    {
        RefreshAccountsList();
    }
    else if (uMsg == WM_COMMAND)
    {
        WORD ctrlId = LOWORD(wParam);
        WORD notifyCode = HIWORD(wParam);

        if (ctrlId == IDC_CFG_ACCOUNT_ADD_BTN && notifyCode == BN_CLICKED)
        {
            char szClientId[512] = {0};
            char szClientSecret[512] = {0};
            GetDlgItemTextA(HWindow, IDC_CFG_CLIENTID, szClientId, sizeof(szClientId));
            GetDlgItemTextA(HWindow, IDC_CFG_CLIENTSECRET, szClientSecret, sizeof(szClientSecret));
            GDriveAuth::AuthManager::GetInstance().SetClientId(szClientId);
            GDriveAuth::AuthManager::GetInstance().SetClientSecret(szClientSecret);

            std::string err;
            if (GDriveAuth::AuthManager::GetInstance().AddAccount(HWindow, &err))
            {
                SalamanderGeneral->SalMessageBox(HWindow, LoadStr(IDS_STATUS_AUTH_SUCCESS), LoadStr(IDS_PLUGINNAME), MB_OK | MB_ICONINFORMATION);
            }
            else
            {
                SalamanderGeneral->SalMessageBox(HWindow, err.c_str(), LoadStr(IDS_PLUGINNAME), MB_OK | MB_ICONERROR);
            }
            RefreshAccountsList();
            return TRUE;
        }
        else if (ctrlId == IDC_CFG_ACCOUNT_SAVE_BTN && notifyCode == BN_CLICKED)
        {
            HWND hCombo = GetDlgItem(HWindow, IDC_CFG_ACCOUNTS_COMBO);
            int curSel = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            auto accounts = GDriveAuth::AuthManager::GetInstance().GetAccounts();
            std::string email = "";
            if (curSel >= 0 && curSel < (int)accounts.size())
            {
                email = accounts[curSel].email;
            }

            char szClientId[512] = {0};
            char szClientSecret[512] = {0};
            GetDlgItemTextA(HWindow, IDC_CFG_CLIENTID, szClientId, sizeof(szClientId));
            GetDlgItemTextA(HWindow, IDC_CFG_CLIENTSECRET, szClientSecret, sizeof(szClientSecret));

            GDriveAuth::AuthManager::GetInstance().SaveAccountKeys(email, szClientId, szClientSecret);
            SalamanderGeneral->SalMessageBox(HWindow, LoadStr(IDS_KEYS_SAVED), LoadStr(IDS_PLUGINNAME), MB_OK | MB_ICONINFORMATION);
            RefreshAccountsList();
            return TRUE;
        }
        else if (ctrlId == IDC_CFG_ACCOUNTS_COMBO && notifyCode == CBN_SELCHANGE)
        {
            HWND hCombo = GetDlgItem(HWindow, IDC_CFG_ACCOUNTS_COMBO);
            int curSel = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            auto accounts = GDriveAuth::AuthManager::GetInstance().GetAccounts();
            if (curSel >= 0 && curSel < (int)accounts.size())
            {
                std::string cId = accounts[curSel].clientId.empty() ? GDriveAuth::AuthManager::GetInstance().GetClientId() : accounts[curSel].clientId;
                std::string cSec = accounts[curSel].clientSecret.empty() ? GDriveAuth::AuthManager::GetInstance().GetClientSecret() : accounts[curSel].clientSecret;
                SetDlgItemTextA(HWindow, IDC_CFG_CLIENTID, cId.c_str());
                SetDlgItemTextA(HWindow, IDC_CFG_CLIENTSECRET, cSec.c_str());
            }
            return TRUE;
        }
        else if (ctrlId == IDC_CFG_ACCOUNT_SWITCH_BTN && notifyCode == BN_CLICKED)
        {
            HWND hCombo = GetDlgItem(HWindow, IDC_CFG_ACCOUNTS_COMBO);
            int curSel = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            auto accounts = GDriveAuth::AuthManager::GetInstance().GetAccounts();
            if (curSel >= 0 && curSel < (int)accounts.size())
            {
                GDriveAuth::AuthManager::GetInstance().SwitchAccount(accounts[curSel].email);
                SetDlgItemTextA(HWindow, IDC_CFG_CLIENTID, GDriveAuth::AuthManager::GetInstance().GetClientId().c_str());
                SetDlgItemTextA(HWindow, IDC_CFG_CLIENTSECRET, GDriveAuth::AuthManager::GetInstance().GetClientSecret().c_str());
                RefreshAccountsList();
            }
            return TRUE;
        }
        else if (ctrlId == IDC_CFG_ACCOUNT_REMOVE_BTN && notifyCode == BN_CLICKED)
        {
            HWND hCombo = GetDlgItem(HWindow, IDC_CFG_ACCOUNTS_COMBO);
            int curSel = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            auto accounts = GDriveAuth::AuthManager::GetInstance().GetAccounts();
            if (curSel >= 0 && curSel < (int)accounts.size())
            {
                char msg[512] = {0};
                snprintf(msg, sizeof(msg), LoadStr(IDS_CONFIRM_REMOVE_ACCOUNT), accounts[curSel].email.c_str());
                if (SalamanderGeneral->SalMessageBox(HWindow, msg, LoadStr(IDS_PLUGINNAME), MB_YESNO | MB_ICONQUESTION) == IDYES)
                {
                    GDriveAuth::AuthManager::GetInstance().RemoveAccount(accounts[curSel].email);
                    SetDlgItemTextA(HWindow, IDC_CFG_CLIENTID, GDriveAuth::AuthManager::GetInstance().GetClientId().c_str());
                    SetDlgItemTextA(HWindow, IDC_CFG_CLIENTSECRET, GDriveAuth::AuthManager::GetInstance().GetClientSecret().c_str());
                    RefreshAccountsList();
                }
            }
            return TRUE;
        }
    }

    return CCommonPropSheetPage::DialogProc(uMsg, wParam, lParam);
}

//
// CConfigPageDisplay
//

CConfigPageDisplay::CConfigPageDisplay()
    : CCommonPropSheetPage(LoadStr(IDS_CFG_PAGE_DISPLAY), HLanguage, IDD_CFGPAGEDISPLAY, IDD_CFGPAGEDISPLAY, PSP_HASHELP, NULL)
{
}

void CConfigPageDisplay::Transfer(CTransferInfo& ti)
{
    int useShared = CfgIncludeSharedDrives ? 1 : 0;
    ti.CheckBox(IDC_CFG_USE_SHARED_DRIVES, useShared);

    int ownerFallback = CfgOwnerFallbackToModifier ? 1 : 0;
    ti.CheckBox(IDC_CFG_OWNER_FALLBACK, ownerFallback);

    int sanitize = CfgSanitizeInvalidChars ? 1 : 0;
    ti.CheckBox(IDC_CFG_SANITIZE_INVALID_CHARS, sanitize);

    char szSanitizeChar[8] = { CfgSanitizeChar, '\0' };
    ti.EditLine(IDC_CFG_SANITIZE_CHAR, szSanitizeChar, sizeof(szSanitizeChar));

    if (ti.Type == ttDataFromWindow)
    {
        CfgIncludeSharedDrives = (useShared != 0);
        CfgOwnerFallbackToModifier = (ownerFallback != 0);
        CfgSanitizeInvalidChars = (sanitize != 0);
        if (szSanitizeChar[0]) CfgSanitizeChar = szSanitizeChar[0];
    }
}

INT_PTR CConfigPageDisplay::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return CCommonPropSheetPage::DialogProc(uMsg, wParam, lParam);
}

//
// CConfigPageCache
//

CConfigPageCache::CConfigPageCache()
    : CCommonPropSheetPage(LoadStr(IDS_CFG_PAGE_CACHE), HLanguage, IDD_CFGPAGECACHE, IDD_CFGPAGECACHE, PSP_HASHELP, NULL)
{
}

void CConfigPageCache::UpdateCacheStatus()
{
    std::string acc = GDriveCache::CacheManager::GetInstance().GetCurrentAccount();
    char buf[256] = {0};
    if (!acc.empty())
    {
        snprintf(buf, sizeof(buf), LoadStr(IDS_CFG_CACHE_ACTIVE_FMT), acc.c_str());
    }
    else
    {
        snprintf(buf, sizeof(buf), "%s", LoadStr(IDS_CFG_CACHE_NO_ACTIVE));
    }
    SetDlgItemTextA(HWindow, IDC_CFG_CACHE_STATUS, buf);
}

void CConfigPageCache::Transfer(CTransferInfo& ti)
{
    int enabled = GDriveCache::CacheManager::GetInstance().IsEnabled() ? 1 : 0;
    ti.CheckBox(IDC_CFG_CACHE_ENABLED, enabled);

    int smartCtrlR = GDriveCache::CacheManager::GetInstance().IsSmartCtrlR() ? 1 : 0;
    ti.CheckBox(IDC_CFG_SMART_CTRL_R, smartCtrlR);

    int debugLogging = GDriveLog::IsFileLoggingEnabled() ? 1 : 0;
    ti.CheckBox(IDC_CFG_DEBUG_LOGGING, debugLogging);

    if (ti.Type == ttDataFromWindow)
    {
        GDriveCache::CacheManager::GetInstance().SetEnabled(enabled != 0);
        GDriveCache::CacheManager::GetInstance().SetSmartCtrlR(smartCtrlR != 0);
        GDriveLog::SetFileLoggingEnabled(debugLogging != 0);

        HWND hCombo = GetDlgItem(HWindow, IDC_CFG_CACHE_INTERVAL_COMBO);
        if (hCombo)
        {
            int curSel = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            DWORD ms = 30000;
            switch (curSel)
            {
            case 0: ms = 10000; break;
            case 1: ms = 30000; break;
            case 2: ms = 60000; break;
            case 3: ms = 300000; break;
            case 4: ms = 0xFFFFFFFF; break;
            default: ms = 30000; break;
            }
            GDriveCache::CacheManager::GetInstance().SetCheckIntervalMs(ms);
        }
    }
}

INT_PTR CConfigPageCache::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_INITDIALOG)
    {
        HWND hCombo = GetDlgItem(HWindow, IDC_CFG_CACHE_INTERVAL_COMBO);
        if (hCombo)
        {
            SendMessage(hCombo, CB_RESETCONTENT, 0, 0);
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_TTL_10SEC));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_TTL_30SEC));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_TTL_1MIN));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_TTL_5MIN));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(IDS_TTL_MANUAL));

            DWORD curMs = GDriveCache::CacheManager::GetInstance().GetCheckIntervalMs();
            int sel = 1; // 30s default
            if (curMs <= 10000) sel = 0;
            else if (curMs <= 30000) sel = 1;
            else if (curMs <= 60000) sel = 2;
            else if (curMs <= 300000) sel = 3;
            else sel = 4;

            SendMessage(hCombo, CB_SETCURSEL, sel, 0);
        }
        UpdateCacheStatus();
    }
    else if (uMsg == WM_COMMAND)
    {
        WORD ctrlId = LOWORD(wParam);
        WORD notifyCode = HIWORD(wParam);

        if (ctrlId == IDC_CFG_CACHE_CLEAR_BTN && notifyCode == BN_CLICKED)
        {
            GDriveCache::CacheManager::GetInstance().ClearDiskCache();
            SalamanderGeneral->SalMessageBox(HWindow, LoadStr(IDS_CACHE_CLEARED), LoadStr(IDS_PLUGINNAME), MB_OK | MB_ICONINFORMATION);
            UpdateCacheStatus();
            return TRUE;
        }
    }

    return CCommonPropSheetPage::DialogProc(uMsg, wParam, lParam);
}

class CCenteredPropertyWindow : public CWindow
{
protected:
    virtual LRESULT WindowProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        INT_PTR colorResult = 0;
        if (GDriveDarkMode::HandleDialogColors(uMsg, wParam, lParam, &colorResult))
        {
            return (LRESULT)colorResult;
        }

        switch (uMsg)
        {
        case WM_ERASEBKGND:
        {
            if (GDriveDarkMode::IsDarkMode())
            {
                HDC hdc = (HDC)wParam;
                RECT rc;
                GetClientRect(HWindow, &rc);
                FillRect(hdc, &rc, GDriveDarkMode::GetTheme().brushBgMain);
                return 1;
            }
            break;
        }
        case WM_WINDOWPOSCHANGING:
        {
            WINDOWPOS* pos = (WINDOWPOS*)lParam;
            if (pos->flags & SWP_SHOWWINDOW)
            {
                HWND hParent = GetParent(HWindow);
                if (hParent != NULL)
                    SalamanderGeneral->MultiMonCenterWindow(HWindow, hParent, TRUE);
            }
            break;
        }
        case WM_NOTIFY:
        {
            NMHDR* pnm = (NMHDR*)lParam;
            if (pnm && (pnm->code == TCN_SELCHANGE || pnm->code == TCN_SELCHANGING))
            {
                HWND hTab = pnm->hwndFrom;
                InvalidateRect(hTab, NULL, TRUE);
            }
            break;
        }
        case WM_NCDESTROY:
        {
            LRESULT res = CWindow::WindowProc(uMsg, wParam, lParam);
            DetachWindow();
            delete this;
            return res;
        }
        }
        return CWindow::WindowProc(uMsg, wParam, lParam);
    }
};

static int CALLBACK CenterCallback(HWND HWindow, UINT uMsg, LPARAM lParam)
{
    if (uMsg == PSCB_INITIALIZED)
    {
        CCenteredPropertyWindow* wnd = new CCenteredPropertyWindow;
        if (wnd != NULL)
        {
            wnd->AttachToWindow(HWindow);
            if (wnd->HWindow == NULL)
                delete wnd;
        }

        GDriveDarkMode::ApplyWindowTheme(HWindow);

        HWND hOk = GetDlgItem(HWindow, IDOK);
        if (hOk) SetWindowTextA(hOk, LoadStr(IDS_BUTTON_OK));
        HWND hCancel = GetDlgItem(HWindow, IDCANCEL);
        if (hCancel) SetWindowTextA(hCancel, LoadStr(IDS_BUTTON_CANCEL));
        HWND hHelp = GetDlgItem(HWindow, IDHELP);
        if (hHelp) SetWindowTextA(hHelp, LoadStr(IDS_BUTTON_HELP));
    }
    return 0;
}

static DWORD LastCfgPage = 0;

CConfigDialog::CConfigDialog(HWND parent)
    : CPropertyDialog(parent, HLanguage, LoadStr(IDS_CFG_TITLE),
                      LastCfgPage, PSH_USECALLBACK | PSH_NOAPPLYNOW | PSH_HASHELP,
                      NULL, &LastCfgPage, CenterCallback)
{
    Add(&PageAccounts);
    Add(&PageDisplay);
    Add(&PageCache);
}

void OnConfiguration(HWND hParent)
{
    static BOOL InConfiguration = FALSE;
    if (InConfiguration)
    {
        SalamanderGeneral->SalMessageBox(hParent, LoadStr(IDS_CFG_ALREADY_OPENED), LoadStr(IDS_PLUGINNAME),
                                         MB_ICONINFORMATION | MB_OK);
        return;
    }
    InConfiguration = TRUE;
    CConfigDialog(hParent).Execute();
    InConfiguration = FALSE;
}

void OnAbout(HWND hParent)
{
    char buf[1024];
    snprintf(buf, sizeof(buf),
             "%s %s\n\n"
             "%s\n\n"
             "%s",
             LoadStr(IDS_PLUGINNAME), VERSINFO_VERSION,
             LoadStr(IDS_PLUGIN_DESCRIPTION),
             VERSINFO_COPYRIGHT_TEXT);
    SalamanderGeneral->SalMessageBox(hParent, buf, LoadStr(IDS_ABOUT), MB_OK | MB_ICONINFORMATION);
}

//
// CCalcSizeProgressDialog
//

CCalcSizeProgressDialog::CCalcSizeProgressDialog(HWND hParent, const char* itemName,
                                                 const std::string& folderId,
                                                 const std::string& driveId,
                                                 bool isSharedDrive)
    : CCommonDialog(HLanguage, IDD_CALC_SIZE_PROGRESS, hParent, ooStatic),
      m_itemName(itemName ? itemName : ""),
      m_folderId(folderId),
      m_driveId(driveId),
      m_isSharedDrive(isSharedDrive),
      m_totalBytes(0),
      m_totalFiles(0),
      m_totalDirs(0),
      m_cancelled(false)
{
}

INT_PTR CCalcSizeProgressDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_INITDIALOG)
    {
        SetDlgItemTextA(HWindow, IDC_CALC_CURRENT_FOLDER, m_itemName.c_str());
        HWND hProg = GetDlgItem(HWindow, IDC_CALC_PROGRESS_BAR);
        if (hProg)
        {
            LONG_PTR style = GetWindowLongPtr(hProg, GWL_STYLE);
            SetWindowLongPtr(hProg, GWL_STYLE, style | PBS_MARQUEE);
            SendMessage(hProg, PBM_SETMARQUEE, TRUE, 30);
        }
    }
    else if (uMsg == WM_COMMAND)
    {
        if (LOWORD(wParam) == IDCANCEL)
        {
            m_cancelled = true;
            return TRUE;
        }
    }
    else if (uMsg == WM_CLOSE)
    {
        m_cancelled = true;
        return TRUE;
    }
    return CCommonDialog::DialogProc(uMsg, wParam, lParam);
}

void CCalcSizeProgressDialog::ProcessMessages()
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            m_cancelled = true;
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (HWindow && IsDialogMessage(HWindow, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

void CCalcSizeProgressDialog::UpdateUI(const std::string& currentScanningFolder)
{
    if (!HWindow) return;
    if (!currentScanningFolder.empty())
    {
        SetDlgItemTextA(HWindow, IDC_CALC_CURRENT_FOLDER, currentScanningFolder.c_str());
    }
    SetDlgItemTextA(HWindow, IDC_CALC_DIRS_COUNT, FormatNumber(m_totalDirs).c_str());
    SetDlgItemTextA(HWindow, IDC_CALC_FILES_COUNT, FormatNumber(m_totalFiles).c_str());
    SetDlgItemTextA(HWindow, IDC_CALC_TOTAL_SIZE, FormatSize(m_totalBytes).c_str());
}

std::string CCalcSizeProgressDialog::FormatSize(int64_t bytes)
{
    char buf[64];
    if (bytes < 1024)
        snprintf(buf, sizeof(buf), "%lld B", (long long)bytes);
    else if (bytes < 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f KB", (double)bytes / 1024.0);
    else if (bytes < 1024LL * 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f MB", (double)bytes / (1024.0 * 1024.0));
    else if (bytes < 1024LL * 1024 * 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    else
        snprintf(buf, sizeof(buf), "%.2f TB", (double)bytes / (1024.0 * 1024.0 * 1024.0 * 1024.0));
    return buf;
}

std::string CCalcSizeProgressDialog::FormatNumber(int64_t num)
{
    std::string s = std::to_string(num);
    int n = (int)s.length() - 3;
    while (n > 0)
    {
        s.insert(n, " ");
        n -= 3;
    }
    return s;
}

bool CCalcSizeProgressDialog::Run()
{
    if (!Create()) return false;

    ShowWindow(HWindow, SW_SHOW);
    UpdateWindow(HWindow);
    HWND hParent = Parent;
    if (hParent) EnableWindow(hParent, FALSE);

    GDriveLog::Log("[CALC] Started calculation for folder '%s' (ID: '%s')", m_itemName.c_str(), m_folderId.c_str());
    GDriveCache::CacheManager::GetInstance().CheckForRemoteChanges(false);

    std::queue<std::string> folderQueue;
    std::vector<std::string> visitedFolderIds;
    std::map<std::string, int64_t> directFolderBytes;
    std::map<std::string, std::vector<std::string>> childFoldersMap;
    folderQueue.push(m_folderId);

    int cacheHits = 0;
    int apiFetches = 0;

    while (!folderQueue.empty() && !m_cancelled)
    {
        std::string currentId = folderQueue.front();
        folderQueue.pop();
        visitedFolderIds.push_back(currentId);

        ProcessMessages();
        if (m_cancelled) break;

        std::vector<GDriveApi::GDriveItem> items;
        std::string err;
        bool listOk = false;

        // 1. Check cache first
        if (currentId != "shared_with_me_root" && GDriveCache::CacheManager::GetInstance().GetFolder(currentId, items))
        {
            listOk = true;
            cacheHits++;
            GDriveLog::Log("[CALC] Folder '%s' (ID: %s) -> CACHE HIT (%u items)",
                           currentId == m_folderId ? m_itemName.c_str() : "", currentId.c_str(), (uint32_t)items.size());
        }
        else
        {
            apiFetches++;
            if (currentId == "shared_with_me_root")
            {
                listOk = GDriveApi::ApiClient::GetInstance().ListSharedWithMe(items, &err);
            }
            else
            {
                listOk = GDriveApi::ApiClient::GetInstance().ListFolder(currentId, m_driveId, m_isSharedDrive, items, &err);
            }

            if (listOk && currentId != "shared_with_me_root")
            {
                GDriveCache::CacheManager::GetInstance().PutFolder(currentId, items);
                GDriveLog::Log("[CALC] Folder '%s' (ID: %s) -> API FETCH (%u items)",
                               currentId == m_folderId ? m_itemName.c_str() : "", currentId.c_str(), (uint32_t)items.size());
            }
            else if (!listOk)
            {
                GDriveLog::Log("[CALC] Folder ID '%s' -> API FETCH FAILED: %s", currentId.c_str(), err.c_str());
            }
        }

        if (!listOk)
        {
            continue;
        }

        int64_t myFilesBytes = 0;
        std::vector<std::string> mySubfolders;
        uint64_t lastUiTick = GetTickCount64();

        for (const auto& it : items)
        {
            if (it.isFolder)
            {
                m_totalDirs++;
                mySubfolders.push_back(it.id);
                folderQueue.push(it.id);
            }
            else
            {
                m_totalFiles++;
                m_totalBytes += it.size;
                myFilesBytes += it.size;
            }

            uint64_t nowTick = GetTickCount64();
            if (nowTick - lastUiTick >= 50)
            {
                ProcessMessages();
                if (m_cancelled) break;
                UpdateUI(it.isFolder ? it.name : "");
                lastUiTick = nowTick;
            }
        }

        ProcessMessages();
        UpdateUI("");

        directFolderBytes[currentId] = myFilesBytes;
        childFoldersMap[currentId] = mySubfolders;
    }

    if (!m_cancelled)
    {
        std::map<std::string, int64_t> computedFolderSizes;
        // Compute and store exact sizes for every visited subfolder (bottom-up from leaves to root)
        for (auto it = visitedFolderIds.rbegin(); it != visitedFolderIds.rend(); ++it)
        {
            const std::string& id = *it;
            int64_t totalForThisFolder = directFolderBytes[id];
            auto itChildren = childFoldersMap.find(id);
            if (itChildren != childFoldersMap.end())
            {
                for (const auto& childId : itChildren->second)
                {
                    auto itChildSize = computedFolderSizes.find(childId);
                    if (itChildSize != computedFolderSizes.end())
                    {
                        totalForThisFolder += itChildSize->second;
                    }
                }
            }
            computedFolderSizes[id] = totalForThisFolder;
            GDriveCache::CacheManager::GetInstance().SetFolderSize(id, totalForThisFolder);
        }
        GDriveCache::CacheManager::GetInstance().SetFolderSize(m_folderId, m_totalBytes);
        GDriveLog::Log("[CALC] Finished calculation for '%s' (ID: %s): %d dirs, %d files, %lld bytes. Cache hits: %d, API fetches: %d",
                       m_itemName.c_str(), m_folderId.c_str(), m_totalDirs, m_totalFiles, (long long)m_totalBytes, cacheHits, apiFetches);
    }
    else
    {
        GDriveLog::Log("[CALC] Cancelled by user for '%s' (ID: %s)", m_itemName.c_str(), m_folderId.c_str());
    }

    GDriveCache::CacheManager::GetInstance().SaveToDisk();

    if (hParent)
    {
        EnableWindow(hParent, TRUE);
        SetForegroundWindow(hParent);
    }
    if (HWindow)
    {
        DestroyWindow(HWindow);
        HWindow = NULL;
    }

    if (m_cancelled)
    {
        char msg[1024];
        std::string szStr = FormatSize(m_totalBytes);
        std::string numStr = FormatNumber(m_totalBytes);
        _snprintf_s(msg, _TRUNCATE, LoadStr(IDS_CALC_CANCELLED_FMT),
                    m_itemName.c_str(), (int)m_totalDirs, (int)m_totalFiles, szStr.c_str(), numStr.c_str());
        SalamanderGeneral->SalMessageBox(hParent, msg, LoadStr(IDS_CALC_TITLE), MB_OK | MB_ICONEXCLAMATION);
    }

    return !m_cancelled;
}

//
// CTransferProgressDialog
//

CTransferProgressDialog::CTransferProgressDialog(HWND hParent, bool isUpload, const std::string& fileName, int64_t totalBytes)
    : CCommonDialog(HLanguage, IDD_TRANSFER_PROGRESS, hParent, ooStatic),
      m_isUpload(isUpload),
      m_actionResId(isUpload ? IDS_TRANSFER_UPLOADING : IDS_TRANSFER_DOWNLOADING),
      m_fileName(fileName),
      m_currentFileTotalBytes(totalBytes),
      m_currentFileBytesTransferred(0),
      m_totalBatchFiles(1),
      m_totalBatchBytes(totalBytes),
      m_completedBatchFiles(0),
      m_completedBatchBytes(0),
      m_cancelled(false),
      m_startTick(0),
      m_lastUpdateTick(0)
{
}

CTransferProgressDialog::~CTransferProgressDialog()
{
    Stop();
}

void CTransferProgressDialog::SetActionLabel(int strResId)
{
    m_actionResId = strResId;
    if (HWindow)
    {
        std::string actionText = LoadStr(m_actionResId);
        SetDlgItemTextA(HWindow, IDC_TRANSFER_ACTION_LABEL, actionText.c_str());
    }
}

INT_PTR CTransferProgressDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_COMMAND)
    {
        if (LOWORD(wParam) == IDCANCEL)
        {
            m_cancelled = true;
            return TRUE;
        }
    }
    else if (uMsg == WM_CLOSE)
    {
        m_cancelled = true;
        return TRUE;
    }
    return CCommonDialog::DialogProc(uMsg, wParam, lParam);
}

void CTransferProgressDialog::ProcessMessages()
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            m_cancelled = true;
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (HWindow && IsDialogMessage(HWindow, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

bool CTransferProgressDialog::Start()
{
    if (!Create()) return false;

    HWND hParent = Parent;
    if (hParent) EnableWindow(hParent, FALSE);

    ShowWindow(HWindow, SW_SHOW);
    UpdateWindow(HWindow);

    std::string actionText = LoadStr(m_actionResId);
    SetDlgItemTextA(HWindow, IDC_TRANSFER_ACTION_LABEL, actionText.c_str());

    std::string totalLabelText = LoadStr(IDS_TRANSFER_TOTAL_LABEL);
    SetDlgItemTextA(HWindow, IDC_TRANSFER_TOTAL_LABEL, totalLabelText.c_str());

    std::string ansiFileName = GDriveHttp::HttpClient::Utf8ToAnsi(m_fileName);
    SetDlgItemTextA(HWindow, IDC_TRANSFER_FILENAME, ansiFileName.c_str());

    HWND hPb = GetDlgItem(HWindow, IDC_TRANSFER_PROGRESSBAR);
    if (hPb)
    {
        SendMessage(hPb, PBM_SETRANGE32, 0, 1000);
        SendMessage(hPb, PBM_SETPOS, 0, 0);
    }

    HWND hTotalPb = GetDlgItem(HWindow, IDC_TRANSFER_TOTAL_PROGRESSBAR);
    if (hTotalPb)
    {
        SendMessage(hTotalPb, PBM_SETRANGE32, 0, 1000);
        SendMessage(hTotalPb, PBM_SETPOS, 0, 0);
    }

    m_startTick = GetTickCount();
    m_lastUpdateTick = m_startTick;

    UpdateUI(0, m_currentFileTotalBytes);
    return true;
}

void CTransferProgressDialog::SetTotalBatch(int totalFiles, int64_t totalBytes)
{
    m_totalBatchFiles = (totalFiles > 0 ? totalFiles : 1);
    m_totalBatchBytes = totalBytes;
    m_completedBatchFiles = 0;
    m_completedBatchBytes = 0;
    m_currentFileBytesTransferred = 0;

    if (HWindow)
    {
        HWND hTotalPb = GetDlgItem(HWindow, IDC_TRANSFER_TOTAL_PROGRESSBAR);
        if (hTotalPb)
        {
            SendMessage(hTotalPb, PBM_SETRANGE32, 0, 1000);
            SendMessage(hTotalPb, PBM_SETPOS, 0, 0);
        }
        UpdateUI(m_currentFileBytesTransferred, m_currentFileTotalBytes);
    }
}

void CTransferProgressDialog::AddBatchItems(int count, int64_t bytes)
{
    m_totalBatchFiles += count;
    if (m_totalBatchFiles < 1) m_totalBatchFiles = 1;
    m_totalBatchBytes += bytes;
    if (HWindow)
    {
        UpdateUI(m_currentFileBytesTransferred, m_currentFileTotalBytes);
    }
}

void CTransferProgressDialog::SetCurrentFile(const std::string& fileName, int64_t totalBytes)
{
    m_fileName = fileName;
    m_currentFileTotalBytes = totalBytes;
    m_currentFileBytesTransferred = 0;
    m_startTick = GetTickCount();
    m_lastUpdateTick = m_startTick;

    if (m_completedBatchFiles >= m_totalBatchFiles)
    {
        m_totalBatchFiles = m_completedBatchFiles + 1;
    }

    if (HWindow)
    {
        std::string ansiFileName = GDriveHttp::HttpClient::Utf8ToAnsi(m_fileName);
        SetDlgItemTextA(HWindow, IDC_TRANSFER_FILENAME, ansiFileName.c_str());

        HWND hPb = GetDlgItem(HWindow, IDC_TRANSFER_PROGRESSBAR);
        if (hPb)
        {
            SendMessage(hPb, PBM_SETPOS, 0, 0);
        }
        UpdateUI(0, m_currentFileTotalBytes);
    }
}

void CTransferProgressDialog::OnFileCompleted(int64_t fileBytes)
{
    if (fileBytes < 0)
    {
        fileBytes = (m_currentFileBytesTransferred > 0 ? m_currentFileBytesTransferred : m_currentFileTotalBytes);
    }
    m_completedBatchBytes += fileBytes;
    m_completedBatchFiles++;
    m_currentFileBytesTransferred = 0;

    if (HWindow)
    {
        UpdateUI(0, 0);
    }
}

void CTransferProgressDialog::Stop()
{
    if (HWindow)
    {
        HWND hParent = Parent;
        if (hParent)
        {
            EnableWindow(hParent, TRUE);
            SetForegroundWindow(hParent);
            SetFocus(hParent);
        }
        DestroyWindow(HWindow);
        HWindow = NULL;
    }
}

std::string CTransferProgressDialog::FormatSize(int64_t bytes)
{
    char buf[64];
    if (bytes < 1024)
        snprintf(buf, sizeof(buf), "%lld B", (long long)bytes);
    else if (bytes < 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f KB", (double)bytes / 1024.0);
    else if (bytes < 1024LL * 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f MB", (double)bytes / (1024.0 * 1024.0));
    else if (bytes < 1024LL * 1024 * 1024 * 1024)
        snprintf(buf, sizeof(buf), "%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    else
        snprintf(buf, sizeof(buf), "%.2f TB", (double)bytes / (1024.0 * 1024.0 * 1024.0 * 1024.0));
    return buf;
}

void CTransferProgressDialog::UpdateUI(int64_t bytesTransferred, int64_t totalBytes)
{
    if (!HWindow) return;

    m_currentFileBytesTransferred = bytesTransferred;
    if (totalBytes > 0) m_currentFileTotalBytes = totalBytes;

    // 1. Current File Progress
    int filePercent = 0;
    if (m_currentFileTotalBytes > 0)
    {
        filePercent = (int)((bytesTransferred * 100) / m_currentFileTotalBytes);
        if (filePercent > 100) filePercent = 100;
    }

    HWND hPb = GetDlgItem(HWindow, IDC_TRANSFER_PROGRESSBAR);
    if (hPb)
    {
        int pos = (int)((bytesTransferred * 1000) / (m_currentFileTotalBytes > 0 ? m_currentFileTotalBytes : 1));
        if (pos > 1000) pos = 1000;
        SendMessage(hPb, PBM_SETPOS, pos, 0);
    }

    char bytesBuf[128];
    std::string trStr = FormatSize(bytesTransferred);
    std::string totStr = FormatSize(m_currentFileTotalBytes);
    snprintf(bytesBuf, sizeof(bytesBuf), LoadStr(IDS_TRANSFER_BYTES_FMT), trStr.c_str(), totStr.c_str(), filePercent);
    SetDlgItemTextA(HWindow, IDC_TRANSFER_BYTES, bytesBuf);

    DWORD now = GetTickCount();
    DWORD elapsedMs = now - m_startTick;
    if (elapsedMs > 500 && bytesTransferred > 0)
    {
        double speedMBs = ((double)bytesTransferred / (1024.0 * 1024.0)) / ((double)elapsedMs / 1000.0);
        char speedBuf[64];
        snprintf(speedBuf, sizeof(speedBuf), LoadStr(IDS_TRANSFER_SPEED_FMT), speedMBs);
        SetDlgItemTextA(HWindow, IDC_TRANSFER_SPEED, speedBuf);
    }

    // 2. Batch Total Progress
    int totalPercent = 0;
    int totalPos = 0;
    int totalFilesCount = std::max(m_totalBatchFiles, m_completedBatchFiles + 1);
    int currentFileNum = m_completedBatchFiles + 1;
    if (currentFileNum > totalFilesCount) currentFileNum = totalFilesCount;

    int64_t totalOverallBytesTransferred = m_completedBatchBytes + bytesTransferred;

    if (m_totalBatchBytes > 0 && m_totalBatchBytes >= totalOverallBytesTransferred)
    {
        totalPercent = (int)((totalOverallBytesTransferred * 100) / m_totalBatchBytes);
        if (totalPercent > 100) totalPercent = 100;
        totalPos = (int)((totalOverallBytesTransferred * 1000) / m_totalBatchBytes);
        if (totalPos > 1000) totalPos = 1000;

        char totalBytesBuf[128];
        std::string totTrStr = FormatSize(totalOverallBytesTransferred);
        std::string totAllStr = FormatSize(m_totalBatchBytes);
        snprintf(totalBytesBuf, sizeof(totalBytesBuf), LoadStr(IDS_TRANSFER_TOTAL_BYTES_FMT),
                 totTrStr.c_str(), totAllStr.c_str(), totalPercent);
        SetDlgItemTextA(HWindow, IDC_TRANSFER_TOTAL_BYTES, totalBytesBuf);
    }
    else
    {
        // Calculate based on files count & current file fraction
        double fileProgressRatio = (m_currentFileTotalBytes > 0) ? ((double)bytesTransferred / (double)m_currentFileTotalBytes) : 0.0;
        double overallFileProgress = ((double)m_completedBatchFiles + fileProgressRatio) / (double)totalFilesCount;
        totalPercent = (int)(overallFileProgress * 100.0);
        if (totalPercent > 100) totalPercent = 100;
        totalPos = (int)(overallFileProgress * 1000.0);
        if (totalPos > 1000) totalPos = 1000;

        char totalBytesBuf[128];
        std::string totTrStr = FormatSize(totalOverallBytesTransferred);
        snprintf(totalBytesBuf, sizeof(totalBytesBuf), "%s (%d%%)", totTrStr.c_str(), totalPercent);
        SetDlgItemTextA(HWindow, IDC_TRANSFER_TOTAL_BYTES, totalBytesBuf);
    }

    HWND hTotalPb = GetDlgItem(HWindow, IDC_TRANSFER_TOTAL_PROGRESSBAR);
    if (hTotalPb)
    {
        SendMessage(hTotalPb, PBM_SETPOS, totalPos, 0);
    }

    char filesBuf[64];
    snprintf(filesBuf, sizeof(filesBuf), LoadStr(IDS_TRANSFER_TOTAL_FILES_FMT), currentFileNum, totalFilesCount);
    SetDlgItemTextA(HWindow, IDC_TRANSFER_TOTAL_FILES, filesBuf);

    UpdateWindow(HWindow);
}

bool CTransferProgressDialog::OnProgress(int64_t bytesTransferred, int64_t totalBytes)
{
    ProcessMessages();
    if (m_cancelled) return false;

    DWORD now = GetTickCount();
    if (now - m_lastUpdateTick >= 50 || bytesTransferred >= totalBytes)
    {
        m_lastUpdateTick = now;
        UpdateUI(bytesTransferred, totalBytes);
    }

    return !m_cancelled;
}

COverwriteConflictDialog::COverwriteConflictDialog(HWND hParent, bool isUpload,
                                                   const std::string& srcName, int64_t srcSize,
                                                   const std::string& dstName, int64_t dstSize,
                                                   int duplicateCount,
                                                   bool isFolder)
    : CCommonDialog(HLanguage, IDD_OVERWRITE_CONFLICT, hParent, ooStatic),
      m_isUpload(isUpload),
      m_srcName(srcName),
      m_srcSize(srcSize),
      m_dstName(dstName),
      m_dstSize(dstSize),
      m_duplicateCount(duplicateCount),
      m_isFolder(isFolder),
      m_action(ConflictAction::Cancel),
      m_overwriteScope(OverwriteScope::All),
      m_applyToAll(false)
{
}

INT_PTR COverwriteConflictDialog::DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (GDriveDarkMode::HandleDialogColors(uMsg, wParam, lParam, &colorResult))
    {
        return colorResult;
    }

    switch (uMsg)
    {
    case WM_INITDIALOG:
    {
        GDriveDarkMode::ApplyWindowTheme(HWindow);
        if (Parent != NULL)
        {
            SalamanderGeneral->MultiMonCenterWindow(HWindow, Parent, TRUE);
        }

        HWND hIcon = GetDlgItem(HWindow, IDC_CONFLICT_ICON);
        if (hIcon)
        {
            HICON hIco = LoadIcon(NULL, IDI_QUESTION);
            SendMessage(hIcon, STM_SETICON, (WPARAM)hIco, 0);
        }

        SetWindowTextA(HWindow, LoadStr(m_isFolder ? IDS_CONFLICT_TITLE_DIR : IDS_CONFLICT_TITLE));
        if (m_isFolder)
        {
            SetDlgItemTextA(HWindow, IDC_CONFLICT_PROMPT, LoadStr(m_isUpload ? IDS_CONFLICT_PROMPT_UPLOAD_DIR : IDS_CONFLICT_PROMPT_DOWNLOAD_DIR));
        }
        else
        {
            SetDlgItemTextA(HWindow, IDC_CONFLICT_PROMPT, LoadStr(m_isUpload ? IDS_CONFLICT_PROMPT_UPLOAD : IDS_CONFLICT_PROMPT_DOWNLOAD));
        }

        char srcInfo[512];
        if (m_isFolder)
        {
            snprintf(srcInfo, sizeof(srcInfo), LoadStr(IDS_CONFLICT_SRC_DIR_FMT), m_srcName.c_str());
        }
        else
        {
            std::string srcSzStr = CTransferProgressDialog::FormatSize(m_srcSize);
            snprintf(srcInfo, sizeof(srcInfo), LoadStr(IDS_CONFLICT_SRC_FMT), m_srcName.c_str(), srcSzStr.c_str());
        }
        SetDlgItemTextA(HWindow, IDC_CONFLICT_SRC_INFO, srcInfo);

        char dstInfo[512];
        if (m_isFolder)
        {
            if (m_duplicateCount > 1)
            {
                char dupCountBuf[256];
                snprintf(dupCountBuf, sizeof(dupCountBuf), LoadStr(IDS_CONFLICT_DUP_COUNT_DIR_FMT), m_duplicateCount);
                snprintf(dstInfo, sizeof(dstInfo), "%s\n%s", dupCountBuf, m_dstName.c_str());
            }
            else
            {
                snprintf(dstInfo, sizeof(dstInfo), LoadStr(IDS_CONFLICT_DST_DIR_FMT), m_dstName.c_str());
            }
        }
        else
        {
            std::string dstSzStr = CTransferProgressDialog::FormatSize(m_dstSize);
            if (m_duplicateCount > 1)
            {
                char dupCountBuf[256];
                snprintf(dupCountBuf, sizeof(dupCountBuf), LoadStr(IDS_CONFLICT_DUP_COUNT_FMT), m_duplicateCount);
                snprintf(dstInfo, sizeof(dstInfo), "%s\n%s", dupCountBuf, m_dstName.c_str());
            }
            else
            {
                snprintf(dstInfo, sizeof(dstInfo), LoadStr(IDS_CONFLICT_DST_FMT), m_dstName.c_str(), dstSzStr.c_str());
            }
        }
        SetDlgItemTextA(HWindow, IDC_CONFLICT_DST_INFO, dstInfo);

        HWND hCombo = GetDlgItem(HWindow, IDC_CONFLICT_DUPLICATES_COMBO);
        HWND hComboLabel = GetDlgItem(HWindow, IDC_CONFLICT_DUPLICATES_LABEL);

        if (m_duplicateCount > 1 && hCombo)
        {
            SetDlgItemTextA(HWindow, IDC_CONFLICT_DUPLICATES_LABEL, LoadStr(IDS_CONFLICT_DUP_LABEL));
            SendMessageA(hCombo, CB_RESETCONTENT, 0, 0);
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(m_isFolder ? IDS_CONFLICT_DUP_ALL_DIR : IDS_CONFLICT_DUP_ALL));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(m_isFolder ? IDS_CONFLICT_DUP_NEWEST_DIR : IDS_CONFLICT_DUP_NEWEST));
            SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)LoadStr(m_isFolder ? IDS_CONFLICT_DUP_OLDEST_DIR : IDS_CONFLICT_DUP_OLDEST));
            SendMessage(hCombo, CB_SETCURSEL, 0, 0);
        }
        else
        {
            if (hCombo) ShowWindow(hCombo, SW_HIDE);
            if (hComboLabel) ShowWindow(hComboLabel, SW_HIDE);
        }

        SetDlgItemTextA(HWindow, IDC_CONFLICT_BTN_OVERWRITE, LoadStr(m_isFolder ? IDS_CONFLICT_BTN_MERGE : IDS_CONFLICT_BTN_OVERWRITE));
        SetDlgItemTextA(HWindow, IDC_CONFLICT_BTN_KEEPBOTH, LoadStr(IDS_CONFLICT_BTN_KEEPBOTH));
        SetDlgItemTextA(HWindow, IDC_CONFLICT_BTN_SKIP, LoadStr(IDS_CONFLICT_BTN_SKIP));
        SetDlgItemTextA(HWindow, IDC_CONFLICT_APPLY_ALL, LoadStr(IDS_CONFLICT_APPLY_ALL));
        SetDlgItemTextA(HWindow, IDCANCEL, LoadStr(IDS_BUTTON_CANCEL));

        return TRUE;
    }

    case WM_COMMAND:
    {
        WORD id = LOWORD(wParam);
        if (id == IDC_CONFLICT_BTN_OVERWRITE || id == IDC_CONFLICT_BTN_KEEPBOTH ||
            id == IDC_CONFLICT_BTN_SKIP || id == IDCANCEL)
        {
            m_applyToAll = (IsDlgButtonChecked(HWindow, IDC_CONFLICT_APPLY_ALL) == BST_CHECKED);

            HWND hCombo = GetDlgItem(HWindow, IDC_CONFLICT_DUPLICATES_COMBO);
            int curSel = hCombo ? (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0) : 0;
            if (curSel == 1)
                m_overwriteScope = OverwriteScope::Newest;
            else if (curSel == 2)
                m_overwriteScope = OverwriteScope::Oldest;
            else
                m_overwriteScope = OverwriteScope::All;

            if (id == IDC_CONFLICT_BTN_OVERWRITE)
                m_action = ConflictAction::Overwrite;
            else if (id == IDC_CONFLICT_BTN_KEEPBOTH)
                m_action = ConflictAction::KeepBoth;
            else if (id == IDC_CONFLICT_BTN_SKIP)
                m_action = ConflictAction::Skip;
            else
                m_action = ConflictAction::Cancel;

            EndDialog(HWindow, (INT_PTR)id);
            return TRUE;
        }
        break;
    }
    }
    return CCommonDialog::DialogProc(uMsg, wParam, lParam);
}
