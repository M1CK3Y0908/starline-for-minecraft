#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <functional>

namespace starline {

struct HandshakeInfo {
    std::string status = "OFFLINE";
    std::string dll_version = "1.0.14";
    std::vector<std::string> supported_versions;
    std::string changelog;
    bool online = false;
};

struct AuthResp {
    bool ok = false;
    std::string session_token;
    std::string jwt_token;
    std::string username;
    std::string role = "USER";
    std::string expires_at;
    std::string error;
};

struct HwidProfile {
    bool ok = false;
    bool is_bound = false;
    bool can_unbind = false;
    std::string next_unbind_time;
    std::string error;
};

struct AvatarImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba; // 4 bytes per pixel
    bool valid() const { return width > 0 && height > 0 && rgba.size() == (size_t)width * height * 4; }
};

struct McProcess {
    DWORD pid = 0;
    std::string title;
    bool injected = false;
};

struct LoaderPrefs {
    bool auto_inject = false;
    bool minimize_on_inject = false;
};

using ProgressCallback = std::function<void(int percent, const std::string &status)>;

// HWID, local credential token, & loader preferences persistence
std::string GetHardwareId();
std::string EncodeCredentialToken(const std::string &user, const std::string &pass);
bool DecodeCredentialToken(const std::string &token, std::string &out_user, std::string &out_pass);
bool SaveCredentialToken(const std::string &token);
bool LoadCredentialToken(std::string &out_token);
void ClearCredentialToken();
bool LoadLoaderPrefs(LoaderPrefs &out_prefs);
void SaveLoaderPrefs(const LoaderPrefs &prefs);
bool CopyTextToClipboard(HWND owner, const std::string &text);

// Remaining time formatting (UTF-8 Chinese)
bool FormatRemainingTime(const std::string &expires_at, std::string &out_text);

// Server REST APIs (154.12.90.5:8080)
bool ApiHandshake(HandshakeInfo &out_info);
bool ApiAuth(const std::string &username, const std::string &password, const std::string &hwid, AuthResp &out_resp);
bool ApiWebLogin(const std::string &username, const std::string &password, std::string &out_jwt, std::string &out_err);
bool ApiRegister(const std::string &username, const std::string &password, std::string &out_err);
bool ApiCardActivate(const std::string &session_token, const std::string &card_key, std::string &out_expires, std::string &out_err);
bool ApiChangePassword(const std::string &session_token, const std::string &old_pass, const std::string &new_pass, std::string &out_err);
bool ApiHeartbeat(const std::string &session_token, std::string &out_expires, std::string &out_err);
bool ApiGetHwidProfile(const std::string &jwt_token, HwidProfile &out_profile);
bool ApiResetHwid(const std::string &username, const std::string &password, std::string &io_jwt, std::string &out_msg, std::string &out_err);

// Avatar loading, cropping/resizing to 128x128 RGBA, saving to %APPDATA%\Starline + %TEMP%\starline_avatar.png,
// and syncing session.ini for live ClickGUI header display
bool LoadAvatarForUser(const std::string &username, AvatarImage &out_img);
bool UploadAndSaveAvatar(const std::string &username, const std::string &session_token,
                         const std::wstring &src_image_path, AvatarImage &out_img, std::string &out_err);
bool WriteSessionFiles(const std::string &session_token, const std::string &username);

// Game process detection & DLL download + injection
DWORD FindMinecraftProcess(std::string &out_name);
void EnumMinecraftProcesses(std::vector<McProcess> &out_procs);
bool DownloadAndInject(DWORD pid, const std::string &session_token, const std::string &username,
                       const ProgressCallback &cb, std::string &out_err);

// Open native Windows image file picker dialog
bool OpenAvatarFileDialog(HWND owner, std::wstring &out_path);

} // namespace starline
