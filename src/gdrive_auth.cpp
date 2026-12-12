// SPDX-FileCopyrightText: 2026 fila73
// SPDX-FileContributor: Inspired by Red Salamander
// SPDX-License-Identifier: GPL-2.0-or-later

#include "precomp.h"
#include "gdrive_auth.h"
#include "gdrive_cache.h"
#include "gdrive_http.h"
#include "gdrive_json.h"
#include <algorithm>
#include <atomic>

namespace GDriveAuth
{

static const wchar_t* kRegSubKey = L"Software\\Altap\\Salamander\\Plugins\\gdrive";
static const wchar_t* kRegAccountsSubKey = L"Software\\Altap\\Salamander\\Plugins\\gdrive\\Accounts";
static const wchar_t* kRegValActiveAccount = L"ActiveAccount";
static const wchar_t* kRegValRefreshToken = L"EncryptedRefreshToken";
static const wchar_t* kRegValEncryptedClientSecret = L"EncryptedClientSecret";
static const wchar_t* kRegValClientId = L"OAuthClientId";
static const wchar_t* kRegValClientSecret = L"OAuthClientSecret";
static const wchar_t* kRegValAccountEmail = L"AccountEmail";
static const wchar_t* kRegValAccountName = L"AccountName";

static bool DpapiEncrypt(const std::string& plainText, const wchar_t* desc, std::vector<BYTE>& outBytes)
{
    if (plainText.empty()) return false;
    DATA_BLOB inBlob{};
    inBlob.pbData = (BYTE*)plainText.data();
    inBlob.cbData = (DWORD)plainText.length();

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, desc, NULL, NULL, NULL, 0, &outBlob))
    {
        return false;
    }
    outBytes.assign(outBlob.pbData, outBlob.pbData + outBlob.cbData);
    LocalFree(outBlob.pbData);
    return true;
}

static bool DpapiDecrypt(const BYTE* pData, DWORD cbData, std::string& outPlainText)
{
    if (!pData || cbData == 0) return false;
    DATA_BLOB inBlob{};
    inBlob.pbData = const_cast<BYTE*>(pData);
    inBlob.cbData = cbData;

    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, NULL, NULL, NULL, NULL, 0, &outBlob))
    {
        return false;
    }
    outPlainText.assign((const char*)outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return true;
}

bool AuthManager::ProtectSecret(const std::string& plainText, std::vector<BYTE>& outBytes)
{
    return DpapiEncrypt(plainText, L"Google Drive Client Secret", outBytes);
}

bool AuthManager::UnprotectSecret(const BYTE* data, DWORD size, std::string& outPlainText)
{
    return DpapiDecrypt(data, size, outPlainText);
}

static std::wstring MakeSafeAccountKey(const std::string& email)
{
    std::string safe = email.empty() ? "default" : email;
    std::replace(safe.begin(), safe.end(), '@', '_');
    std::replace(safe.begin(), safe.end(), '.', '_');
    std::replace(safe.begin(), safe.end(), ':', '_');
    std::replace(safe.begin(), safe.end(), '/', '_');
    std::replace(safe.begin(), safe.end(), '\\', '_');
    return GDriveHttp::HttpClient::Utf8ToWide(safe);
}

AuthManager& AuthManager::GetInstance()
{
    static AuthManager instance;
    return instance;
}

AuthManager::AuthManager()
    : m_clientId(kDefaultClientId),
      m_clientSecret(kDefaultClientSecret)
{
    LoadSavedTokens();
}

AuthManager::~AuthManager()
{
}

void AuthManager::Initialize(const std::string& customClientId, const std::string& customClientSecret)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!customClientId.empty())
        m_clientId = customClientId;
    else
        m_clientId = kDefaultClientId;

    if (!customClientSecret.empty())
        m_clientSecret = customClientSecret;
    else
        m_clientSecret = kDefaultClientSecret;
}

void AuthManager::SetClientId(const std::string& id)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id.empty())
        m_clientId = kDefaultClientId;
    else
        m_clientId = id;
}

void AuthManager::SetClientSecret(const std::string& secret)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (secret.empty())
        m_clientSecret = kDefaultClientSecret;
    else
        m_clientSecret = secret;
}

bool AuthManager::IsAuthenticated()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_tokens.refreshToken.empty() || !m_tokens.accessToken.empty();
}

std::string AuthManager::GetAccountDisplay() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_tokens.accountEmail.empty())
        return m_tokens.accountEmail;
    if (!m_tokens.accountName.empty())
        return m_tokens.accountName;
    if (!m_tokens.refreshToken.empty() || !m_tokens.accessToken.empty())
        return "Connected";
    return "Not connected";
}


// value of "state" in "GET /oauth2callback?...", URL-decoded; empty when missing
static std::string CallbackState(const std::string& request)
{
    size_t start = 20; // after "GET /oauth2callback?"
    size_t end = request.find_first_of(" \r\n", start);
    std::string query = request.substr(start, end == std::string::npos ? std::string::npos : end - start);
    size_t pos = 0;
    while (pos <= query.size())
    {
        size_t amp = query.find('&', pos);
        std::string param = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        if (param.compare(0, 6, "state=") == 0)
            return AuthManager::UrlDecode(param.substr(6));
        if (amp == std::string::npos)
            break;
        pos = amp + 1;
    }
    return std::string();
}

static std::string HtmlEscape(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (char ch : in)
    {
        switch (ch)
        {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out += ch;
        }
    }
    return out;
}

// Refresh failed because the grant is gone (expired / revoked / password changed): only a new sign-in helps.
static bool IsReauthRequired(const std::string& body)
{
    static const char* markers[] = {"invalid_grant", "interaction_required"};
    for (const char* m : markers)
        if (body.find(m) != std::string::npos)
            return true;
    return false;
}

static DWORD s_mainThreadId = 0;
// set while the main thread shows the re-sign-in question or waits for the browser; the message box
// pumps messages, so a nested panel refresh must not start a second prompt
static std::atomic<bool> s_signInActive{false};

static std::string LowerEmail(const std::string& email)
{
    std::string s = email;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
    return s;
}

void AuthManager::SetMainThreadId(DWORD id)
{
    s_mainThreadId = id;
}

bool AuthManager::IsMainThread()
{
    return s_mainThreadId != 0 && GetCurrentThreadId() == s_mainThreadId;
}

bool AuthManager::IsDeclinedLocked() const
{
    return m_declinedAccounts.count(LowerEmail(m_tokens.accountEmail)) != 0;
}

// any successful sign-in: the account may prompt again later, errors are reported again
void AuthManager::OnSignedInLocked()
{
    m_declinedAccounts.erase(LowerEmail(m_tokens.accountEmail));
    m_reauthPending = false;
    m_signInErrorReported = false;
}

