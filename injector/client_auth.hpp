#pragma once

#include <string>
#include <vector>

namespace StarlineAuth {

// 硬编码云端服务器地址与端口（不再通过 ini 修改）
constexpr const char *SERVER_HOST = "154.12.90.5";
constexpr int SERVER_PORT = 8080;

struct AuthConfig {
    std::string host = SERVER_HOST;
    int port = SERVER_PORT;
    std::string username;
    std::string password;
    std::string version = "1.0.0";
};

struct AuthResult {
    bool success = false;
    std::string session_token;
    std::string username;
    std::string role;
    std::string expires_at;
    std::string error_message;
};

// 获取本机硬件特征指纹 (HWID)
std::string GetHardwareId();

// 账号密码合并编码为单一持久化 Token
std::string EncodeCredentialToken(const std::string &username, const std::string &password);

// 从持久化 Token 中解析出账号和密码
bool DecodeCredentialToken(const std::string &token, std::string &out_username, std::string &out_password);

// 保存/读取/清除本地 Token（保存至可执行程序同级或工作目录的 starline_token.dat）
bool SaveToken(const std::string &token);
std::string LoadSavedToken();
void ClearSavedToken();

// 向 Starline Server 请求客户端鉴权
AuthResult Authenticate(const AuthConfig &config);

// 凭 sessionToken 单次下载 DLL 文件到本地临时目录
bool DownloadClientDll(const std::string &session_token, std::string &out_dll_path, std::string &error);

// 写入给 DLL 核心读取的会话文件 (%TEMP%\starline_session.ini)
bool WriteSessionConfig(const std::string &session_token, const std::string &username);

// 启动后台定时心跳守护线程
void StartHeartbeat(const std::string &session_token);

// 停止心跳守护线程
void StopHeartbeat();

} // namespace StarlineAuth
