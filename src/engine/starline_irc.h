#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// IRC notification sound trigger condition bitmask (multi-select)
#define IRC_SND_ALL_MSG    (1u << 0) // 普通消息 (所有新消息)
#define IRC_SND_MENTION_ME (1u << 1) // @提到我
#define IRC_SND_REPLY_ME   (1u << 2) // 引用回复我
#define IRC_SND_ADMIN      (1u << 3) // 管理员消息
#define IRC_SND_EMOJI      (1u << 4) // 包含 Emoji
#define IRC_SND_DEFAULT_MASK (IRC_SND_ALL_MSG | IRC_SND_MENTION_ME | IRC_SND_REPLY_ME | IRC_SND_ADMIN | IRC_SND_EMOJI)

struct IrcChatMessage {
    long long id;
    char username[36];
    char ign[36];
    char role[20];
    char timestamp[12];
    char reply_user[36];
    char reply_preview[96];
    char body[420];
    int is_admin;
    int is_self;
    int mentions_me;
    int replies_me;
    int has_emoji;
};

struct IrcOnlineUser {
    char username[36];
    char ign[36];
    char role[20];
    int is_admin;
};

struct IrcSettings {
    unsigned char sound_enabled;
    unsigned char mute_when_gui_open;
    unsigned char show_timestamps;
    unsigned char show_online_panel;
    unsigned char popup_alerts;       // top-left HUD notification popup on new IRC message
    unsigned int sound_mask;
    float sound_volume;               // 0.0f .. 1.0f
    float popup_duration;             // seconds (default 6.0f, range 2.0f .. 15.0f)
};

// Lifecycle & legacy Nametag / IGN sync hooks
void StarlineIrc_Init(void);
void StarlineIrc_Shutdown(void);
bool StarlineIrc_SendChat(const char *text);
void StarlineIrc_ReportIGN(const char *ign);
bool StarlineIrc_FindUser(const char *ign, char *out_user, int *out_is_admin);
bool StarlineIrc_PollIncomingChat(char *out_buf, int max_len);
void StarlineIrc_Tick(void *jvm, void *player);

// Session identity & avatar path
const char *Starline_GetSessionUsername(void);
const char *Starline_GetSessionRole(void);
const char *Starline_GetSessionAvatarPath(void);
void Starline_RefreshSessionConfig(void);

// ClickGUI IRC Chat, Online List, Avatars, Settings & Notification Sound
bool StarlineIrc_IsConnected(void);
bool StarlineIrc_SendMessage(const char *body, const char *reply_user, const char *reply_preview);
int StarlineIrc_CopyMessages(IrcChatMessage *out, int max_count);
unsigned int StarlineIrc_GetMsgRevision(void);
int StarlineIrc_CopyOnlineUsers(IrcOnlineUser *out, int max_count);
int StarlineIrc_GetOnlineCount(void);
int StarlineIrc_GetUnreadCount(void);
void StarlineIrc_ClearUnread(void);
void StarlineIrc_SetUiOpenState(int gui_open, int on_irc_tab);

void StarlineIrc_GetSettings(IrcSettings *out);
void StarlineIrc_SetSettings(const IrcSettings *in);
void StarlineIrc_PlayNotificationSound(float volume, int force_test);

// Remote user avatar lazy fetch (returns libc_malloc'd PNG copy when ready; caller must libc_free)
void StarlineIrc_RequestUserAvatar(const char *username, const char *ign);
bool StarlineIrc_CopyUserAvatarPng(const char *username, unsigned char **out_buf, int *out_len);

#ifdef __cplusplus
}
#endif