bool AuthManager::ShouldReportSignInError()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_signInErrorReported)
        return false;
    m_signInErrorReported = true;
    return true;
}

// Called when the refresh token is dead. Drops it (memory and registry, the account entry stays),
// then asks once whether to sign in again - only on the main thread. Worker threads (change check,
// Find) never show UI: they fail with "sign-in expired" and the next main-thread operation asks.
std::string AuthManager::ReauthAfterExpiry(const std::string& deadRefreshToken, std::string* errorOut)
{
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string email;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_tokens.refreshToken != deadRefreshToken)
        {
            // another sign-in replaced the token meanwhile
            if (!m_tokens.accessToken.empty() && m_tokens.expiresAt > (now + 60))
                return m_tokens.accessToken;
            if (errorOut) *errorOut = LoadStr(IDS_AUTH_EXPIRED_DECLINED);
            return "";
        }
        m_tokens.accessToken.clear();
        m_tokens.refreshToken.clear();
        m_tokens.expiresAt = 0;
        m_reauthPending = true;
        m_signInErrorReported = false;
        email = m_tokens.accountEmail;
    }

    // remove the dead token from storage so it is not tried again after a restart
    if (!email.empty())
    {
        std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + MakeSafeAccountKey(email);
        HKEY hKeyAcc = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, accSubKey.c_str(), 0, KEY_SET_VALUE, &hKeyAcc) == ERROR_SUCCESS)
        {
            RegDeleteValueW(hKeyAcc, kRegValRefreshToken);
            RegCloseKey(hKeyAcc);
        }
    }
    HKEY hKeyMain = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_SET_VALUE, &hKeyMain) == ERROR_SUCCESS)
    {
        RegDeleteValueW(hKeyMain, kRegValRefreshToken); // legacy single-account location
        RegCloseKey(hKeyMain);
    }

    return PromptReauth(errorOut);
}

// Asks "sign in again?" for the active account whose token expired. Main thread only, once per
// account until a successful sign-in; a decline is remembered, a failed/timed-out sign-in is not.
std::string AuthManager::PromptReauth(std::string* errorOut)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!IsMainThread() || IsDeclinedLocked() || !m_reauthPending)
        {
            if (errorOut) *errorOut = LoadStr(IDS_AUTH_EXPIRED_DECLINED);
            return "";
        }
    }
    if (s_signInActive.exchange(true))
    {
        if (errorOut) *errorOut = LoadStr(IDS_AUTH_IN_PROGRESS);
        return "";
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_signInErrorReported = false; // the outcome of this question is reported once
    }
    HWND parent = SalamanderGeneral->GetMsgBoxParent();
    int answer = SalamanderGeneral->ShowMessageBox(LoadStr(IDS_AUTH_EXPIRED_PROMPT), LoadStr(IDS_PLUGINNAME),
                                                   MSGBOX_QUESTION);
    s_signInActive = false;
    if (answer != IDYES)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_declinedAccounts.insert(LowerEmail(m_tokens.accountEmail));
        if (errorOut) *errorOut = LoadStr(IDS_AUTH_EXPIRED_DECLINED);
        return "";
    }
    std::string err;
    if (!LaunchInteractiveAuth(parent, &err))
    {
        if (errorOut) *errorOut = err.empty() ? std::string(LoadStr(IDS_AUTH_EXPIRED_DECLINED)) : err;
        return "";
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tokens.accessToken;
}

bool AuthManager::EnsureSignedIn(HWND hParent, SignInMode mode, std::string* errorOut)
{
    bool pending = false;
    bool declined = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_tokens.refreshToken.empty() || !m_tokens.accessToken.empty())
            return true;
        pending = m_reauthPending;
        declined = IsDeclinedLocked();
    }
    std::string notSignedIn = LoadStr(pending ? IDS_AUTH_EXPIRED_DECLINED : IDS_AUTH_NOT_SIGNED_IN);
    if (!IsMainThread())
    {
        if (errorOut) *errorOut = notSignedIn;
        return false;
    }
    switch (mode)
    {
    case SignInMode::Explicit:
        return LaunchInteractiveAuth(hParent, errorOut);

    case SignInMode::OpenFs:
        if (declined)
            break;
        if (pending)
            return !PromptReauth(errorOut).empty();
        return LaunchInteractiveAuth(hParent, errorOut);

    case SignInMode::Listing:
        if (pending && !declined)
            return !PromptReauth(errorOut).empty();
        break;
    }
    if (errorOut) *errorOut = notSignedIn;
    return false;
}

std::string AuthManager::GetValidAccessToken(std::string* errorOut)
{
    std::string existingToken;
    std::string refreshToken;
    std::string clientId;
    std::string clientSecret;

    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    {
        std::lock_guard<std::mutex> lock(m_mutex);

        // If access token is still valid with > 60s margin, return it
        if (!m_tokens.accessToken.empty() && m_tokens.expiresAt > (now + 60))
        {
            return m_tokens.accessToken;
        }

        refreshToken = m_tokens.refreshToken;
        clientId = m_clientId;
        clientSecret = m_clientSecret;
    }

    // Need refresh (network request performed WITHOUT holding mutex)
    if (!refreshToken.empty())
    {
        GDriveHttp::HttpClient http;
        std::string postBody = "client_id=" + GDriveHttp::HttpClient::UrlEncode(clientId);
        if (!clientSecret.empty())
        {
            postBody += "&client_secret=" + GDriveHttp::HttpClient::UrlEncode(clientSecret);
        }
        postBody += "&refresh_token=" + GDriveHttp::HttpClient::UrlEncode(refreshToken) +
                    "&grant_type=refresh_token";

        auto resp = http.Post(kTokenEndpoint, postBody, "application/x-www-form-urlencoded");
        if (!resp.success)
        {
            // HTTP 400 with invalid_grant also lands here: the body tells the grant is gone
            if (IsReauthRequired(resp.body))
                return ReauthAfterExpiry(refreshToken, errorOut);
            if (errorOut) *errorOut = "Token refresh HTTP request failed: " + resp.errorMessage;
            return "";
        }

        auto json = GDriveJson::Value::Parse(resp.body);
        if (!json.IsObject() || !json.Has("access_token"))
        {
            if (IsReauthRequired(resp.body))
                return ReauthAfterExpiry(refreshToken, errorOut);
            std::string errDesc = json.GetString("error_description", json.GetString("error", "Unknown token error"));
            if (errorOut) *errorOut = "Token refresh failed: " + errDesc;
            return "";
        }

        std::string newAccessToken = json.GetString("access_token");
        int expiresIn = json.GetInt("expires_in", 3600);

        now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_tokens.refreshToken == refreshToken)
            {
                m_tokens.accessToken = newAccessToken;
                m_tokens.expiresAt = now + expiresIn;
                return newAccessToken;
            }
        }
        // the account was switched (or re-signed in) during the refresh: this token belongs to the
        // previous session, so drop it and get one for the account that is active now
        return GetValidAccessToken(errorOut);
    }

    // no token: after an expiry detected on a worker thread the next main-thread call asks here
    if (IsMainThread())
    {
        bool pending = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            pending = m_reauthPending && !IsDeclinedLocked();
        }
        if (pending)
            return PromptReauth(errorOut);
    }
    if (errorOut && errorOut->empty())
    {
        bool pending = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            pending = m_reauthPending;
        }
        *errorOut = LoadStr(pending ? IDS_AUTH_EXPIRED_DECLINED : IDS_AUTH_NOT_SIGNED_IN);
    }
    return "";
}

