// SPDX-FileCopyrightText: 2026 fila73
// SPDX-FileContributor: Inspired by Red Salamander
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <memory>
#include <mutex>
#include <cstdint>
#include <set>
#include <vector>
#include <windows.h>

namespace GDriveAuth
{

constexpr const char* kDefaultClientId = "";
constexpr const char* kDefaultClientSecret = "";
constexpr const char* kOAuthScope = "https://www.googleapis.com/auth/drive";
constexpr const char* kTokenEndpoint = "https://oauth2.googleapis.com/token";

struct AuthTokens
{
    std::string accessToken;
    std::string refreshToken;
    int64_t expiresAt = 0; // Unix timestamp in seconds
    std::string accountEmail;
    std::string accountName;
};

struct AccountProfile
{
    std::string email;
    std::string displayName;
    std::string clientId;
    std::string clientSecret;
    bool isActive = false;
};

// Who asks for a signed-in session (decides whether a browser sign-in may start).
enum class SignInMode
{
    Explicit, // user command (Open Google Drive, Add Account): always signs in, clears a decline
    OpenFs,   // panel opens the file system: first sign-in, or asks once after expiry
    Listing   // panel listing/refresh: never starts the browser on its own, may only ask after expiry
};

class AuthManager
{
public:
    static std::string UrlDecode(const std::string& in);
    // Windows DPAPI (current user) protection for secrets stored in the registry
    static bool ProtectSecret(const std::string& plainText, std::vector<BYTE>& outBytes);
    static bool UnprotectSecret(const BYTE* data, DWORD size, std::string& outPlainText);
    static AuthManager& GetInstance();

    // Salamander's main thread (captured at plugin entry); prompts and browser sign-in run only there.
    static void SetMainThreadId(DWORD id);
    static bool IsMainThread();

    // Makes sure a session exists according to 'mode'; on failure sets errorOut and returns false.
    bool EnsureSignedIn(HWND hParent, SignInMode mode, std::string* errorOut);
    // TRUE the first time after a sign-in failure/decline (so a refresh loop shows the error only once).
    bool ShouldReportSignInError();

    void Initialize(const std::string& customClientId = "", const std::string& customClientSecret = "");
    bool IsAuthenticated();
    std::string GetValidAccessToken(std::string* errorOut = nullptr);

    bool LaunchInteractiveAuth(HWND hParent, std::string* errorOut = nullptr);
    void Logout();

    // Multi-account management
    std::vector<AccountProfile> GetAccounts();
    bool SwitchAccount(const std::string& email);
    bool RemoveAccount(const std::string& email);
    bool AddAccount(HWND hParent, std::string* errorOut = nullptr);
    bool SaveAccountKeys(const std::string& email, const std::string& clientId, const std::string& clientSecret);

    bool LoadSavedTokens();
    bool SaveTokens();

    const std::string& GetClientId() const { return m_clientId; }
    void SetClientId(const std::string& id);
    std::string GetClientSecret() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_clientSecret;
    }
    void SetClientSecret(const std::string& secret);

    const AuthTokens& GetTokens() const { return m_tokens; }
    std::string GetAccountDisplay() const;

private:
    AuthManager();
    ~AuthManager();

    std::string m_clientId;
    std::string m_clientSecret;
    AuthTokens m_tokens;
    mutable std::mutex m_mutex;
    std::set<std::string> m_declinedAccounts; // lower-case e-mails whose re-sign-in prompt the user declined
    bool m_reauthPending = false;             // active account is known but its refresh token is gone
    bool m_signInErrorReported = false;

    std::string ReauthAfterExpiry(const std::string& deadRefreshToken, std::string* errorOut);
    std::string PromptReauth(std::string* errorOut);
    bool IsDeclinedLocked() const;
    void OnSignedInLocked();
    bool RefreshAccessTokenInternal(std::string* errorOut = nullptr);
    // HTTP only: does not touch m_tokens and must be called without m_mutex held
    static bool FetchUserInfo(const std::string& accessToken, std::string& email, std::string& name);

    static std::string GenerateRandomString(size_t length);
    static std::string ComputePkceChallenge(const std::string& verifier);
    static std::string Base64UrlEncode(const unsigned char* data, size_t length);
};

} // namespace GDriveAuth
