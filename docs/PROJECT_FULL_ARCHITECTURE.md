# Starline 全栈项目核心架构与技术全景实现文档

> **文档版本**: 1.0.0 (Production Master)  
> **更新时间**: 2026-11-24  
> **覆盖范围**: IRC 实时同步网络、Qt 现代化注入器、全量 API 协议与连接链路、Spring Boot 3 后端核心、Web 前端控制台、Native 核心动态链接库 (DLL)、生产部署与运维实践。

---

## 目录 (Table of Contents)

- [1. 项目总体架构与交互蓝图 (System Architecture Blueprint)](#1-项目总体架构与交互蓝图-system-architecture-blueprint)
  - [1.1 总体拓扑架构](#11-总体拓扑架构)
  - [1.2 全链路业务生命周期时序](#12-全链路业务生命周期时序)
  - [1.3 代码工程目录结构总览](#13-代码工程目录结构总览)
- [2. Qt 6.6.3 现代化注入器系统 (Injector Architecture)](#2-qt-663-现代化注入器系统-injector-architecture)
  - [2.1 界面系统与交互设计规范](#21-界面系统与交互设计规范)
  - [2.2 本地凭据持久化与混淆算法](#22-本地凭据持久化与混淆算法)
  - [2.3 硬件指纹 (HWID) 采集与防伪验证](#23-硬件指纹-hwid-采集与防伪验证)
  - [2.4 目标游戏进程智能发现与状态检测](#24-目标游戏进程智能发现与状态检测)
  - [2.5 安全下载、会话写入与内存加载链路](#25-安全下载会话写入与内存加载链路)
  - [2.6 后台心跳保活守护机制](#26-后台心跳保活守护机制)
- [3. 网络通信协议与全量 API 规范 (Protocols & API Specifications)](#3-网络通信协议与全量-api-规范-protocols--api-specifications)
  - [3.1 通信协议矩阵与基础约定](#31-通信协议矩阵与基础约定)
  - [3.2 客户端专属接口 (Client APIs)](#32-客户端专属接口-client-apis)
  - [3.3 业务与前端管理接口 (Web REST APIs)](#33-业务与前端管理接口-web-rest-apis)
- [4. IRC 实时即时通讯与同步引擎 (IRC Real-time Synchronization Engine)](#4-irc-实时即时通讯与同步引擎-irc-real-time-synchronization-engine)
  - [4.1 核心设计理念与长连接拓扑](#41-核心设计理念与长连接拓扑)
  - [4.2 Native DLL 侧 WinHTTP WebSocket 实现](#42-native-dll-侧-winhttp-websocket-实现)
  - [4.3 服务端会话管理与安全轮询调度器](#43-服务端会话管理与安全轮询调度器)
  - [4.4 WebSocket 消息协议帧定义 (WsMessageType)](#44-websocket-消息协议帧定义-wsmessagetype)
  - [4.5 游戏内 HUD / 聊天框无缝渲染与输入捕获](#45-游戏内-hud--聊天框无缝渲染与输入捕获)
  - [4.6 Web 端管理员监控终端与运维广播](#46-web-端管理员监控终端与运维广播)
- [5. Spring Boot 3 后端服务架构 (Backend Service & Security)](#5-spring-boot-3-后端服务架构-backend-service--security)
  - [5.1 架构分层设计](#51-架构分层设计)
  - [5.2 数据库 Schema 完整定义 (SQLite DDL)](#52-数据库-schema-完整定义-sqlite-ddl)
  - [5.3 核心业务组件与业务逻辑](#53-核心业务组件与业务逻辑)
  - [5.4 多维安全防御体系](#54-多维安全防御体系)
- [6. Web 前端管理后台与用户门户 (Frontend Applications)](#6-web-前端管理后台与用户门户-frontend-applications)
  - [6.1 架构设计理念与技术选型](#61-架构设计理念与技术选型)
  - [6.2 页面拓扑与功能矩阵](#62-页面拓扑与功能矩阵)
  - [6.3 核心通用通信模块 (`api.js` & `ws.js`)](#63-核心通用通信模块-apijs--wsjs)
- [7. Native 核心动态链接库 (`StarlineNative.dll` Architecture)](#7-native-核心动态链接库-starlinenativedll-architecture)
  - [7.1 核心生命周期与模块化架构](#71-核心生命周期与模块化架构)
  - [7.2 JNI 反射桥接与内存实体访问层](#72-jni-反射桥接与内存实体访问层)
  - [7.3 NanoVG 矢量图形引擎与 OpenGL 挂钩](#73-nanovg-矢量图形引擎与-opengl-挂钩)
  - [7.4 核心功能实现深度拆解](#74-核心功能实现深度拆解)
- [8. 生产部署、运维与环境配置 (Production Deployment & Operations)](#8-生产部署运维与环境配置-production-deployment--operations)
  - [8.1 服务器拓扑与环境基线](#81-服务器拓扑与环境基线)
  - [8.2 Nginx 生产反向代理与 WebSocket 升级配置](#82-nginx-生产反向代理与-websocket-升级配置)
  - [8.3 Systemd 生产守护服务单元配置](#83-systemd-生产守护服务单元配置)
  - [8.4 本地全栈编译与发布流水线](#84-本地全栈编译与发布流水线)
  - [8.5 运维排错与常见故障自愈手册](#85-运维排错与常见故障自愈手册)

---

## 1. 项目总体架构与交互蓝图 (System Architecture Blueprint)

### 1.1 总体拓扑架构

Starline 是一个高度协同的企业级客户端-服务端混合架构项目，涵盖原生 C++17 客户端核心、Qt 6 跨平台桌面注入器、基于 Spring Boot 3 的云端中枢服务，以及纯原生轻量化 Web 前端管理与用户门户。

```mermaid
flowchart TB
    subgraph ClientHost["用户客户端宿主环境 (Windows 10/11 x64)"]
        subgraph InjectorApp["Starline.exe (Qt 6.6.3 GUI 注入器)"]
            UI["无边框现代暗色 GUI (StarlineWindow)"]
            TokenMgr["持久化凭证管理 (starline_token.dat)"]
            HWID["硬件指纹生成器 (VolumeID + PCName SHA-256)"]
            ProcScanner["游戏进程发现器 (EnumProcessModules / LWJGL)"]
            Downloader["DLL 鉴权下载器 (WinHTTP)"]
            Loader["远程内存加载引擎 (VirtualAllocEx / LoadLibraryW)"]
            HeartbeatTh["后台心跳维持守护线程 (30s 轮询)"]
        end

        subgraph GameProcess["Minecraft 1.8.9 进程 (javaw.exe)"]
            JVM["JVM 运行环境 (Java HotSpot 64-Bit)"]
            subgraph NativeDLL["StarlineNative.dll (In-Process Native Core)"]
                JNIBridge["JNI 反射与直接内存访问层"]
                ModManager["模块管理器与事件总线"]
                CombatMods["战斗模块 (Backtrack / AimAssist / Reach / Velocity)"]
                MoveMods["移动模块 (Sprint / NoSlow / Strafe / SafeWalk)"]
                VisualMods["视觉模块 (PlayerESP / BlockESP / Chams / HUD)"]
                UtilMods["实用工具 (AutoWho / BedWars / SkyWars / Timer)"]
                RenderPipeline["NanoVG / OpenGL 状态拦截与渲染管线"]
                IRCEngine["WinHTTP 原生 WebSocket IRC 客户端"]
            end
        end
    end

    subgraph CloudServer["云端服务器环境 (Ubuntu 24.04 LTS @ 154.12.90.5)"]
        Nginx["Nginx 反向代理网关 (Port 80 -> 8080 / Static Web)"]
        
        subgraph Backend["Spring Boot 3.2.4 后端中枢 (Port 8080)"]
            AuthCtrl["客户端鉴权控制器 (/api/client/auth)"]
            HeartbeatCtrl["心跳保活控制器 (/api/client/heartbeat)"]
            DownloadCtrl["动态鉴权分发控制器 (/api/client/download/dll)"]
            WebAuthCtrl["Web 鉴权与卡密控制器 (/api/auth, /api/card)"]
            AdminCtrl["管理员管控控制器 (/api/admin/*)"]
            
            subgraph WSModules["WebSocket 实时通讯子系统"]
                ClientWSH["客户端端点 (/ws/client)"]
                AdminWSH["管理员大厅端点 (/ws/admin/chat)"]
                SessionMgr["WebSocket 会话管理器 (SessionManager)"]
                AuthScheduler["定时安全扫描器 (15s 心跳 / 5m 鉴权)"]
            end
            
            subgraph SecuritySystem["安全防御体系"]
                RateLimiter["IP 级滑动窗口防爆破限流器"]
                JwtAuth["JWT / Token 拦截校验器"]
                RoleGuard["RBAC 权限守卫 (@RequireRole)"]
            end
            
            SQLite[("SQLite 3 嵌入式高可靠数据库 (starline.db)")]
        end

        subgraph Frontend["Web 控制台前端 (/opt/starline/frontend)"]
            UserPortal["用户自服务门户 (user/index.html)"]
            AdminDashboard["管理员大屏 (admin/index.html)"]
            AdminChatMonitor["管理员 IRC 实时监控 (admin/chat.html)"]
        end
    end

    %% 关联拓扑
    UI --> TokenMgr
    UI --> ProcScanner
    TokenMgr --> HWID
    UI --> Downloader
    Downloader -->|HTTP POST 鉴权 / GET 下载| AuthCtrl
    Downloader -->|下载 DLL 临时文件| Loader
    Loader -->|写入远程内存并执行| JVM
    JVM --> NativeDLL
    HeartbeatTh -->|HTTP POST 心跳维持| HeartbeatCtrl
    
    IRCEngine <-->|WebSocket 双向全双工通讯| ClientWSH
    AdminChatMonitor <-->|WebSocket 监控连接| AdminWSH
    UserPortal -->|RESTful API| WebAuthCtrl
    AdminDashboard -->|RESTful API| AdminCtrl

    ClientWSH <--> SessionMgr
    AdminWSH <--> SessionMgr
    AuthScheduler --> SessionMgr
    AuthScheduler --> SQLite
    
    Backend --> SQLite
```

---

### 1.2 全链路业务生命周期时序

以下序列图详尽展示了用户从启动注入器，到登录鉴权、注入游戏、建立 IRC 双向通信，直至服务端进行动态安全复查的完整过程：

```mermaid
sequenceDiagram
    autonumber
    actor User as 用户
    participant Injector as Starline 注入器 (Qt6)
    participant Backend as Spring Boot 后端 (154.12.90.5)
    participant Game as 目标游戏 (Minecraft javaw.exe)
    participant DLL as StarlineNative.dll
    participant AdminWeb as 管理员监控后台

    Note over User,Injector: 阶段 1: 客户端启动与身份认证
    User->>Injector: 启动 Starline.exe
    Injector->>Injector: 读取本地 starline_token.dat
    alt 存在已保存 Token
        Injector->>Injector: 解码 Token 还原用户名/密码
    else 无本地 Token
        User->>Injector: 手动输入账号密码并点击登录
    end
    Injector->>Injector: 采集硬件特征生成 HWID 哈希
    Injector->>Backend: POST /api/client/auth (username, password, hwid, version)
    Backend->>Backend: 检查 IP 频次、校验密码哈希、匹配 HWID 绑定、校验到期时间
    Backend-->>Injector: 200 OK (sessionToken, role, expiresAt)
    Injector->>Injector: 保存混淆 Token，切换至 Dashboard 页面

    Note over Injector,Game: 阶段 2: 进程探测与安全动态注入
    loop 每 1000ms 扫描一次进程
        Injector->>Injector: 扫描系统进程，匹配 "LWJGL" / "Minecraft"
    end
    Injector->>Injector: 成功探测到目标 PID
    User->>Injector: 点击 "INJECT STARLINE"
    Injector->>Backend: GET /api/client/download/dll?token=sessionToken
    Backend->>Backend: 验证 sessionToken 真实性与时效性
    Backend-->>Injector: 200 OK 二进制流 (StarlineNative.dll)
    Injector->>Injector: 写入 %TEMP%\StarlineNative.dll
    Injector->>Injector: 写入 %TEMP%\starline_session.ini (保存 sessionToken, username)
    Injector->>Game: OpenProcess -> VirtualAllocEx -> WriteProcessMemory -> CreateRemoteThread(LoadLibraryW)
    Injector->>Injector: 启动后台心跳守护线程 (每 30 秒 POST /api/client/heartbeat)

    Note over Game,Backend: 阶段 3: DLL 核心初始化与 IRC 网络握手
    Game->>DLL: DllMain (DLL_PROCESS_ATTACH)
    DLL->>DLL: 初始化内存挂钩、解析 JNI 符号表、创建 IRC 工作线程
    DLL->>DLL: 读取 %TEMP%\starline_session.ini 获取凭证
    DLL->>Backend: 建立 WebSocket 连接: ws://154.12.90.5:8080/ws/client?token=sessionToken
    Backend->>Backend: 校验 Token，注册至 WebSocketSessionManager (同账号互踢旧连接)
    Backend-->>DLL: 下发 AUTH_OK, IRC_ONLINE (在线列表), CHAT_HISTORY (最近50条消息)
    Backend-->>AdminWeb: 广播用户上线事件 (IRC_JOIN)

    Note over DLL,AdminWeb: 阶段 4: 游戏内即时通讯与实时同步
    DLL->>DLL: 游戏每 Tick 获取当前玩家 IGN (如 Player_1)
    DLL->>Backend: 发送 IRC_UPDATE (上报 IGN 与当前连入的服务器 IP)
    User->>Game: 输入聊天指令: .irc 大家好！
    DLL->>Backend: 发送 CHAT_SEND (content: "大家好！")
    Backend->>Backend: 持久化保存至 chat_messages 表
    Backend-->>DLL: 全网广播 CHAT_MESSAGE
    Backend-->>AdminWeb: 实时推送消息到管理员大厅
    DLL->>DLL: 拦截并格式化: §7IRC-(§bUSER§7)(§bPlayer§7)：§f大家好！
    DLL->>Game: 注入到 Minecraft 聊天渲染队列

    Note over Backend,DLL: 阶段 5: 云端周期性安全复查与主动踢除
    loop 每 15 秒检查心跳 / 每 5 分钟全量安全复查
        Backend->>Backend: 扫描在线 Session，核验用户是否被封禁/卡密是否过期/HWID 是否变动
        alt 用户被管理员封禁或到期
            Backend-->>DLL: 下发 IRC_KICK 消息帧 ("账号已被封禁")
            Backend->>DLL: 关闭 WebSocket 连接 (POLICY_VIOLATION)
            DLL->>DLL: 卸载核心功能，终止通信
        end
    end
```

---

### 1.3 代码工程目录结构总览

整个 Starline 系统由两大顶级工程构成，分别承担 Native 客户端/注入器与云端后端/前端中枢职能：

```
D:\porjet\
├── Starline\                                # 客户端与注入器主工程
│   ├── CMakeLists.txt                    # Native DLL 与构建根配置
│   ├── build.ps1                         # 全栈一键构建自动化脚本
│   ├── build_qt_injector.bat             # Qt 6 注入器编译构建脚本
│   ├── dist\                             # 生产打包发布目录
│   │   ├── Starline.exe                    # Qt 6 现代化无边框注入器
│   │   ├── StarlineNative.dll              # 编译输出的核心游戏动态链接库
│   │   ├── starline_token.dat              # 客户端自动持久化的加密凭据
│   │   └── *.dll / plugins / platforms   # Qt 6.6.3 动态运行依赖运行时
│   ├── docs\                             # 技术与架构设计文档
│   │   ├── PROJECT_FULL_ARCHITECTURE.md  # 【本文档】全局系统技术架构文档
│   │   ├── engine.md                     # JNI 引擎与基础机制说明
│   │   ├── logic.md                      # 功能逻辑实现审计
│   │   └── global-symbol-map.json        # Minecraft 1.8.9 符号地址混淆映射表
│   ├── injector\                         # 注入器源码目录
│   │   ├── CMakeLists.txt                # Qt6 注入器专用 CMake 构建工程
│   │   ├── main_qt.cpp                   # Qt 应用程序入口点
│   │   ├── client_auth.hpp / .cpp        # 客户端鉴权、HWID 生成、Token 编解码、心跳维持
│   │   ├── inject.hpp                    # 进程查找与注入抽象接口
│   │   ├── inject_windows.cpp            # Windows 原生 VirtualAllocEx/CreateRemoteThread 注入
│   │   └── ui\                           # 现代暗色图形界面实现
│   │       ├── StarlineWindow.h / .cpp     # 无边框窗口、页面堆叠、登录与监控交互控制器
│   │       └── style.h                   # QSS 样式表与调色板定义 (Starline 橙黑主题)
│   └── src\                              # Native DLL 核心源码
│       ├── engine\                       # 核心底层引擎
│       │   ├── starline_irc.h / .cpp       # WinHTTP 原生 WebSocket IRC 客户端网络引擎
│       │   ├── jni\                      # Java 本地接口 (JNI) 交互与符号钩子
│       │   ├── gui\                      # NanoVG / ImGui 界面布局与字体解析
│       │   └── protected\                # 内存补丁与挂钩保护层
│       ├── logic\                        # 游戏功能模块具体实现
│       │   ├── combat\                   # 战斗类 (Backtrack 回溯与碰撞箱渲染, AimAssist, Reach 等)
│       │   ├── move\                     # 移动类 (Sprint, NoSlow, Strafe, SafeWalk 等)
│       │   ├── visual\                   # 视觉类 (PlayerESP, BlockESP, Chams, NameTags 等)
│       │   └── utility\                  # 实用工具类 (AutoWho, BedWars 床位防护, SkyWars 等)
│       └── platform\win\entry.cpp        # DLL 入口点 (DllMain)
│
└── Starline server\                        # 云端管理中枢工程
    ├── backend\                          # Spring Boot 3 服务端工程
    │   ├── pom.xml                       # Maven 依赖定义 (Spring 3.2.4, Java 21, SQLite JDBC)
    │   └── src\main\java\com\starline\server\
    │       ├── StarlineServerApplication.java # 服务端主启动类
    │       ├── config\                   # 全局配置 (AppConstants, JdbcConfig, WebMvc, WebSocket)
    │       ├── controller\               # 控制器层 (ClientAuth, Download, CardKey, AdminChat 等)
    │       ├── model\                    # 数据传输对象 (DTO)、实体类 (Entity)、响应对象 (VO)
    │       ├── repository\               # 数据访问层 (基于 JdbcTemplate 的高性能 CRUD)
    │       ├── security\                 # 安全核心 (BCryptUtil, JwtUtil, LoginRateLimiter, @RequireRole)
    │       ├── service\                  # 业务逻辑服务层 (ClientService, UserService, ChatService 等)
    │       └── websocket\                # 实时通信组件 (ClientWebSocketHandler, SessionManager, Scheduler)
    ├── frontend\                         # Web 原生轻量化前端工程
    │   ├── login.html / register.html    # 登录 / 注册入口
    │   ├── user\index.html               # 普通用户仪表盘 (订阅到期、卡密充值、HWID 解绑、客户端下载)
    │   ├── admin\index.html              # 管理员监控大屏 (用户/卡密/版本/日志全局管理)
    │   ├── admin\chat.html               # 管理员 IRC 实时全域监控控制台
    │   ├── css\style.css                 # 现代化极简暗黑风格设计样式表
    │   └── js\api.js / ws.js             # 统一封装的 Fetch API 客户端与 WebSocket 断线重连客户端
    └── storage\                          # 云端运行时持久化存储
        ├── starline.db                     # SQLite 数据库文件
        └── releases\                     # 编译发布文件包与动态下发的 DLL 存储池
```

---

## 2. Qt 6.6.3 现代化注入器系统 (Injector Architecture)

### 2.1 界面系统与交互设计规范

注入器是面向最终用户的第一道门面，采用 **Qt 6.6.3 (MSVC 2019 64-bit)** 框架进行构建，彻底摆脱了传统的控制台黑框与低质感 Win32 原生控件。

```
+---------------------------------------------------------------------------------+
|  [S] STARLINE INJECTOR  v1.0.0                      HOST: 154.12.90.5:8080  [-] [X]|
+---------------------------------------------------------------------------------+
|                                                                                 |
|  [ PAGE 0: 登录认证视图 ]                                                       |
|  +---------------------------------------------------------------------------+  |
|  |  USERNAME:    [ admin                                             ]       |  |
|  |  PASSWORD:    [ ....................                              ]       |  |
|  |  [X] Remember Token on this device (Save to starline_token.dat)             |  |
|  |  [                      LOGIN & AUTHENTICATE                      ]       |  |
|  |  Status: Authenticating with cloud server...                              |  |
|  +---------------------------------------------------------------------------+  |
|                                                                                 |
|  ================================== OR =======================================  |
|                                                                                 |
|  [ PAGE 1: 监控与注入控制台视图 ]                                               |
|  +---------------------------------------------------------------------------+  |
|  |  USER: xing_diao [ADMIN]           EXPIRES: 2029-12-31 23:59:59  [LOGOUT] |  |
|  +---------------------------------------------------------------------------+  |
|  |  TARGET PROCESS STATUS:                                                   |  |
|  |  [OK] Minecraft 1.8.9 Detected!  PID: 14208  Module: lwjgl64.dll           |  |
|  +---------------------------------------------------------------------------+  |
|  |  [ ] Auto-Inject when game process starts                                 |  |
|  |  [=========================== INJECT STARLINE =============================]  |  |
|  |  Progress: [====================================] 100% Ready              |  |
|  +---------------------------------------------------------------------------+  |
|  |  TERMINAL LOGS:                                                           |  |
|  |  [14:20:01] [AUTH] Authenticated successfully as xing_diao (Role: ADMIN)    |  |
|  |  [14:20:02] [DISCOVERY] Found target game process javaw.exe (PID: 14208)  |  |
|  |  [14:20:05] [INJECT] Downloading native runtime from cloud...             |  |
|  |  [14:20:06] [INJECT] Injected StarlineNative.dll successfully!              |  |
|  +---------------------------------------------------------------------------+  |
+---------------------------------------------------------------------------------+
```

- **无边框窗口 (Frameless Window)**: 通过设置 `Qt::FramelessWindowHint` 移除系统默认厚重边框，重写 `mousePressEvent`、`mouseMoveEvent`、`mouseReleaseEvent` 实现全标题栏任意区域流畅拖拽。
- **视觉主题 (Visual Identity)**: 严格遵循 Starline 标志性视觉规范：
  - 主品牌色：Starline 橙 (`#FF6B00`)，高亮悬停色 (`#FF8533`)，按压反馈色 (`#E05E00`)。
  - 背景调色：主体底色深炭灰 (`#0F1015`)，卡片容器底色 (`#161822`)，边框分割线 (`#232634`)。
  - 文字配色：主标题与正文纯白 (`#FFFFFF`)，次要说明与占位符灰 (`#8A8F9D`)。
- **双页面平滑切换 (QStackedWidget)**:
  - **Index 0 (Login Page)**: 提供用户名密码输入框、记住凭证勾选框、错误提示状态标签。
  - **Index 1 (Dashboard Page)**: 呈现当前登录用户信息（账号、角色权限徽章、到期时间）、目标游戏进程探测卡片（动态刷新 PID 与状态图标）、一键注入按钮、注入进度条与原生终端日志控件。

---

### 2.2 本地凭据持久化与混淆算法

为实现用户无感自动登录且不暴露明文账号密码，注入器抛弃了传统脆弱的 `.ini` 明文配置文件，采用特有的**异或掩码混淆 + Base64 编码方案**：

```cpp
// 摘自 injector/client_auth.cpp
static const uint8_t TOKEN_XOR_KEY[] = {
    0x53, 0x6C, 0x69, 0x6E, 0x6B, 0x79, 0x5F, 0x4B, 
    0x65, 0x79, 0x5F, 0x32, 0x30, 0x32, 0x36, 0x21
}; // "Starline_Key_2026!"

std::string EncodeCredentialToken(const std::string &username, const std::string &password) {
    std::string raw = username + "\t" + password;
    std::string masked = raw;
    for (size_t i = 0; i < raw.size(); i++) {
        masked[i] = raw[i] ^ TOKEN_XOR_KEY[i % sizeof(TOKEN_XOR_KEY)];
    }
    return "STRTK_" + Base64Encode(masked);
}
```

- **凭证存储路径**: `starline_token.dat`，优先保存在当前可执行文件所在目录，其次写入系统临时目录 `%TEMP%\starline_token.dat`。
- **自动登录流程**:
  1. 窗口构建初始化时调用 `attemptAutoLoginWithToken()`。
  2. 探测到有效 `STRTK_` 开头的 Token 后，调用 `DecodeCredentialToken` 解析出用户名与密码。
  3. 静默在后台发起 `POST /api/client/auth` 认证。若成功直接切换到 Dashboard 并打印欢迎日志；若凭据已过期或服务端拒绝，则清空持久化文件并停留在登录页。

---

### 2.3 硬件指纹 (HWID) 采集与防伪验证

为保障商业权益并落实“一机一码”安全策略，注入器在客户端采集底层硬件不可变特征并哈希化：

1. **卷序列号 (Volume Serial Number)**: 调用 Windows API `GetVolumeInformationW(L"C:\\", ...)` 获取系统根目录所在物理磁盘的 Volume Serial Number（例如 `0x1B2C3D4E`）。
2. **计算机标识 (Computer Name)**: 调用 `GetComputerNameW` 获取系统计算机名称。
3. **合成指纹哈希**:
   $$\text{Raw HWID} = \text{ComputerName} + \text{"-"} + \text{Hex}(\text{VolumeSerialNumber})$$
   $$\text{HWID\_HASH} = \text{SHA-256}(\text{Raw HWID})$$
4. **服务端防伪校验规则**:
   - 若用户数据库中的 `hwid_hash` 字段为 `NULL`，则当前请求的 `hwid_hash` 将自动绑定为该用户的唯一设备。
   - 若用户已有绑定记录，且传入的 `hwid_hash` 与数据库记录不一致，服务端直接拒绝鉴权并返回错误码 `2002: 硬件特征不匹配，请前往用户后台进行换绑`。

---

### 2.4 目标游戏进程智能发现与状态检测

在 [injector/inject_windows.cpp](file:///d:/porjet/Starline/injector/inject_windows.cpp) 中，注入器通过 `QTimer` 以 1000ms 频率异步执行 `Injector::FindMinecraft()`：

```cpp
// 摘自 injector/inject_windows.cpp
unsigned long Injector::FindMinecraft() {
    // 1. 优先通过窗口句柄枚举 (匹配 LWJGL 经典窗口类名)
    HWND hwnd = FindWindowA("LWJGL", nullptr);
    if (!hwnd) hwnd = FindWindowA("GLFW30", nullptr);
    if (hwnd) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) return pid;
    }

    // 2. 遍历进程快照 (CreateToolhelp32Snapshot)
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    // 遍历比对: javaw.exe / java.exe / minecraft.exe / HMCL.exe
    // 3. 打开进程查询模块列表: 验证是否已加载 lwjgl64.dll 或 lwjgl.dll
    ...
}
```

- **防误判机制**: 很多开发环境会常驻 `javaw.exe`（如 IDEA、后台服务），注入器在打开进程句柄后会调用 `EnumProcessModules` 检查目标进程是否加载了 `lwjgl64.dll` 或 `lwjgl.dll`，确保 100% 精准锁定 Minecraft 游戏进程。
- **自动注入联动 (Auto-Inject)**: 用户可在界面勾选“游戏启动时自动注入”，一旦轮询器捕获到进程上线且当前未注入，即刻触发注入流水线。

---

### 2.5 安全下载、会话写入与内存加载链路

点击 `INJECT STARLINE` 后，注入器依次执行如下四步装载流程：

1. **动态鉴权下载**:
   - 携带 `sessionToken` 发送 `GET /api/client/download/dll?token=...`。
   - 数据流直写系统临时目录 `%TEMP%\StarlineNative.dll`。
2. **生成 DLL 运行时会话配置文件**:
   - 创建 `%TEMP%\starline_session.ini`，内容为：
     ```ini
     token=<SESSION_TOKEN>
     user=<USERNAME>
     ```
   - 此文件设为隐藏属性，专供即将被注入的 `StarlineNative.dll` 启动读取其网络身份。
3. **跨进程远程线程注入**:
   ```cpp
   HANDLE hProcess = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
   void *pRemotePath = VirtualAllocEx(hProcess, NULL, pathLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
   WriteProcessMemory(hProcess, pRemotePath, dllPathW, pathLen, NULL);
   HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0, 
       (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), 
       pRemotePath, 0, NULL);
   WaitForSingleObject(hThread, 5000);
   VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
   ```
4. **清理痕迹**:
   - 注入成功后，临时目录中的 DLL 文件与配置文件句柄即刻由加载器标记清理，防止被第三方外部工具逆向抓取。

---

### 2.6 后台心跳保活守护机制

注入完成后，注入器并不会直接退出，而是常驻后台并启动 `StartHeartbeat(session_token)` 独立线程：

- **心跳频率**: 每 30 秒执行一次 `POST /api/client/heartbeat`。
- **下行控制感知**: 服务端在心跳响应中返回状态字段；若管理员在后台执行了强制下线或封禁，响应体包含 `force_exit: true`，注入器将弹窗告警并主动终止运行。
- **超时保护**: 若心跳连续 3 次连接服务器失败（网络彻底中断超过 90 秒），注入器将终止后台维持，保护客户端安全。

---

## 3. 网络通信协议与全量 API 规范 (Protocols & API Specifications)

### 3.1 通信协议矩阵与基础约定

Starline 采用两套网络通信通道协同工作：
- **HTTP/1.1 RESTful APIs**: 用于无状态的鉴权、卡密激活、用户管理、文件二进制分发与定时心跳。统一数据格式采用 JSON，字符编码强制为 `UTF-8`。
- **WebSocket 全双工长连接**: 路径为 `/ws/client`（客户端）与 `/ws/admin/chat`（管理员监控）。用于低延迟即时通讯、在线列表同步、服务器坐标动态更新与即时踢出指令广播。

**统一响应结构体 (`ApiResponse<T>`)**:
```json
{
  "code": 200,
  "message": "success",
  "data": { ... }
}
```

| 状态码 (Code) | 描述 (Message) | 场景与业务含义 |
| :--- | :--- | :--- |
| `200` | `success` | 操作成功，`data` 承载业务数据 |
| `1001` | `参数校验未通过` | 入参缺失、格式不合规或非法字符 |
| `2001` | `账号或密码错误` | 登录鉴权失败 |
| `2002` | `硬件指纹不匹配` | HWID 与绑定的设备不一致 |
| `2003` | `账号已过期` | 用户订阅服务时间已到达截止期 |
| `2004` | `账号已被系统封禁` | 用户被列入黑名单或禁用状态 |
| `4001` | `未登录或凭证无效` | 请求头缺少有效 JWT 或 Token 已失效 |
| `4003` | `权限不足，禁止访问`| 普通用户尝试请求 `@RequireRole("ADMIN")` 接口 |
| `5000` | `系统内部异常` | 数据库读写或未捕获的运行时异常 |

---

### 3.2 客户端专属接口 (Client APIs)

#### 1. 客户端登录与机器指纹验证
- **路径**: `POST /api/client/auth`
- **说明**: 注入器启动时的登录鉴权接口。
- **请求体**:
  ```json
  {
    "username": "xing_diao",
    "password": "Password123!",
    "hwid": "d41d8cd98f00b204e9800998ecf8427e1b2c3d4e5f6a7b8c9d0e1f2a3b4c5d6e",
    "version": "1.0.0"
  }
  ```
- **成功响应 (200 OK)**:
  ```json
  {
    "code": 200,
    "message": "登录成功",
    "data": {
      "sessionToken": "d3b07384d113edec49eaa6238ad5ff00",
      "username": "xing_diao",
      "role": "ADMIN",
      "expiresAt": "2029-12-31 23:59:59"
    }
  }
  ```

#### 2. 客户端定时心跳保活
- **路径**: `POST /api/client/heartbeat`
- **说明**: 注入器注入游戏后每 30 秒上报一次。
- **请求体**:
  ```json
  {
    "sessionToken": "d3b07384d113edec49eaa6238ad5ff00"
  }
  ```
- **成功响应 (200 OK)**:
  ```json
  {
    "code": 200,
    "message": "heartbeat ok",
    "data": {
      "active": true,
      "force_exit": false
    }
  }
  ```

#### 3. 动态鉴权分发核心 DLL
- **路径**: `GET /api/client/download/dll?token={sessionToken}`
- **说明**: 注入器下载最新版 `StarlineNative.dll` 二进制文件。
- **响应头**:
  ```http
  Content-Type: application/octet-stream
  Content-Disposition: attachment; filename="StarlineNative.dll"
  Content-Length: 2459136
  ```

---

### 3.3 业务与前端管理接口 (Web REST APIs)

#### 1. 用户认证与自服务模块
- `POST /api/auth/login`: Web 控制台登录，返回包含 `userId`、`role` 的标准 Bearer JWT Token。
- `POST /api/auth/register`: 注册新账号，默认到期时间为当前时间戳（需充值卡密激活）。
- `POST /api/auth/change-password`: 用户修改自身密码，要求校验原密码哈希。
- `POST /api/card/activate`: 用户充值卡密。系统自动累加订阅时长至 `expires_at`。
- `POST /api/user/unbind-hwid`: 用户自主解除绑定的硬件指纹。

#### 2. 管理员全域控制模块 (要求 `@RequireRole("ADMIN")`)
- `GET /api/admin/users`: 分页查询全量用户列表，支持按用户名、角色、状态筛选。
- `POST /api/admin/users/adjust`: 调整指定用户状态（封禁/解封、调整到期时间、重置解绑次数）。
- `POST /api/card/generate`: 批量生成指定天数的充值卡密。
- `GET /api/stat/overview`: 获取服务器全局仪表盘统计（注册总量、今日活跃、实时在线、剩余卡密）。
- `POST /api/admin/chat/broadcast`: 向全服游戏内所有在线玩家强制广播系统通知。

---

## 4. IRC 实时即时通讯与同步引擎 (IRC Real-time Synchronization Engine)

### 4.1 核心设计理念与长连接拓扑

Starline IRC (Internet Relay Chat) 是贯穿 Native DLL 客户端、Spring Boot 后端以及 Web 管理控制台的实时消息总线。它具备以下关键特性：
1. **全域互通**: 游戏内玩家可以通过聊天栏直接跨服交流，管理员在 Web 后台可实时监控与介入。
2. **低侵入、零依赖**: Native DLL 不依赖臃肿的第三方通信库（如 boost::beast 或 libcurl），而是纯调用 Windows 系统内置的 `winhttp.dll` 实现标准 WebSocket。
3. **身份权威化**: 服务端统一校验角色权限；管理员发送的消息在所有玩家屏幕上自动标红加亮 (`§c`)，普通用户标青 (`§b`)，杜绝客户端伪造管理员身份。

---

### 4.2 Native DLL 侧 WinHTTP WebSocket 实现

在 [src/engine/starline_irc.cpp](file:///d:/porjet/Starline/src/engine/starline_irc.cpp) 中，DLL 内部实现了一套微秒级自旋锁保护的完整 WebSocket 客户端：

```
+-------------------------------------------------------------------------------+
|                       StarlineIrc_WorkerThread (C++17)                          |
+-------------------------------------------------------------------------------+
| 1. WinHttpOpen("StarlineNative/1.0")                                            |
| 2. WinHttpConnect(host="154.12.90.5", port=8080)                              |
| 3. WinHttpOpenRequest("GET", "/ws/client?token=<sessionToken>")               |
| 4. WinHttpSetOption(WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET)                     |
| 5. WinHttpSendRequest() -> WinHttpReceiveResponse()                           |
| 6. WinHttpWebSocketCompleteUpgrade() -> 获得 WebSocket 原生句柄 hWs          |
|-------------------------------------------------------------------------------|
| 循环读写帧:                                                                   |
|   WinHttpWebSocketReceive(hWs, recv_buf)                                      |
|   ├── 若捕获 CLOSE 帧 -> 优雅关闭，3秒后重连                                  |
|   ├── 若捕获 UTF8 文本帧 -> handle_server_payload(recv_buf)                   |
|   └── 定时器计满 25 秒 -> 发送 {"type":"ping"} 心跳帧保持 NAT 穿透            |
+-------------------------------------------------------------------------------+
```

- **自旋锁高并发设计**:
  ```cpp
  static unsigned char g_irc_lock = 0;
  static inline void irc_lock() {
      while (__atomic_exchange_n(&g_irc_lock, 1, __ATOMIC_SEQ_CST)) {
          __builtin_ia32_pause(); // 避免 CPU 空转过热
      }
  }
  ```
  在游戏渲染主线程（60~240 FPS）与后台 WebSocket 接收线程之间，使用轻量级原子指令自旋锁同步在线玩家列表 `g_users[256]`，避免任何互斥量引起的卡顿掉帧。

---

### 4.3 服务端会话管理与安全轮询调度器

在后端 [WebSocketSessionManager.java](file:///d:/porjet/Starline%20server/backend/src/main/java/com/starline/server/websocket/WebSocketSessionManager.java) 与 [WebSocketAuthScheduler.java](file:///d:/porjet/Starline%20server/backend/src/main/java/com/starline/server/websocket/WebSocketAuthScheduler.java) 中，实现了高并发的在线状态维护：

- **单账号唯一互踢 (Concurrent Enforcement)**:
  ```java
  public synchronized void registerClient(Long userId, WebSocketSession session, ...) {
      ClientContext old = clientMap.get(userId);
      if (old != null && old.getSession().isOpen()) {
          sendMessage(old.getSession(), WsMessage.kick("账号在其他设备登录，当前连接已被强制下线"));
          old.getSession().close(CloseStatus.POLICY_VIOLATION);
      }
      clientMap.put(userId, new ClientContext(session, userId, ...));
  }
  ```
- **双频度安全扫描器 (Dual-rate Auth Scheduler)**:
  - **高频扫描 (每 15 秒)**: 扫描所有在线连接的 `lastHeartbeatTime`。若超过 90 秒未收到 `ping`，直接主动掐断连接，回收资源。
  - **低频扫描 (每 5 分钟)**: 全量遍历在线用户并查询 SQLite 数据库。若发现该用户已被管理员封禁、到期时间已过，或 HWID 被非法修改，立即下发 `irc_kick` 控制帧并将对应 WebSocket 会话踢下线。

---

### 4.4 WebSocket 消息协议帧定义 (WsMessageType)

所有 WebSocket 交互均使用如下 JSON 协议帧结构：
```json
{
  "type": "MESSAGE_TYPE_STRING",
  "data": { ... }
}
```

| 消息类型 (type) | 传递方向 | 数据体 (data) 关键字段 | 业务含义与行为 |
| :--- | :--- | :--- | :--- |
| `ping` | 客户端 -> 服务端 | `{}` | 链路心跳保活 |
| `pong` | 服务端 -> 客户端 | `{}` | 心跳应答响应 |
| `auth_ok` | 服务端 -> 客户端 | `username, expiresAt, role` | 握手建立成功，下发自身档案 |
| `irc_hello` | 客户端 -> 服务端 | `ingameName, serverAddr` | 客户端报告游戏内名称与连接服 |
| `irc_update` | 客户端 -> 服务端 | `ingameName, serverAddr` | 玩家切换游戏大厅或服务器时动态上报 |
| `irc_online` | 服务端 -> 客户端 | `[ {username, ingameName, role}, ... ]` | 下发当前全网在线 Starline 成员列表快照 |
| `irc_join` | 服务端 -> 全网 | `username, ingameName, role, isAdmin` | 广播新成员上线通知 |
| `irc_leave` | 服务端 -> 全网 | `username` | 广播成员断开离线通知 |
| `chat_send` | 客户端 -> 服务端 | `content` | 玩家在游戏内发送聊天文本 |
| `chat_message` | 服务端 -> 全网 | `username, ingameName, content, role, isAdmin` | 跨客户端与 Web 后台全网广播聊天内容 |
| `irc_kick` | 服务端 -> 客户端 | `reason` | 强制客户端退出中断并弹出原因 |

---

### 4.5 游戏内 HUD / 聊天框无缝渲染与输入捕获

Native DLL 通过挂钩 Minecraft 游戏引擎主循环，实现了与原版游戏无缝融合的聊天交互：

1. **聊天消息展示与颜色注入**:
   在 [src/engine/starline_irc.cpp](file:///d:/porjet/Starline/src/engine/starline_irc.cpp) 的 `StarlineIrc_Tick` 函数中，每帧弹出待处理消息并通过 JNI 调用原版聊天框输出：
   ```cpp
   // 格式化输出: IRC-(身分组)(用户名)：消息正文
   // 普通玩家展示为青色 (§b)，管理员展示为红色 (§c)
   libc_snprintf(disp, sizeof(disp),
       "\xc2\xa7""7IRC-(\xc2\xa7%c%s\xc2\xa7""7)(\xc2\xa7%c%s\xc2\xa7""7)\xc2\xa7""7\xef\xbc\x9a\xc2\xa7""f%s",
       is_admin ? 'c' : 'b', role_str,
       is_admin ? 'c' : 'b', username_str,
       content_str);
   jni_throw_format(jvm, "%s", disp); // 安全推入 Minecraft 聊天栏
   ```
2. **游戏内指令发送拦截**:
   玩家在游戏聊天栏键入以 `.irc <内容>` 或 `.chat <内容>` 开头的消息时，DLL 内部的指令解析器截断原始数据包，转而调用 `StarlineIrc_SendChat(text)` 封包推入 WebSocket 发送队列，防止敏感聊天泄露至公共游戏服务器。
3. **Nametags 头顶标识与友方识别**:
   视觉模块（`NameTags` / `PlayerESP`）在遍历视野内实体时，会调用 `StarlineIrc_FindUser(player_ign)`。若目标玩家同样是 Starline 在线用户，其头顶将自动渲染特殊的 Starline 橙色标识与角色徽章，方便团队协同。

---

### 4.6 Web 端管理员监控终端与运维广播

在管理控制台 [admin/chat.html](file:///d:/porjet/Starline%20server/frontend/admin/chat.html) 中，管理员无需启动游戏即可进行全息监控：
- **实时消息流视图**: 采用类似 Discord 的时间线卡片，实时滚屏刷新游戏内玩家的所有聊天，带有 IGN、用户名、所在服务器的悬浮提示卡片。
- **在线人员侧边栏**: 显示当前连接到 Starline 网络的全部客户端，显示其当前连接的服务器（如 `mc.hypixel.net`）。
- **一键快捷管控**: 管理员可在聊天流中直接对某位玩家发起“一键封禁”、“踢出连接”或“禁言 30 分钟”。
- **全服穿透广播**: 管理员输入系统公告后，点击发送即可将格式为 `§c[系统公告] <内容>` 的高优先级通知推送到所有正在对局的玩家屏幕正中央。

---

## 5. Spring Boot 3 后端服务架构 (Backend Service & Security)

### 5.1 架构分层设计

服务端采用极简高内聚架构，基于 **Java 21 LTS** 与 **Spring Boot 3.2.4**，摒弃了厚重且难以维护的微服务体系，采用模块化单体架构与基于 SQLite 的嵌入式持久化方案，内存开销极低（仅需 128MB~256MB 堆内存）：

```
[ Spring Boot 3.2.4 Web Filter Chain ]
                  │
                  ▼
         [ AuthInterceptor ]  <-- 校验 Bearer JWT / 提取 userId, role
                  │
                  ▼
         [ Controllers (REST) ] ───────┐
                  │                    │
                  ▼                    ▼
         [ Services (Business) ]   [ WebSocket Handlers ]
                  │                    │
                  ▼                    ▼
       [ Repositories (Jdbc) ]    [ SessionManager ]
                  │                    │
                  ▼                    ▼
     [ SQLite Database (starline.db) ]
```

---

### 5.2 数据库 Schema 完整定义 (SQLite DDL)

数据库存储于 `/opt/starline/storage/starline.db`，由 [JdbcConfig.java](file:///d:/porjet/Starline%20server/backend/src/main/java/com/starline/server/config/JdbcConfig.java) 在服务启动时自动检查并迁移初始化：

```sql
-- 1. 用户主表 (核心账号资产与授权)
CREATE TABLE IF NOT EXISTS users (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    username VARCHAR(64) NOT NULL UNIQUE,       -- 登录用户名
    password VARCHAR(128) NOT NULL,             -- BCrypt 强哈希密文
    role VARCHAR(16) NOT NULL DEFAULT 'USER',   -- 角色: USER / ADMIN
    status INTEGER NOT NULL DEFAULT 1,          -- 账号状态: 1=正常, 0=封禁
    expires_at DATETIME NOT NULL,               -- 订阅服务截止时间
    hwid_hash VARCHAR(64) DEFAULT NULL,         -- 绑定的硬件特征 SHA-256 (一机一码)
    unbind_count INTEGER NOT NULL DEFAULT 0,    -- 累计自主换绑次数
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 2. 卡密激活充值表
CREATE TABLE IF NOT EXISTS card_keys (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    card_key VARCHAR(64) NOT NULL UNIQUE,      -- 卡密字符串 (如 SLK-XXXX-XXXX)
    days INTEGER NOT NULL,                      -- 授权有效天数 (如 30 / 90 / 365)
    status INTEGER NOT NULL DEFAULT 0,          -- 状态: 0=未使用, 1=已使用, 2=已作废
    used_by_user_id INTEGER DEFAULT NULL,       -- 激活使用者的用户 ID
    used_at DATETIME DEFAULT NULL,              -- 激活使用时间戳
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 3. 客户端活跃会话表
CREATE TABLE IF NOT EXISTS client_sessions (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    session_token VARCHAR(64) NOT NULL UNIQUE,  -- 注入器握手会话令牌
    user_id INTEGER NOT NULL,                   -- 关联用户 ID
    hwid_hash VARCHAR(64) NOT NULL,             -- 登录时采集的硬件指纹
    ip_address VARCHAR(64) DEFAULT NULL,        -- 客户端外网 IP
    last_heartbeat DATETIME DEFAULT CURRENT_TIMESTAMP, -- 最后一次心跳更新时间
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 4. IRC 实时聊天与历史审计记录表
CREATE TABLE IF NOT EXISTS chat_messages (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL,                   -- 发送者用户 ID
    username VARCHAR(64) NOT NULL,              -- Starline 账号名
    ingame_name VARCHAR(64) DEFAULT NULL,       -- 游戏内玩家 IGN (如 Player_4)
    server_addr VARCHAR(128) DEFAULT NULL,      -- 所在游戏服务器 (如 hypixel.net)
    content TEXT NOT NULL,                      -- 聊天文本正文
    is_admin INTEGER NOT NULL DEFAULT 0,        -- 是否管理员发言 (1/0)
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 5. 客户端版本与 DLL 动态分发管理表
CREATE TABLE IF NOT EXISTS app_versions (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    version_name VARCHAR(32) NOT NULL,          -- 版本标识 (如 1.0.8)
    version_code INTEGER NOT NULL UNIQUE,       -- 版本序列号 (递增比较)
    file_path VARCHAR(256) NOT NULL,            -- 物理存储路径
    file_size INTEGER NOT NULL,                 -- 文件大小字节数
    sha256 VARCHAR(64) NOT NULL,                -- 文件完整性哈希校验
    force_update INTEGER NOT NULL DEFAULT 0,    -- 是否强制全量升级
    release_notes TEXT,                         -- 更新日志说明
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 6. 黑名单风控封禁表 (IP / HWID 级别封锁)
CREATE TABLE IF NOT EXISTS blacklists (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    type VARCHAR(16) NOT NULL,                  -- 类型: IP / HWID / USER
    value VARCHAR(128) NOT NULL UNIQUE,         -- 目标值
    reason VARCHAR(256),                        -- 封禁原因备注
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 7. 系统敏感操作与审计日志表
CREATE TABLE IF NOT EXISTS system_logs (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    action VARCHAR(64) NOT NULL,                -- 操作类型 (LOGIN, UNBIND, CARD_GEN...)
    user_id INTEGER,                            -- 操作主体
    username VARCHAR(64),                       -- 操作账号
    ip_address VARCHAR(64),                     -- 操作来源 IP
    details TEXT,                               -- 详细参数与前后对比
    status VARCHAR(16),                         -- 结果: SUCCESS / FAILED
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
);
```

---

### 5.3 核心业务组件与业务逻辑

- **卡密激活机制 (`CardKeyService.java`)**:
  用户输入卡密后，通过数据库事务排他性锁定该卡密记录。若当前用户的 `expires_at` 大于当前时间，则在原到期时间基础上累加天数（`now = current_expiry.plusDays(days)`）；若已过期，则从当前时间开始顺延天数。
- **HWID 自助解绑规则 (`UserService.java`)**:
  为防止同一账号被多名玩家轮流共享使用，系统对解绑进行了安全限制：
  - 每次解绑操作记录在 `system_logs` 表中。
  - 用户每解绑一次，`unbind_count` 递增；管理员可在后台设定每月最多解绑次数（默认 3 次），超额后需工单申请或人工审核。

---

### 5.4 多维安全防御体系

1. **IP 滑动窗口防暴破限流器 (`LoginRateLimiter.java`)**:
   基于内存 `ConcurrentHashMap` 维护各 IP 地址的请求时间窗口。同一 IP 在 60 秒内连续登录失败超过 5 次，系统将强制锁定该 IP 15 分钟，防止撞库攻击。
2. **密码高强散列 (`BCryptUtil.java`)**:
   采用 BCrypt 算法配合随机动态盐，运算工作因子设定为 10，抵御彩虹表逆向破解。
3. **RBAC 注解式权限校验 (`AuthInterceptor.java` & `@RequireRole`)**:
   在 Controller 层通过自定义元注解 `@RequireRole(AppConstants.ROLE_ADMIN)` 声明方法级别拦截，非管理员发起的敏感接口（如生成卡密、调节用户状态）会被拦截器直接中断并返回 HTTP 403。

---

## 6. Web 前端管理后台与用户门户 (Frontend Applications)

### 6.1 架构设计理念与技术选型

Web 前端设计秉承**极简、轻量、高响应**的设计理念：
- **纯原生技术栈**: 采用标准的 HTML5、CSS3 Flex/Grid 布局与原生 ES6 JavaScript，**零 npm 编译打包构建依赖**，代码修改后刷新浏览器即刻生效。
- **现代化暗黑视觉体系**: 与 Qt 注入器保持高度一致的视觉风格，深度采用 CSS 自定义变量 (`--primary-color: #FF6B00; --bg-dark: #0f1015;`)，具备极致的视觉高级感与响应式移动端兼容能力。

---

### 6.2 页面拓扑与功能矩阵

```
frontend/
├── index.html                  # 自动路由网关 (检测登录状态自动重定向)
├── login.html                  # 用户/管理员统一登录门户
├── register.html               # 新用户注册页面
├── css/style.css               # 全局现代化暗黑色彩与排版规范
├── js/
│   ├── api.js                  # 统一的 RESTful API 客户端
│   └── ws.js                   # 高可靠 WebSocket 长连接客户端 (断线自动重连)
├── user/
│   └── index.html              # 普通用户控制台 (订阅状态 / 卡密充值 / HWID 解绑 / 软件下载)
└── admin/
    ├── index.html              # 管理员核心控制大屏 (大盘看板 / 用户管控 / 卡密生成 / 版本发布)
    └── chat.html               # 管理员 IRC 全域实时监控控制台
```

- **用户仪表盘 (`user/index.html`)**:
  - **核心资产卡片**: 显示当前账号订阅截止日期倒计时（天/时/分），当前绑定机器指纹的截断摘要。
  - **卡密激活抽屉**: 用户输入充值卡号，毫秒级反馈续费结果与最新到期时间。
  - **设备解绑面板**: 显示当月剩余解绑额度，一键解除当前 HWID 绑定。
  - **客户端下载中心**: 提供最新版经过签名打包的 `Starline.exe` 桌面程序直链。

- **管理员大屏 (`admin/index.html`)**:
  - **数据看板**: 统计活跃用户数、卡密激活率、服务器负载状态。
  - **用户表格与模态框**: 支持模糊搜索用户名，支持一键“重置密码”、“延长有效期”、“封禁/解封”、“清除 HWID 绑定”。
  - **卡密批量生成器**: 支持选择有效期（天）与生成数量（张），生成后一键复制卡号列表。
  - **版本更新发布器**: 支持将编译产物上传至云端分发池，并配置版本强制更新标识。

---

### 6.3 核心通用通信模块 (`api.js` & `ws.js`)

#### 1. 统一 API 请求器 (`js/api.js`)
自动在请求头注入 `Authorization: Bearer <TOKEN>`，并在捕获到 HTTP 401 或 Token 失效响应时自动清理本地缓存并跳转至 `login.html`：
```javascript
async function request(url, options = {}) {
    const token = localStorage.getItem('starline_jwt');
    const headers = { 'Content-Type': 'application/json', ...(options.headers || {}) };
    if (token) headers['Authorization'] = `Bearer ${token}`;

    const res = await fetch(url, { credentials: 'omit', ...options, headers });
    if (res.status === 401) {
        localStorage.removeItem('starline_jwt');
        window.location.href = '/login.html';
        return;
    }
    const data = await res.json();
    if (data.code !== 200) throw new Error(data.message || '请求失败');
    return data.data;
}
```

#### 2. 自愈式 WebSocket 客户端 (`js/ws.js`)
封装了心跳定时发送（每 20 秒）、网络中断退避重连机制（初始 1 秒，最大 15 秒），以及基于发布-订阅模式的消息分发机制：
```javascript
class StarlineWebSocket {
    connect(url) {
        this.ws = new WebSocket(url);
        this.ws.onopen = () => { this.startHeartbeat(); this.emit('open'); };
        this.ws.onmessage = (e) => {
            const msg = JSON.parse(e.data);
            this.emit(msg.type, msg.data);
        };
        this.ws.onclose = () => { this.scheduleReconnect(); };
    }
    ...
}
```

---

## 7. Native 核心动态链接库 (`StarlineNative.dll` Architecture)

### 7.1 核心生命周期与模块化架构

`StarlineNative.dll` 是注入到目标进程的核心载荷，使用纯 C++17 编写，不包含任何外部 C 运行时（CRT）动态依赖（静态链接），大小仅约 2.4MB。

```
DllMain (DLL_PROCESS_ATTACH)
   │
   ├── [1] platform_init()           # 捕获当前进程基址与模块句柄
   ├── [2] memory_hooks_init()       # 安装关键 Windows API 钩子 (OpenGL SwapBuffers, WndProc)
   ├── [3] jni_manager_init()        # 捕获 JVM 实例，附加主线程 JNIEnv
   ├── [4] module_manager_register() # 注册战斗、移动、视觉、辅助四大类数十个模块
   ├── [5] StarlineIrc_Init()          # 启动后台 WinHTTP WebSocket 实时通信工作线程
   └── [6] gui_init()                # 初始化 NanoVG 与 ImGui 渲染上下文
```

---

### 7.2 JNI 反射桥接与内存实体访问层

由于 Minecraft 1.8.9 客户端的大多数类名、方法名和字段名在混淆后均为无意义的英文字符（例如 `net.minecraft.entity.player.EntityPlayer` 对应字段混淆为 `a`, `b`, `c`），Starline 构建了一套完整的符号映射字典与快速访问层：

- **符号表动态解析 (`global-symbol-map.json`)**:
  在初始化阶段，JNI 桥接层解析符号表，快速缓存 `jclass`、`jmethodID`、`jfieldID`，极大降低了传统 `env->FindClass` 产生的反射调用开销。
- **实体属性无感知存取**:
  在 [jni_player_accessors.cpp](file:///d:/porjet/Starline/src/engine/jni/jni_player_accessors.cpp) 中，通过底层 JNI 指针直接读取玩家的坐标、朝向、加速度、碰撞箱边界 (AABB) 与生命值，达到微秒级数据吞吐。

---

### 7.3 NanoVG 矢量图形引擎与 OpenGL 挂钩

Starline 挂钩了 `opengl32.dll` 中的 `wglSwapBuffers` 函数，以此劫持原版游戏的每一帧渲染：

1. **OpenGL 状态上下文隔离**:
   在绘制自定义界面前，调用 `glPushAttrib(GL_ALL_ATTRIB_BITS)` 完整备份原版渲染管线状态；绘制完成后调用 `glPopAttrib()` 恢复，确保完全不破坏 Minecraft 原版光照、纹理与景深计算。
2. **NanoVG 现代矢量渲染**:
   所有 HUD 元素、通知横幅、Backtrack 3D 碰撞箱均通过 NanoVG 结合抗锯齿着色器绘制，保证在 2K/4K 高分屏下依然细腻锐利。

---

### 7.4 核心功能实现深度拆解

#### 1. Backtrack 模块 (服务端真实位置回溯与橙色碰撞箱渲染)
在 [src/logic/combat/backtrack.cpp](file:///d:/porjet/Starline/src/logic/combat/backtrack.cpp) 与 [backtrack.h](file:///d:/porjet/Starline/src/logic/combat/backtrack.h) 中实现了行业顶级的网络滞后回溯与可视化：

```
                              [ Minecraft 网络封包流入 ]
                                         │
                                         ▼
                            [ 拦截并缓存位置数据包 ]
                                         │
          ┌──────────────────────────────┴──────────────────────────────┐
          ▼                                                             ▼
[ 逻辑回溯处理 (Backtrack Delay) ]                         [ 3D 空间碰撞箱渲染管线 ]
- 建立目标实体历史坐标时序环形队列                           - 计算插值平滑坐标 (Smooth Pos)
- 在设定延迟 (0~500ms) 内挂起特定数据包                     - 构建 3D 立方体 AABB 轴对齐盒
- 保持敌方在服务器端的延迟有效命中区域                       - 应用 Starline 标志性橙色高亮 (#FF6B00)
                                                           - 渲染动态呼吸跟随与旋转过渡动画
```

- **服务器端真实位置指示器**:
  - 开关项：`render_remote_pos` (在 Backtrack 菜单内自由开关)。
  - 颜色项：`indicator_color` (默认预设为 Starline 橙色，支持 RGB/RGBA 无级调色)。
  - 样式项：`indicator_line_width` (线框宽度), `indicator_filled` (是否填充半透明面), `indicator_rotate` (旋转动态展示)。
  - 动画平滑开关：`indicator_animations` (支持在平滑插值过渡动画与绝对实时位置之间自由切换)。
- **抗掉渲染与攻击状态自适应优化**:
  针对玩家在连续近身攻击（Hurt Time 刷新）时容易丢失渲染的问题，算法对实体销毁、死亡判定与有效距离进行了迟滞补偿，确保攻击过程中服务器真实位置碰撞箱稳定渲染不闪烁。

#### 2. BedWars 模块 (己方床位白名单防护)
在 [src/logic/utility/bed_wars.cpp](file:///d:/porjet/Starline/src/logic/utility/bed_wars.cpp) 中，专门针对起床战争场景实现了智能己方床位防护机制：
- **己方床位自动识别**: 读取计分板队伍信息或用户初始出生点，将该坐标标记为己方母床。
- **白名单保护项 (`Whitelist own bed`)**:
  当玩家在高速拆床（FastMine / BlockIn / GhostHand）过程中，光标划过己方床位时，模块自动拦截挖掘数据包发送，彻底杜绝在混战中误挖自家床位的严重失误。

---

## 8. 生产部署、运维与环境配置 (Production Deployment & Operations)

### 8.1 服务器拓扑与环境基线

| 属性 | 生产环境配置标准 |
| :--- | :--- |
| **服务器公网 IP** | `154.12.90.5` |
| **SSH 远程端口** | `14318` |
| **操作系统** | Ubuntu 24.04 LTS (x86_64) |
| **Web 接入端口** | TCP `80` (Nginx 网关) |
| **后端应用端口** | TCP `8080` (Spring Boot 生产中枢) |
| **运行用户** | `root` (生产建议切换至专属非特权用户 `starline`) |
| **部署根目录** | `/opt/starline/` |
| **数据库文件路径** | `/opt/starline/storage/starline.db` |
| **DLL 分发池路径** | `/opt/starline/storage/releases/` |

---

### 8.2 Nginx 生产反向代理与 WebSocket 升级配置

编辑服务器 `/etc/nginx/sites-available/default` 配置文件：

```nginx
server {
    listen 80;
    server_name 154.12.90.5;

    # 1. 静态前端资源托管 (Zero-Copy Sendfile)
    location / {
        root /opt/starline/frontend;
        index index.html login.html;
        try_files $uri $uri/ /index.html;
        expires 1h;
        add_header Cache-Control "public, no-transform";
    }

    # 2. RESTful 后端 API 代理
    location /api/ {
        proxy_pass http://127.0.0.1:8080/api/;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_connect_timeout 60s;
        proxy_read_timeout 60s;
        client_max_body_size 50M; # 支持管理后台上传大体积更新包
    }

    # 3. WebSocket 实时长连接与协议升级代理 (核心关键)
    location /ws/ {
        proxy_pass http://127.0.0.1:8080/ws/;
        proxy_http_version 1.1;
        proxy_set_header Upgrade $http_upgrade;
        proxy_set_header Connection "Upgrade";
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_read_timeout 3600s;  # 超长空闲保持，防止代理网关提前切断长连接
        proxy_send_timeout 3600s;
    }
}
```

更新后执行验证与重载：
```bash
nginx -t && systemctl reload nginx
```

---

### 8.3 Systemd 生产守护服务单元配置

编辑系统服务文件 `/etc/systemd/system/starline.service`：

```ini
[Unit]
Description=Starline Cloud Platform Backend Service
After=network.target

[Service]
Type=simple
User=root
WorkingDirectory=/opt/starline
ExecStart=/usr/bin/java \
    -server \
    -Xms256m \
    -Xmx512m \
    -XX:+UseG1GC \
    -XX:MaxGCPauseMillis=20 \
    -Dfile.encoding=UTF-8 \
    -jar /opt/starline/backend/starline-server.jar
Restart=always
RestartSec=5
StandardOutput=journal
StandardError=journal
LimitNOFILE=65535

[Install]
WantedBy=multi-user.target
```

服务启停与运维指令：
```bash
systemctl daemon-reload
systemctl enable starline.service
systemctl restart starline.service
systemctl status starline.service
# 实时跟踪日志
journalctl -u starline.service -f -n 100
```

---

### 8.4 本地全栈编译与发布流水线

在 Windows 开发宿主机中，运行项目根目录下的自动化构建脚本 [build.ps1](file:///d:/porjet/Starline/build.ps1) 即可完成三端一体化编译：

```powershell
# 1. 编译 Native 核心动态链接库
# 依赖 Visual Studio 2022 (vcvars64.bat) + CMake + Ninja
& "D:\Google\ccc3\VC\Auxiliary\Build\vcvars64.bat"
cmake -B build/cmake -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build/cmake
Copy-Item build/cmake/StarlineNative.dll dist/StarlineNative.dll

# 2. 编译 Qt 6 现代化注入器桌面程序
# 依赖 Qt 6.6.3 MSVC 2019 64-Bit + windeployqt
cmake -B build-injector -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="D:\porjet\Qt\6.6.3\msvc2019_64"
ninja -C build-injector
Copy-Item build-injector/Starline.exe dist/Starline.exe
# 自动打包所有 Qt 运行时 DLL
& "D:\porjet\Qt\6.6.3\msvc2019_64\bin\windeployqt.exe" --release --no-translations dist/Starline.exe

# 3. 编译 Spring Boot 3 后端 Jar 包
cd "D:\porjet\Starline server\backend"
mvn clean package -DskipTests
```

---

### 8.5 运维排错与常见故障自愈手册

#### 1. 注入器提示“网络连接失败”或“服务器无法连通”
- **排查步骤**:
  1. 确认服务器 8080 端口与 80 端口是否开放：`curl -I http://154.12.90.5:8080/api/health`。
  2. 检查云服务器安全组防火墙规则，确保入站 TCP `80`、`8080` 放行。
  3. 确认注入器硬编码常量 `SERVER_HOST` 为 `154.12.90.5`，`SERVER_PORT` 为 `8080`。

#### 2. 游戏内 IRC 无法连接或无响应
- **排查步骤**:
  1. 检查临时目录下会话文件 `%TEMP%\starline_session.ini` 是否成功写入 `token`。
  2. 检查 Nginx 日志 `/var/log/nginx/error.log`，核实 `/ws/client` 是否成功执行协议升级（返回 `101 Switching Protocols`）。
  3. 检查后端日志 `journalctl -u starline.service` 是否捕获了 `AUTH_FAILED`，核对该用户是否被系统判定到期。

#### 3. 换绑提示“硬件指纹不匹配”
- **排查步骤**:
  1. 登录 Web 前端用户控制台 (`http://154.12.90.5/user/index.html`)。
  2. 在“设备绑定管理”卡片中点击“解除绑定”。
  3. 重新打开注入器，系统将在下一次认证时自动将当前计算机的全新硬件指纹无缝登记入库。

---
> **[完结]** 本文档为 Starline 项目全生命周期工程总纲，涵盖全部通信协议、数据结构与源码实现链路。各模块后续迭代升级应严格遵循本文档确立之规范。