bool AuthManager::RefreshAccessTokenInternal(std::string* errorOut)
{
    return !GetValidAccessToken(errorOut).empty();
}

std::string AuthManager::Base64UrlEncode(const unsigned char* data, size_t length)
{
    static const char base64_chars[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "abcdefghijklmnopqrstuvwxyz"
        "0123456789-_";

    std::string ret;
    int i = 0;
    int j = 0;
    unsigned char char_array_3[3];
    unsigned char char_array_4[4];

    while (length--)
    {
        char_array_3[i++] = *(data++);
        if (i == 3)
        {
            char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
            char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
            char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
            char_array_4[3] = char_array_3[2] & 0x3f;

            for (i = 0; (i < 4); i++)
                ret += base64_chars[char_array_4[i]];
            i = 0;
        }
    }

    if (i)
    {
        for (j = i; j < 3; j++)
            char_array_3[j] = '\0';

        char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
        char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
        char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
        char_array_4[3] = char_array_3[2] & 0x3f;

        for (j = 0; (j < i + 1); j++)
            ret += base64_chars[char_array_4[j]];
    }

    return ret;
}

std::string AuthManager::UrlDecode(const std::string& in)
{
    std::string out;
    out.reserve(in.length());
    for (size_t i = 0; i < in.length(); ++i)
    {
        if (in[i] == '%' && i + 2 < in.length())
        {
            int h1 = in[i + 1];
            int h2 = in[i + 2];
            auto hexVal = [](int c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int v1 = hexVal(h1);
            int v2 = hexVal(h2);
            if (v1 >= 0 && v2 >= 0)
            {
                out += static_cast<char>((v1 << 4) | v2);
                i += 2;
                continue;
            }
        }
        else if (in[i] == '+')
        {
            out += ' ';
            continue;
        }
        out += in[i];
    }
    return out;
}

std::string AuthManager::GenerateRandomString(size_t length)
{
    std::vector<unsigned char> randomBytes(length);
    HCRYPTPROV hProv = 0;
    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
    {
        CryptGenRandom(hProv, (DWORD)length, randomBytes.data());
        CryptReleaseContext(hProv, 0);
    }
    else
    {
        for (size_t i = 0; i < length; ++i)
            randomBytes[i] = (unsigned char)(rand() % 256);
    }
    return Base64UrlEncode(randomBytes.data(), randomBytes.size()).substr(0, length);
}

std::string AuthManager::ComputePkceChallenge(const std::string& verifier)
{
    unsigned char hash[32] = {0};
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;

    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
    {
        if (CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash))
        {
            CryptHashData(hHash, (const BYTE*)verifier.data(), (DWORD)verifier.length(), 0);
            DWORD hashLen = sizeof(hash);
            CryptGetHashParam(hHash, HP_HASHVAL, hash, &hashLen, 0);
            CryptDestroyHash(hHash);
        }
        CryptReleaseContext(hProv, 0);
    }

    return Base64UrlEncode(hash, sizeof(hash));
}

bool AuthManager::FetchUserInfo(const std::string& accessToken, std::string& email, std::string& name)
{
    GDriveHttp::HttpClient http;
    auto resp = http.Get("https://www.googleapis.com/drive/v3/about?fields=user", accessToken);
    if (resp.success)
    {
        auto json = GDriveJson::Value::Parse(resp.body);
        if (json.IsObject() && json.Has("user"))
        {
            const auto& user = json.GetObject("user");
            email = user.GetString("emailAddress");
            name = user.GetString("displayName");
            return true;
        }
    }
    return false;
}

bool AuthManager::LaunchInteractiveAuth(HWND hParent, std::string* errorOut)
{
    // the browser wait blocks the caller for up to 120 s; workers must never start it
    if (!IsMainThread())
    {
        if (errorOut) *errorOut = LoadStr(IDS_AUTH_NOT_SIGNED_IN);
        return false;
    }
    struct ActiveGuard
    {
        bool owner;
        ActiveGuard() : owner(!s_signInActive.exchange(true)) {}
        ~ActiveGuard()
        {
            if (owner)
                s_signInActive = false;
        }
    } activeGuard;
    if (!activeGuard.owner)
    {
        // the "sign in again?" question or another browser sign-in is open
        if (errorOut) *errorOut = LoadStr(IDS_AUTH_IN_PROGRESS);
        return false;
    }
    std::string clientId;
    std::string clientSecret;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_signInErrorReported = false; // a new attempt reports its own failure
        clientId = m_clientId;
        clientSecret = m_clientSecret;
    }

    if (clientId.empty())
    {
        if (errorOut) *errorOut = LoadStr(IDS_ERR_NO_CLIENT_ID);
        return false;
    }

    // Initialize Winsock
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        if (errorOut) *errorOut = "Failed to initialize Winsock";
        return false;
    }

    // Create IPv4 loopback listener
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET)
    {
        WSACleanup();
        if (errorOut) *errorOut = "Failed to create loopback socket";
        return false;
    }

    sockaddr_in service{};
    service.sin_family = AF_INET;
    service.sin_addr.s_addr = inet_addr("127.0.0.1");
    service.sin_port = 0; // OS picks free ephemeral port

    if (bind(listener, (SOCKADDR*)&service, sizeof(service)) == SOCKET_ERROR)
    {
        closesocket(listener);
        WSACleanup();
        if (errorOut) *errorOut = "Failed to bind loopback socket";
        return false;
    }

    int addrLen = sizeof(service);
    if (getsockname(listener, (SOCKADDR*)&service, &addrLen) == SOCKET_ERROR)
    {
        closesocket(listener);
        WSACleanup();
        if (errorOut) *errorOut = "Failed to get local port";
        return false;
    }

    int assignedPort = ntohs(service.sin_port);

    if (listen(listener, SOMAXCONN) == SOCKET_ERROR)
    {
        closesocket(listener);
        WSACleanup();
        if (errorOut) *errorOut = "Failed to listen on loopback socket";
        return false;
    }

    // PKCE parameters
    std::string codeVerifier = GenerateRandomString(64);
    std::string codeChallenge = ComputePkceChallenge(codeVerifier);
    std::string state = GenerateRandomString(32);
    std::string redirectUri = "http://127.0.0.1:" + std::to_string(assignedPort) + "/oauth2callback";

    // Build Google OAuth authorization URL
    std::string authUrl = "https://accounts.google.com/o/oauth2/v2/auth?"
                          "client_id=" + GDriveHttp::HttpClient::UrlEncode(clientId) +
                          "&redirect_uri=" + GDriveHttp::HttpClient::UrlEncode(redirectUri) +
                          "&response_type=code" +
                          "&scope=" + GDriveHttp::HttpClient::UrlEncode(kOAuthScope) +
                          "&code_challenge=" + GDriveHttp::HttpClient::UrlEncode(codeChallenge) +
                          "&code_challenge_method=S256" +
                          "&state=" + GDriveHttp::HttpClient::UrlEncode(state) +
                          "&access_type=offline" +
                          "&prompt=consent";

    // Open user's default browser
    std::wstring wUrl = GDriveHttp::HttpClient::Utf8ToWide(authUrl);
    HINSTANCE hInst = ShellExecuteW(hParent, L"open", wUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)hInst <= 32)
    {
        closesocket(listener);
        WSACleanup();
        if (errorOut) *errorOut = "Failed to launch default web browser";
        return false;
    }

    // Wait up to 120 s for the browser's redirect. SO_RCVTIMEO does not bound accept() on Windows, so
    // select() drives the wait; the browser may also open extra connections (pre-connect, favicon), which
    // are served or dropped while waiting for the request to /oauth2callback.
    const ULONGLONG deadline = GetTickCount64() + 120000;
    struct PendingClient
    {
        SOCKET sock;
        std::string data;
    };
    std::vector<PendingClient> clients;
    SOCKET clientSock = INVALID_SOCKET;
    std::string requestStr;
    while (clientSock == INVALID_SOCKET)
    {
        ULONGLONG nowTick = GetTickCount64();
        if (nowTick >= deadline)
            break;
        ULONGLONG left = deadline - nowTick;

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listener, &readSet);
        for (const PendingClient& c : clients)
            if (readSet.fd_count < FD_SETSIZE)
                FD_SET(c.sock, &readSet);
        timeval tv;
        tv.tv_sec = (long)(left / 1000);
        tv.tv_usec = (long)((left % 1000) * 1000);
        int sel = select(0, &readSet, NULL, NULL, &tv);
        if (sel <= 0)
            break; // timeout or socket error

        for (size_t i = 0; i < clients.size() && clientSock == INVALID_SOCKET;)
        {
            PendingClient& c = clients[i];
            if (!FD_ISSET(c.sock, &readSet))
            {
                i++;
                continue;
            }
            char chunk[2048];
            int got = recv(c.sock, chunk, sizeof(chunk), 0);
            if (got <= 0)
            {
                closesocket(c.sock);
                clients.erase(clients.begin() + i);
                continue;
            }
            c.data.append(chunk, got);
            if (c.data.find("\r\n\r\n") == std::string::npos && c.data.size() < 16384)
            {
                i++;
                continue;
            }
            // only the redirect carrying our own state ends the wait (also for error=...); anything
            // else, e.g. a stale or forged callback, gets 404 and the wait goes on
            if (c.data.compare(0, 20, "GET /oauth2callback?") == 0 && CallbackState(c.data) == state)
            {
                clientSock = c.sock;
                requestStr = c.data;
                clients.erase(clients.begin() + i);
                break;
            }
            static const char notFound[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(c.sock, notFound, (int)sizeof(notFound) - 1, 0);
            closesocket(c.sock);
            clients.erase(clients.begin() + i);
        }

        if (clientSock == INVALID_SOCKET && FD_ISSET(listener, &readSet))
        {
            SOCKET s = accept(listener, NULL, NULL);
            if (s != INVALID_SOCKET)
            {
                if (clients.size() < 32)
                    clients.push_back({s, std::string()});
                else
                    closesocket(s);
            }
        }
    }
    for (const PendingClient& c : clients)
        closesocket(c.sock);

    if (clientSock == INVALID_SOCKET)
    {
        closesocket(listener);
        WSACleanup();
        if (errorOut) *errorOut = LoadStr(IDS_AUTH_TIMEOUT);
        return false;
    }

    std::string authCode;
    std::string returnedState;
    std::string authError;

    // Parse query line: GET /oauth2callback?code=...&state=... HTTP/1.1
    size_t qPos = requestStr.find("GET /oauth2callback?");
    if (qPos != std::string::npos)
    {
        size_t endPos = requestStr.find(" HTTP/", qPos);
        if (endPos != std::string::npos)
        {
            std::string query = requestStr.substr(qPos + 20, endPos - (qPos + 20));
            std::istringstream ss(query);
            std::string param;
            while (std::getline(ss, param, '&'))
            {
                size_t eqPos = param.find('=');
                if (eqPos != std::string::npos)
                {
                    std::string k = param.substr(0, eqPos);
                    std::string v = param.substr(eqPos + 1);
                    if (k == "code") authCode = v;
                    else if (k == "state") returnedState = v;
                    else if (k == "error") authError = v;
                }
            }
        }
    }

    // Decode URL components
    authCode = UrlDecode(authCode);
    returnedState = UrlDecode(returnedState);

    // Send response HTML to browser
    std::string htmlBody;
    if (!authCode.empty() && (returnedState == state))
    {
        htmlBody = "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Open Salamander - Google Drive</title>"
                   "<style>body{font-family:Segoe UI,sans-serif;text-align:center;padding:50px;background:#f8f9fa;color:#333;}"
                   ".card{background:white;padding:30px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,0.1);display:inline-block;max-width:500px;}"
                   "h2{color:#1a73e8;margin-top:0;}p{font-size:16px;line-height:1.5;}</style></head>"
                   "<body><div class='card'>"
                   "<h2>&#x2705; Authentication Successful!</h2>"
                   "<p>You have successfully authorized Open Salamander to access Google Drive.</p>"
                   "<p><strong>You can close this tab and return to Salamander.</strong></p>"
                   "</div></body></html>";
    }
    else
    {
        htmlBody = "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Open Salamander - Error</title>"
                   "<style>body{font-family:Segoe UI,sans-serif;text-align:center;padding:50px;background:#f8f9fa;color:#333;}"
                   ".card{background:white;padding:30px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,0.1);display:inline-block;max-width:500px;}"
                   "h2{color:#d93025;margin-top:0;}p{font-size:16px;line-height:1.5;}</style></head>"
                   "<body><div class='card'>"
                   "<h2>&#x274C; Authentication Failed</h2>"
                   "<p>" + (authError.empty() ? std::string("State mismatch or invalid authorization code.")
                                              : HtmlEscape(UrlDecode(authError))) + "</p>"
                   "</div></body></html>";
    }

    std::string httpResponse = "HTTP/1.1 200 OK\r\n"
                               "Content-Type: text/html; charset=utf-8\r\n"
                               "Content-Length: " + std::to_string(htmlBody.length()) + "\r\n"
                               "Connection: close\r\n\r\n" + htmlBody;

    send(clientSock, httpResponse.data(), (int)httpResponse.length(), 0);
    closesocket(clientSock);
    closesocket(listener);
    WSACleanup();

    if (authCode.empty())
    {
        // e.g. error=access_denied when the user cancels on Google's consent page
        authError = UrlDecode(authError);
        char msg[1024];
        _snprintf_s(msg, _TRUNCATE, LoadStr(IDS_AUTH_DENIED), authError.empty() ? "?" : authError.c_str());
        if (errorOut) *errorOut = msg;
        return false;
    }

    if (returnedState != state)
    {
        if (errorOut) *errorOut = "OAuth state parameter mismatch (possible CSRF)";
        return false;
    }

    // Exchange auth code for tokens via HTTPS POST
    GDriveHttp::HttpClient http;
    std::string postBody = "client_id=" + GDriveHttp::HttpClient::UrlEncode(clientId);
    if (!clientSecret.empty())
    {
        postBody += "&client_secret=" + GDriveHttp::HttpClient::UrlEncode(clientSecret);
    }
    postBody += "&code=" + GDriveHttp::HttpClient::UrlEncode(authCode) +
                "&code_verifier=" + GDriveHttp::HttpClient::UrlEncode(codeVerifier) +
                "&grant_type=authorization_code" +
                "&redirect_uri=" + GDriveHttp::HttpClient::UrlEncode(redirectUri);

    auto tokenResp = http.Post(kTokenEndpoint, postBody, "application/x-www-form-urlencoded");
    if (!tokenResp.success)
    {
        if (errorOut) *errorOut = "Token exchange failed: " + tokenResp.errorMessage + " (body: " + tokenResp.body + ")";
        return false;
    }

    auto json = GDriveJson::Value::Parse(tokenResp.body);
    if (!json.IsObject() || !json.Has("access_token"))
    {
        std::string errDesc = json.GetString("error_description", json.GetString("error", "Unknown token error"));
        if (errorOut) *errorOut = "Token exchange failed: " + errDesc;
        return false;
    }

    std::string newAccessToken = json.GetString("access_token");
    std::string newRefreshToken = json.Has("refresh_token") ? json.GetString("refresh_token") : std::string();
    int expiresIn = json.GetInt("expires_in", 3600);

    // the user info request runs without the lock
    std::string email, name;
    bool haveUser = FetchUserInfo(newAccessToken, email, name);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tokens.accessToken = newAccessToken;
        if (!newRefreshToken.empty())
            m_tokens.refreshToken = newRefreshToken;
        auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        m_tokens.expiresAt = now + expiresIn;
        if (haveUser)
        {
            m_tokens.accountEmail = email;
            m_tokens.accountName = name;
        }
        OnSignedInLocked();
    }
    SaveTokens();

    return true;
}

