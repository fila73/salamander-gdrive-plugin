# Privacy Policy

**Google Drive Plugin for Open Salamander** ("the plugin")
Developer: fila73 (https://github.com/fila73)
Last updated: 3 December 2026

## 1. What the plugin is

The plugin is free, open-source software (GPL) that runs **entirely on your own Windows computer**, inside the Open Salamander / Open Samandarin file manager. It lets you browse, upload, download and manage files in **your own** Google Drive.

**The developer does not operate any server, backend or cloud service for the plugin.** The plugin talks directly from your computer to Google's APIs. The developer never receives, sees, stores or processes your Google account data or your files.

## 2. Data the plugin accesses

When you sign in with your Google account and grant permission, the plugin accesses through the Google Drive API:

- your Google account e-mail address and display name (to label the account in the plugin),
- the names, metadata and contents of files and folders in your Google Drive and Shared Drives,
- your storage quota (to show free space).

The plugin requests the OAuth scope `https://www.googleapis.com/auth/drive` (full access to Drive). This is needed because the plugin works as a full file manager: it must list, read, create, rename, move, upload, download and delete any file you choose to work with.

## 3. How the data is used

The data is used **only** to provide the features you invoke in the plugin: browsing folders, viewing, uploading, downloading, renaming, creating folders and deleting files. It is not used for advertising, profiling, analytics, or any other purpose, and it is not sold or shared with anyone.

## 4. What is stored on your computer

Everything below stays on your computer, under your Windows user profile:

- **OAuth refresh token** – encrypted with Windows DPAPI (bound to your Windows user account). Used to stay signed in without asking you again. If Google rejects it (expired or revoked), the plugin deletes it.
- **Account entry** – your account's e-mail address and display name, stored in the registry under `HKEY_CURRENT_USER\Software\Altap\Salamander\Plugins\gdrive\Accounts\<e-mail>`. The key name is the e-mail address with `@`, `.`, `:`, `/` and `\` replaced by `_`, and the active account's e-mail is also stored as the value `ActiveAccount`. The entry is removed when you remove the account.
- **OAuth client ID and client secret** – the credentials of the Google Cloud project that **you** create and enter in the plugin's configuration; stored locally in your user's registry settings. The client secret is encrypted with Windows DPAPI (bound to your Windows user account) and never stored as plain text; a plain-text value left by an older version is encrypted and removed when the plugin loads or saves its configuration.
- **Metadata cache** – a file `cache_<e-mail>.bin` in `%APPDATA%\Open Salamander\plugins\gdrive\`, where `<e-mail>` is your account's e-mail address with `@`, `.`, `:`, `/` and `\` replaced by `_` (for example `cache_jane_doe_gmail_com.bin`). It holds folder listings so browsing is fast. You can delete it at any time.
- **Temporary files** – when you view or open a remote file, a temporary copy may be created by the plugin or the file manager in a temporary folder on your computer.
- **Optional diagnostic log** – `gdrive_debug.log` in the same `%APPDATA%` plugin folder, written only if file logging is enabled for troubleshooting.

None of this is transmitted to the developer or to any third party other than Google as described below.

## 5. Who the data is shared with

The plugin communicates only with Google (`accounts.google.com`, `oauth2.googleapis.com`, `www.googleapis.com`) to authenticate and to perform the operations you request. No data is sent to the developer or any other third party. The plugin contains no telemetry, analytics or advertising components.

## 6. Google API Services User Data Policy

The plugin's use and transfer of information received from Google APIs adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## 7. Retention and deletion

- To sign out and remove your tokens, remove the account in the plugin's configuration dialog. You can delete the cache file and temporary files manually.
- You can revoke the plugin's access to your Google account at any time at https://myaccount.google.com/permissions .
- Because the developer holds no copy of your data, there is nothing for the developer to delete.

## 8. Children

The plugin is not directed at children and does not knowingly collect any data from anyone.

## 9. Changes

If this policy changes, the new version will be published at this address with an updated date.

## 10. Contact

Questions: open an issue at https://github.com/fila73/salamander-gdrive-plugin/issues