void AuthManager::Logout()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string email = m_tokens.accountEmail;
    m_tokens = AuthTokens();
    m_reauthPending = false;

    if (!email.empty())
    {
        std::wstring wSafeKey = MakeSafeAccountKey(email);
        std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + wSafeKey;
        RegDeleteKeyW(HKEY_CURRENT_USER, accSubKey.c_str());
        GDriveCache::CacheManager::GetInstance().ClearDiskCache(email);
    }

    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS)
    {
        RegDeleteValueW(hKey, kRegValActiveAccount);
        RegDeleteValueW(hKey, kRegValRefreshToken);
        RegDeleteValueW(hKey, kRegValAccountEmail);
        RegDeleteValueW(hKey, kRegValAccountName);
        RegCloseKey(hKey);
    }
}

bool AuthManager::SaveTokens()
{
    // snapshot under the lock, registry I/O outside it
    AuthTokens tokens;
    std::string clientIdSnap;
    std::string clientSecretSnap;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        tokens = m_tokens;
        clientIdSnap = m_clientId;
        clientSecretSnap = m_clientSecret;
    }
    if (tokens.refreshToken.empty())
        return false;

    // Encrypt refresh token with Windows DPAPI
    std::vector<BYTE> encRefresh;
    if (!DpapiEncrypt(tokens.refreshToken, L"Google Drive Refresh Token", encRefresh))
    {
        return false;
    }

    std::vector<BYTE> encSecret;
    if (!clientSecretSnap.empty())
    {
        DpapiEncrypt(clientSecretSnap, L"Google Drive Client Secret", encSecret);
    }

    // 1. Save main plugin config (ClientId, EncryptedClientSecret, ActiveAccount)
    HKEY hKeyMain = NULL;
    DWORD disposition = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, NULL, 0, KEY_WRITE, NULL, &hKeyMain, &disposition) == ERROR_SUCCESS)
    {
        std::wstring wClientId = GDriveHttp::HttpClient::Utf8ToWide(clientIdSnap);
        RegSetValueExW(hKeyMain, kRegValClientId, 0, REG_SZ, (const BYTE*)wClientId.c_str(), (DWORD)(wClientId.length() + 1) * sizeof(wchar_t));

        if (!encSecret.empty())
        {
            RegSetValueExW(hKeyMain, kRegValEncryptedClientSecret, 0, REG_BINARY, encSecret.data(), (DWORD)encSecret.size());
            RegDeleteValueW(hKeyMain, kRegValClientSecret); // Remove legacy plaintext if present
        }

        if (!tokens.accountEmail.empty())
        {
            std::wstring wEmail = GDriveHttp::HttpClient::Utf8ToWide(tokens.accountEmail);
            RegSetValueExW(hKeyMain, kRegValActiveAccount, 0, REG_SZ, (const BYTE*)wEmail.c_str(), (DWORD)(wEmail.length() + 1) * sizeof(wchar_t));
        }

        RegCloseKey(hKeyMain);
    }

    // 2. Save under Accounts\<safe_email>
    if (!tokens.accountEmail.empty())
    {
        std::wstring wSafeKey = MakeSafeAccountKey(tokens.accountEmail);
        std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + wSafeKey;
        HKEY hKeyAcc = NULL;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, accSubKey.c_str(), 0, NULL, 0, KEY_WRITE, NULL, &hKeyAcc, &disposition) == ERROR_SUCCESS)
        {
            RegSetValueExW(hKeyAcc, kRegValRefreshToken, 0, REG_BINARY, encRefresh.data(), (DWORD)encRefresh.size());

            std::wstring wEmail = GDriveHttp::HttpClient::Utf8ToWide(tokens.accountEmail);
            RegSetValueExW(hKeyAcc, kRegValAccountEmail, 0, REG_SZ, (const BYTE*)wEmail.c_str(), (DWORD)(wEmail.length() + 1) * sizeof(wchar_t));

            if (!tokens.accountName.empty())
            {
                std::wstring wName = GDriveHttp::HttpClient::Utf8ToWide(tokens.accountName);
                RegSetValueExW(hKeyAcc, kRegValAccountName, 0, REG_SZ, (const BYTE*)wName.c_str(), (DWORD)(wName.length() + 1) * sizeof(wchar_t));
            }

            if (!clientIdSnap.empty())
            {
                std::wstring wCid = GDriveHttp::HttpClient::Utf8ToWide(clientIdSnap);
                RegSetValueExW(hKeyAcc, kRegValClientId, 0, REG_SZ, (const BYTE*)wCid.c_str(), (DWORD)(wCid.length() + 1) * sizeof(wchar_t));
            }

            if (!encSecret.empty())
            {
                RegSetValueExW(hKeyAcc, kRegValEncryptedClientSecret, 0, REG_BINARY, encSecret.data(), (DWORD)encSecret.size());
                RegDeleteValueW(hKeyAcc, kRegValClientSecret);
            }

            RegCloseKey(hKeyAcc);
        }

        GDriveCache::CacheManager::GetInstance().SetCurrentAccount(tokens.accountEmail);
    }

    return true;
}

bool AuthManager::LoadSavedTokens()
{
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    {
        return false;
    }

    // Read client ID if saved
    wchar_t szClientId[256] = {0};
    DWORD cbClientId = sizeof(szClientId);
    if (RegQueryValueExW(hKey, kRegValClientId, NULL, NULL, (LPBYTE)szClientId, &cbClientId) == ERROR_SUCCESS)
    {
        std::string loadedId = GDriveHttp::HttpClient::WideToUtf8(szClientId);
        if (!loadedId.empty())
            m_clientId = loadedId;
    }

    // Read client secret (try encrypted first, then fallback to plaintext)
    DWORD cbSecret = 0;
    if (RegQueryValueExW(hKey, kRegValEncryptedClientSecret, NULL, NULL, NULL, &cbSecret) == ERROR_SUCCESS && cbSecret > 0)
    {
        std::vector<BYTE> encSecret(cbSecret);
        if (RegQueryValueExW(hKey, kRegValEncryptedClientSecret, NULL, NULL, encSecret.data(), &cbSecret) == ERROR_SUCCESS)
        {
            std::string decSecret;
            if (DpapiDecrypt(encSecret.data(), cbSecret, decSecret) && !decSecret.empty())
            {
                m_clientSecret = decSecret;
            }
        }
    }
    else
    {
        wchar_t szClientSecret[256] = {0};
        DWORD cbClientSecret = sizeof(szClientSecret);
        if (RegQueryValueExW(hKey, kRegValClientSecret, NULL, NULL, (LPBYTE)szClientSecret, &cbClientSecret) == ERROR_SUCCESS)
        {
            std::string loadedSecret = GDriveHttp::HttpClient::WideToUtf8(szClientSecret);
            if (!loadedSecret.empty())
                m_clientSecret = loadedSecret;
        }
    }

    // Check ActiveAccount
    wchar_t szActiveAcc[256] = {0};
    DWORD cbActiveAcc = sizeof(szActiveAcc);
    std::string activeEmail;
    if (RegQueryValueExW(hKey, kRegValActiveAccount, NULL, NULL, (LPBYTE)szActiveAcc, &cbActiveAcc) == ERROR_SUCCESS)
    {
        activeEmail = GDriveHttp::HttpClient::WideToUtf8(szActiveAcc);
    }

    RegCloseKey(hKey);

    // If active account exists, load from Accounts\<safe_email>
    HKEY hKeyAcc = NULL;
    bool openedAccountKey = false;

    if (!activeEmail.empty())
    {
        std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + MakeSafeAccountKey(activeEmail);
        if (RegOpenKeyExW(HKEY_CURRENT_USER, accSubKey.c_str(), 0, KEY_READ, &hKeyAcc) == ERROR_SUCCESS)
        {
            openedAccountKey = true;
        }
    }

    // Fallback to main key for legacy configurations
    if (!openedAccountKey)
    {
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_READ, &hKeyAcc) != ERROR_SUCCESS)
        {
            return false;
        }
    }

    // Read account email and name
    wchar_t szEmail[256] = {0};
    DWORD cbEmail = sizeof(szEmail);
    if (RegQueryValueExW(hKeyAcc, kRegValAccountEmail, NULL, NULL, (LPBYTE)szEmail, &cbEmail) == ERROR_SUCCESS)
    {
        m_tokens.accountEmail = GDriveHttp::HttpClient::WideToUtf8(szEmail);
    }

    wchar_t szName[256] = {0};
    DWORD cbName = sizeof(szName);
    if (RegQueryValueExW(hKeyAcc, kRegValAccountName, NULL, NULL, (LPBYTE)szName, &cbName) == ERROR_SUCCESS)
    {
        m_tokens.accountName = GDriveHttp::HttpClient::WideToUtf8(szName);
    }

    // a known account without a refresh token (removed after it expired) asks to sign in again
    m_reauthPending = !m_tokens.accountEmail.empty() && m_tokens.refreshToken.empty();

    // Read encrypted refresh token
    DWORD cbData = 0;
    if (RegQueryValueExW(hKeyAcc, kRegValRefreshToken, NULL, NULL, NULL, &cbData) != ERROR_SUCCESS || cbData == 0)
    {
        RegCloseKey(hKeyAcc);
        return false;
    }

    std::vector<BYTE> encData(cbData);
    if (RegQueryValueExW(hKeyAcc, kRegValRefreshToken, NULL, NULL, encData.data(), &cbData) != ERROR_SUCCESS)
    {
        RegCloseKey(hKeyAcc);
        return false;
    }
    RegCloseKey(hKeyAcc);

    std::string decRefreshToken;
    if (!DpapiDecrypt(encData.data(), cbData, decRefreshToken))
    {
        return false;
    }

    m_tokens.refreshToken = decRefreshToken;
    m_reauthPending = m_tokens.refreshToken.empty() && !m_tokens.accountEmail.empty();

    if (!m_tokens.accountEmail.empty())
    {
        GDriveCache::CacheManager::GetInstance().SetCurrentAccount(m_tokens.accountEmail);
        GDriveCache::CacheManager::GetInstance().LoadFromDisk();
    }

    return !m_tokens.refreshToken.empty();
}

std::vector<AccountProfile> AuthManager::GetAccounts()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<AccountProfile> accounts;

    HKEY hKeyAccounts = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegAccountsSubKey, 0, KEY_READ, &hKeyAccounts) == ERROR_SUCCESS)
    {
        wchar_t subKeyName[256] = {0};
        DWORD index = 0;
        DWORD nameLen = sizeof(subKeyName) / sizeof(subKeyName[0]);

        while (RegEnumKeyExW(hKeyAccounts, index, subKeyName, &nameLen, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        {
            std::wstring fullSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + subKeyName;
            HKEY hKeyItem = NULL;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, fullSubKey.c_str(), 0, KEY_READ, &hKeyItem) == ERROR_SUCCESS)
            {
                AccountProfile profile;
                wchar_t szVal[256] = {0};
                DWORD cbVal = sizeof(szVal);

                if (RegQueryValueExW(hKeyItem, kRegValAccountEmail, NULL, NULL, (LPBYTE)szVal, &cbVal) == ERROR_SUCCESS)
                {
                    profile.email = GDriveHttp::HttpClient::WideToUtf8(szVal);
                }

                cbVal = sizeof(szVal);
                if (RegQueryValueExW(hKeyItem, kRegValAccountName, NULL, NULL, (LPBYTE)szVal, &cbVal) == ERROR_SUCCESS)
                {
                    profile.displayName = GDriveHttp::HttpClient::WideToUtf8(szVal);
                }

                cbVal = sizeof(szVal);
                if (RegQueryValueExW(hKeyItem, kRegValClientId, NULL, NULL, (LPBYTE)szVal, &cbVal) == ERROR_SUCCESS)
                {
                    profile.clientId = GDriveHttp::HttpClient::WideToUtf8(szVal);
                }

                DWORD cbSec = 0;
                if (RegQueryValueExW(hKeyItem, kRegValEncryptedClientSecret, NULL, NULL, NULL, &cbSec) == ERROR_SUCCESS && cbSec > 0)
                {
                    std::vector<BYTE> encSec(cbSec);
                    if (RegQueryValueExW(hKeyItem, kRegValEncryptedClientSecret, NULL, NULL, encSec.data(), &cbSec) == ERROR_SUCCESS)
                    {
                        DpapiDecrypt(encSec.data(), cbSec, profile.clientSecret);
                    }
                }
                else
                {
                    cbVal = sizeof(szVal);
                    if (RegQueryValueExW(hKeyItem, kRegValClientSecret, NULL, NULL, (LPBYTE)szVal, &cbVal) == ERROR_SUCCESS)
                    {
                        profile.clientSecret = GDriveHttp::HttpClient::WideToUtf8(szVal);
                    }
                }

                if (!profile.email.empty())
                {
                    profile.isActive = (_stricmp(profile.email.c_str(), m_tokens.accountEmail.c_str()) == 0);
                    accounts.push_back(profile);
                }

                RegCloseKey(hKeyItem);
            }

            index++;
            nameLen = sizeof(subKeyName) / sizeof(subKeyName[0]);
        }
        RegCloseKey(hKeyAccounts);
    }

    if (accounts.empty() && !m_tokens.accountEmail.empty() && !m_tokens.refreshToken.empty())
    {
        AccountProfile prof;
        prof.email = m_tokens.accountEmail;
        prof.displayName = m_tokens.accountName;
        prof.clientId = m_clientId;
        prof.clientSecret = m_clientSecret;
        prof.isActive = true;
        accounts.push_back(prof);
    }

    return accounts;
}

bool AuthManager::SwitchAccount(const std::string& email)
{
    if (email.empty()) return false;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (_stricmp(email.c_str(), m_tokens.accountEmail.c_str()) == 0)
        {
            return true; // already active
        }
    }

    // Save tokens of active account first
    SaveTokens();

    std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + MakeSafeAccountKey(email);
    HKEY hKeyAcc = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, accSubKey.c_str(), 0, KEY_READ, &hKeyAcc) != ERROR_SUCCESS)
    {
        return false;
    }

    std::string newEmail, newName, newRefreshToken, newClientId, newClientSecret;

    wchar_t szBuf[256] = {0};
    DWORD cbBuf = sizeof(szBuf);
    if (RegQueryValueExW(hKeyAcc, kRegValAccountEmail, NULL, NULL, (LPBYTE)szBuf, &cbBuf) == ERROR_SUCCESS)
    {
        newEmail = GDriveHttp::HttpClient::WideToUtf8(szBuf);
    }

    cbBuf = sizeof(szBuf);
    if (RegQueryValueExW(hKeyAcc, kRegValAccountName, NULL, NULL, (LPBYTE)szBuf, &cbBuf) == ERROR_SUCCESS)
    {
        newName = GDriveHttp::HttpClient::WideToUtf8(szBuf);
    }

    cbBuf = sizeof(szBuf);
    if (RegQueryValueExW(hKeyAcc, kRegValClientId, NULL, NULL, (LPBYTE)szBuf, &cbBuf) == ERROR_SUCCESS)
    {
        newClientId = GDriveHttp::HttpClient::WideToUtf8(szBuf);
    }

    DWORD cbSec = 0;
    if (RegQueryValueExW(hKeyAcc, kRegValEncryptedClientSecret, NULL, NULL, NULL, &cbSec) == ERROR_SUCCESS && cbSec > 0)
    {
        std::vector<BYTE> encSec(cbSec);
        if (RegQueryValueExW(hKeyAcc, kRegValEncryptedClientSecret, NULL, NULL, encSec.data(), &cbSec) == ERROR_SUCCESS)
        {
            DpapiDecrypt(encSec.data(), cbSec, newClientSecret);
        }
    }
    else
    {
        cbBuf = sizeof(szBuf);
        if (RegQueryValueExW(hKeyAcc, kRegValClientSecret, NULL, NULL, (LPBYTE)szBuf, &cbBuf) == ERROR_SUCCESS)
        {
            newClientSecret = GDriveHttp::HttpClient::WideToUtf8(szBuf);
        }
    }

    DWORD cbData = 0;
    if (RegQueryValueExW(hKeyAcc, kRegValRefreshToken, NULL, NULL, NULL, &cbData) == ERROR_SUCCESS && cbData > 0)
    {
        std::vector<BYTE> encData(cbData);
        if (RegQueryValueExW(hKeyAcc, kRegValRefreshToken, NULL, NULL, encData.data(), &cbData) == ERROR_SUCCESS)
        {
            DpapiDecrypt(encData.data(), cbData, newRefreshToken);
        }
    }
    RegCloseKey(hKeyAcc);

    // an account whose expired token was removed can still be selected; the next opening asks to sign in
    if (newRefreshToken.empty() && newEmail.empty())
    {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_declinedAccounts.erase(LowerEmail(newEmail)); // explicit choice: ask again for this account
        m_reauthPending = newRefreshToken.empty();
        m_signInErrorReported = false;
        m_tokens.accountEmail = newEmail;
        m_tokens.accountName = newName;
        m_tokens.refreshToken = newRefreshToken;
        m_tokens.accessToken = "";
        m_tokens.expiresAt = 0;
        if (!newClientId.empty()) m_clientId = newClientId;
        if (!newClientSecret.empty()) m_clientSecret = newClientSecret;
    }

    // Set ActiveAccount in registry
    HKEY hKeyMain = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_WRITE, &hKeyMain) == ERROR_SUCCESS)
    {
        std::wstring wEmail = GDriveHttp::HttpClient::Utf8ToWide(newEmail);
        RegSetValueExW(hKeyMain, kRegValActiveAccount, 0, REG_SZ, (const BYTE*)wEmail.c_str(), (DWORD)(wEmail.length() + 1) * sizeof(wchar_t));
        RegCloseKey(hKeyMain);
    }

    // Switch persistent cache
    GDriveCache::CacheManager::GetInstance().SwitchAccount(newEmail);

    // Refresh token for the new account
    if (!newRefreshToken.empty())
        GetValidAccessToken();

    return true;
}

bool AuthManager::AddAccount(HWND hParent, std::string* errorOut)
{
    return LaunchInteractiveAuth(hParent, errorOut);
}

bool AuthManager::SaveAccountKeys(const std::string& email, const std::string& clientId, const std::string& clientSecret)
{
    std::vector<BYTE> encSec;
    if (!clientSecret.empty())
    {
        DpapiEncrypt(clientSecret, L"Google Drive Client Secret", encSec);
    }

    if (email.empty())
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_clientId = clientId;
        m_clientSecret = clientSecret;
        HKEY hKeyMain = NULL;
        DWORD disp = 0;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, NULL, 0, KEY_WRITE, NULL, &hKeyMain, &disp) == ERROR_SUCCESS)
        {
            std::wstring wCid = GDriveHttp::HttpClient::Utf8ToWide(clientId);
            RegSetValueExW(hKeyMain, kRegValClientId, 0, REG_SZ, (const BYTE*)wCid.c_str(), (DWORD)(wCid.length() + 1) * sizeof(wchar_t));

            if (!encSec.empty())
            {
                RegSetValueExW(hKeyMain, kRegValEncryptedClientSecret, 0, REG_BINARY, encSec.data(), (DWORD)encSec.size());
                RegDeleteValueW(hKeyMain, kRegValClientSecret);
            }
            else
            {
                RegDeleteValueW(hKeyMain, kRegValEncryptedClientSecret);
                RegDeleteValueW(hKeyMain, kRegValClientSecret);
            }
            RegCloseKey(hKeyMain);
        }
        return true;
    }

    std::wstring wSafeKey = MakeSafeAccountKey(email);
    std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + wSafeKey;
    HKEY hKeyAcc = NULL;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, accSubKey.c_str(), 0, NULL, 0, KEY_WRITE, NULL, &hKeyAcc, &disp) == ERROR_SUCCESS)
    {
        std::wstring wCid = GDriveHttp::HttpClient::Utf8ToWide(clientId);
        RegSetValueExW(hKeyAcc, kRegValClientId, 0, REG_SZ, (const BYTE*)wCid.c_str(), (DWORD)(wCid.length() + 1) * sizeof(wchar_t));

        if (!encSec.empty())
        {
            RegSetValueExW(hKeyAcc, kRegValEncryptedClientSecret, 0, REG_BINARY, encSec.data(), (DWORD)encSec.size());
            RegDeleteValueW(hKeyAcc, kRegValClientSecret);
        }
        else
        {
            RegDeleteValueW(hKeyAcc, kRegValEncryptedClientSecret);
            RegDeleteValueW(hKeyAcc, kRegValClientSecret);
        }
        RegCloseKey(hKeyAcc);
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (_stricmp(email.c_str(), m_tokens.accountEmail.c_str()) == 0)
        {
            m_clientId = clientId;
            m_clientSecret = clientSecret;
        }
    }

    HKEY hKeyMain = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, NULL, 0, KEY_WRITE, NULL, &hKeyMain, &disp) == ERROR_SUCCESS)
    {
        std::wstring wCid = GDriveHttp::HttpClient::Utf8ToWide(clientId);
        RegSetValueExW(hKeyMain, kRegValClientId, 0, REG_SZ, (const BYTE*)wCid.c_str(), (DWORD)(wCid.length() + 1) * sizeof(wchar_t));

        if (!encSec.empty())
        {
            RegSetValueExW(hKeyMain, kRegValEncryptedClientSecret, 0, REG_BINARY, encSec.data(), (DWORD)encSec.size());
            RegDeleteValueW(hKeyMain, kRegValClientSecret);
        }
        else
        {
            RegDeleteValueW(hKeyMain, kRegValEncryptedClientSecret);
            RegDeleteValueW(hKeyMain, kRegValClientSecret);
        }
        RegCloseKey(hKeyMain);
    }

    return true;
}

bool AuthManager::RemoveAccount(const std::string& email)
{
    if (email.empty()) return false;

    std::wstring accSubKey = std::wstring(kRegAccountsSubKey) + L"\\" + MakeSafeAccountKey(email);
    RegDeleteKeyW(HKEY_CURRENT_USER, accSubKey.c_str());

    GDriveCache::CacheManager::GetInstance().ClearDiskCache(email);

    bool wasActive = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        wasActive = (_stricmp(email.c_str(), m_tokens.accountEmail.c_str()) == 0);
        if (wasActive)
        {
            m_tokens = AuthTokens();
        }
    }

    auto remaining = GetAccounts();
    if (!remaining.empty())
    {
        if (wasActive)
        {
            SwitchAccount(remaining[0].email);
        }
    }
    else
    {
        Logout();
    }

    return true;
}

} // namespace GDriveAuth
