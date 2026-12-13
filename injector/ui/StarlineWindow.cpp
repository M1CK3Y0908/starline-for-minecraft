#include "StarlineWindow.h"
#include "style.h"
#include "../client_auth.hpp"
#include "../inject.hpp"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDateTime>
#include <QGraphicsDropShadowEffect>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <thread>

StarlineWindow::StarlineWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint);
    setAttribute(Qt::WA_TranslucentBackground);
    resize(740, 520);

    setStyleSheet(StarlineStyle::getAppStyleSheet());
    setupUi();

    // 轮询定时器
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(1200);
    connect(m_pollTimer, &QTimer::timeout, this, &StarlineWindow::onPollTimer);

    // 尝试读取本地已合并保存的 Token 自动登录
    QTimer::singleShot(200, this, &StarlineWindow::attemptAutoLoginWithToken);
}

StarlineWindow::~StarlineWindow() {
    StarlineAuth::StopHeartbeat();
}

void StarlineWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        // 仅在标题栏或窗口顶部空白区域拖拽
        if (event->pos().y() <= 60) {
            m_dragging = true;
            m_dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
            event->accept();
        }
    }
}

void StarlineWindow::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragPosition);
        event->accept();
    }
}

void StarlineWindow::mouseReleaseEvent(QMouseEvent *event) {
    m_dragging = false;
    event->accept();
}

void StarlineWindow::setupUi() {
    QWidget *central = new QWidget(this);
    central->setObjectName("centralWidget");

    QVBoxLayout *mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // 1. 自定义顶部标题栏
    mainLayout->addWidget(createTitleBar());

    // 2. 主页面堆栈
    m_stack = new QStackedWidget(this);
    m_stack->addWidget(createLoginPage());     // Index 0: 登录/授权认证页
    m_stack->addWidget(createDashboardPage()); // Index 1: 控制台/注入页
    mainLayout->addWidget(m_stack);

    setCentralWidget(central);
}

QWidget *StarlineWindow::createTitleBar() {
    QWidget *bar = new QWidget(this);
    bar->setObjectName("titleBar");
    bar->setFixedHeight(46);

    QHBoxLayout *h = new QHBoxLayout(bar);
    h->setContentsMargins(16, 0, 12, 0);
    h->setSpacing(10);

    // 品牌吉祥物图标小角标
    QLabel *lblIcon = new QLabel("🐾", bar);
    lblIcon->setStyleSheet("font-size: 16px;");
    h->addWidget(lblIcon);

    QLabel *lblTitle = new QLabel("STARLINE", bar);
    lblTitle->setObjectName("appTitle");
    h->addWidget(lblTitle);

    QLabel *lblSub = new QLabel("LOADER", bar);
    lblSub->setObjectName("appSubtitle");
    h->addWidget(lblSub);

    QLabel *lblVer = new QLabel("v1.0.8", bar);
    lblVer->setObjectName("versionBadge");
    h->addWidget(lblVer);

    h->addSpacing(15);

    // 云端硬编码 IP 状态指示标签
    QLabel *lblCloud = new QLabel(QString("● %1:%2 (Cloud Online)").arg(StarlineAuth::SERVER_HOST).arg(StarlineAuth::SERVER_PORT), bar);
    lblCloud->setObjectName("cloudBadge");
    h->addWidget(lblCloud);

    h->addStretch();

    // 最小化与关闭按钮
    QPushButton *btnMin = new QPushButton("─", bar);
    btnMin->setObjectName("btnMin");
    btnMin->setCursor(Qt::PointingHandCursor);
    connect(btnMin, &QPushButton::clicked, this, &QWidget::showMinimized);
    h->addWidget(btnMin);

    QPushButton *btnClose = new QPushButton("✕", bar);
    btnClose->setObjectName("btnClose");
    btnClose->setCursor(Qt::PointingHandCursor);
    connect(btnClose, &QPushButton::clicked, this, &QWidget::close);
    h->addWidget(btnClose);

    return bar;
}

QWidget *StarlineWindow::createLoginPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(40, 25, 40, 25);
    pageLayout->setSpacing(15);

    pageLayout->addStretch();

    // 中间卡片
    QWidget *card = new QWidget(page);
    card->setObjectName("loginCard");
    card->setProperty("class", "card");
    card->setStyleSheet("background-color: #16181F; border: 1px solid #282C37; border-radius: 12px;");
    card->setFixedWidth(380);

    QVBoxLayout *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(28, 24, 28, 24);
    cardLayout->setSpacing(14);

    // 标题区域
    QLabel *lblBrand = new QLabel("S L I N K Y", card);
    lblBrand->setAlignment(Qt::AlignCenter);
    lblBrand->setStyleSheet("font-size: 20px; font-weight: 900; color: #FF6A00; letter-spacing: 3px;");
    cardLayout->addWidget(lblBrand);

    QLabel *lblDesc = new QLabel("Minecraft 1.8.9 云端安全热注入系统", card);
    lblDesc->setAlignment(Qt::AlignCenter);
    lblDesc->setStyleSheet("font-size: 12px; color: #8A8F9E; margin-bottom: 6px;");
    cardLayout->addWidget(lblDesc);

    // 用户名输入
    m_editUser = new QLineEdit(card);
    m_editUser->setPlaceholderText("请输入用户名 / 账号");
    m_editUser->setFixedHeight(38);
    cardLayout->addWidget(m_editUser);

    // 密码输入
    m_editPass = new QLineEdit(card);
    m_editPass->setPlaceholderText("请输入密码");
    m_editPass->setEchoMode(QLineEdit::Password);
    m_editPass->setFixedHeight(38);
    connect(m_editPass, &QLineEdit::returnPressed, this, &StarlineWindow::onLoginClicked);
    cardLayout->addWidget(m_editPass);

    // 记住凭据生成 Token 复选框
    m_chkRememberToken = new QCheckBox("记住账号并生成免密 Token (下回直接登录)", card);
    m_chkRememberToken->setChecked(true);
    cardLayout->addWidget(m_chkRememberToken);

    // 状态提示文字
    m_lblLoginStatus = new QLabel("", card);
    m_lblLoginStatus->setAlignment(Qt::AlignCenter);
    m_lblLoginStatus->setStyleSheet("font-size: 12px; color: #FF4757; min-height: 18px;");
    m_lblLoginStatus->setWordWrap(true);
    cardLayout->addWidget(m_lblLoginStatus);

    // 登录按钮
    m_btnLogin = new QPushButton("登 录 激 活 (LOGIN)", card);
    m_btnLogin->setObjectName("btnPrimary");
    m_btnLogin->setFixedHeight(42);
    m_btnLogin->setCursor(Qt::PointingHandCursor);
    connect(m_btnLogin, &QPushButton::clicked, this, &StarlineWindow::onLoginClicked);
    cardLayout->addWidget(m_btnLogin);

    QHBoxLayout *centerH = new QHBoxLayout();
    centerH->addStretch();
    centerH->addWidget(card);
    centerH->addStretch();
    pageLayout->addLayout(centerH);

    pageLayout->addStretch();

    QLabel *lblFooter = new QLabel("服务器已锁定: 154.12.90.5:8080 | 首次验证将自动绑定当前电脑设备码", page);
    lblFooter->setAlignment(Qt::AlignCenter);
    lblFooter->setStyleSheet("font-size: 11px; color: #5B6070;");
    pageLayout->addWidget(lblFooter);

    return page;
}

QWidget *StarlineWindow::createDashboardPage() {
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(12);

    // 1. 用户信息横幅卡片
    QWidget *userCard = new QWidget(page);
    userCard->setStyleSheet("background-color: #171921; border: 1px solid #262934; border-radius: 8px;");
    QHBoxLayout *userH = new QHBoxLayout(userCard);
    userH->setContentsMargins(14, 8, 14, 8);
    userH->setSpacing(12);

    QLabel *lblAvatar = new QLabel("👤", userCard);
    lblAvatar->setStyleSheet("font-size: 16px;");
    userH->addWidget(lblAvatar);

    m_lblUserInfo = new QLabel("当前用户: xing_diao", userCard);
    m_lblUserInfo->setStyleSheet("font-weight: 700; color: #FFFFFF; font-size: 13px;");
    userH->addWidget(m_lblUserInfo);

    m_lblUserRole = new QLabel("[ADMIN]", userCard);
    m_lblUserRole->setStyleSheet("background-color: rgba(255, 106, 0, 0.15); color: #FF6A00; font-size: 11px; font-weight: 700; padding: 2px 6px; border-radius: 4px;");
    userH->addWidget(m_lblUserRole);

    m_lblUserExpiry = new QLabel("有效期: 永久 / 2099-12-31", userCard);
    m_lblUserExpiry->setStyleSheet("color: #10B981; font-size: 12px; margin-left: 10px;");
    userH->addWidget(m_lblUserExpiry);

    userH->addStretch();

    QPushButton *btnLogout = new QPushButton("切换账号 / 退出", userCard);
    btnLogout->setObjectName("btnSecondary");
    btnLogout->setCursor(Qt::PointingHandCursor);
    connect(btnLogout, &QPushButton::clicked, this, &StarlineWindow::onLogoutClicked);
    userH->addWidget(btnLogout);

    layout->addWidget(userCard);

    // 2. 游戏检测与注入卡片
    QWidget *injectCard = new QWidget(page);
    injectCard->setStyleSheet("background-color: #16181F; border: 1px solid #282C37; border-radius: 10px;");
    QVBoxLayout *injectV = new QVBoxLayout(injectCard);
    injectV->setContentsMargins(18, 14, 18, 14);
    injectV->setSpacing(10);

    // 游戏状态行
    QHBoxLayout *statusH = new QHBoxLayout();
    statusH->setSpacing(12);

    m_lblGameStatusIcon = new QLabel("○", injectCard);
    m_lblGameStatusIcon->setStyleSheet("font-size: 22px; color: #F59E0B;");
    statusH->addWidget(m_lblGameStatusIcon);

    QVBoxLayout *textV = new QVBoxLayout();
    textV->setSpacing(2);
    m_lblGameStatusTitle = new QLabel("等待 Minecraft 1.8.9 启动中...", injectCard);
    m_lblGameStatusTitle->setStyleSheet("font-size: 14px; font-weight: 700; color: #FFFFFF;");
    textV->addWidget(m_lblGameStatusTitle);

    m_lblGameStatusDetail = new QLabel("支持任意 1.8.9 客户端环境 (Vanilla / Forge / Lunar / Badlion / HMCL / PCL2 等)", injectCard);
    m_lblGameStatusDetail->setStyleSheet("font-size: 11px; color: #8A8F9E;");
    textV->addWidget(m_lblGameStatusDetail);
    statusH->addLayout(textV);

    statusH->addStretch();

    m_chkAutoInject = new QCheckBox("检测到后自动注入", injectCard);
    m_chkAutoInject->setChecked(false);
    statusH->addWidget(m_chkAutoInject);

    injectV->addLayout(statusH);

    // 注入主按钮
    m_btnInject = new QPushButton("▶ 等待游戏启动中...", injectCard);
    m_btnInject->setObjectName("btnPrimary");
    m_btnInject->setFixedHeight(46);
    m_btnInject->setEnabled(false);
    m_btnInject->setCursor(Qt::PointingHandCursor);
    connect(m_btnInject, &QPushButton::clicked, this, &StarlineWindow::onInjectClicked);
    injectV->addWidget(m_btnInject);

    // 进度条与状态文字
    m_progressBar = new QProgressBar(injectCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setFixedHeight(6);
    m_progressBar->setTextVisible(false);
    injectV->addWidget(m_progressBar);

    m_lblProgressStatus = new QLabel("状态: 就绪", injectCard);
    m_lblProgressStatus->setStyleSheet("font-size: 11px; color: #8A8F9E;");
    injectV->addWidget(m_lblProgressStatus);

    layout->addWidget(injectCard);

    // 3. 运行日志卡片
    QWidget *logCard = new QWidget(page);
    logCard->setStyleSheet("background-color: #14151B; border: 1px solid #23252E; border-radius: 8px;");
    QVBoxLayout *logV = new QVBoxLayout(logCard);
    logV->setContentsMargins(12, 10, 12, 10);
    logV->setSpacing(6);

    QHBoxLayout *logHeader = new QHBoxLayout();
    QLabel *lblLogTitle = new QLabel("实时控制台与分发日志 (Live Activity Log)", logCard);
    lblLogTitle->setStyleSheet("font-size: 11px; font-weight: 700; color: #8C91A0;");
    logHeader->addWidget(lblLogTitle);
    logHeader->addStretch();

    QPushButton *btnClearLog = new QPushButton("清空日志", logCard);
    btnClearLog->setObjectName("btnSecondary");
    btnClearLog->setFixedHeight(22);
    connect(btnClearLog, &QPushButton::clicked, [this]() {
        m_txtConsole->clear();
    });
    logHeader->addWidget(btnClearLog);
    logV->addLayout(logHeader);

    m_txtConsole = new QTextEdit(logCard);
    m_txtConsole->setReadOnly(true);
    logV->addWidget(m_txtConsole);

    layout->addWidget(logCard);

    return page;
}

void StarlineWindow::attemptAutoLoginWithToken() {
    std::string savedToken = StarlineAuth::LoadSavedToken();
    if (savedToken.empty()) {
        return;
    }

    std::string user, pass;
    if (StarlineAuth::DecodeCredentialToken(savedToken, user, pass)) {
        m_editUser->setText(QString::fromStdString(user));
        m_editPass->setText(QString::fromStdString(pass));
        m_lblLoginStatus->setStyleSheet("color: #10B981; font-size: 12px;");
        m_lblLoginStatus->setText("检测到已保存的 Token 凭据，正在自动登录...");
        onLoginClicked();
    }
}

void StarlineWindow::onLoginClicked() {
    QString user = m_editUser->text().trimmed();
    QString pass = m_editPass->text().trimmed();

    if (user.isEmpty() || pass.isEmpty()) {
        m_lblLoginStatus->setStyleSheet("color: #FF4757; font-size: 12px;");
        m_lblLoginStatus->setText("请输入用户名和密码！");
        return;
    }

    m_btnLogin->setEnabled(false);
    m_btnLogin->setText("正在连接云端服务器...");
    m_lblLoginStatus->setStyleSheet("color: #3B82F6; font-size: 12px;");
    m_lblLoginStatus->setText(QString("正在与 %1:%2 建立安全会话...").arg(StarlineAuth::SERVER_HOST).arg(StarlineAuth::SERVER_PORT));

    std::string uStr = user.toStdString();
    std::string pStr = pass.toStdString();

    std::thread([this, uStr, pStr]() {
        StarlineAuth::AuthConfig cfg;
        cfg.username = uStr;
        cfg.password = pStr;

        StarlineAuth::AuthResult res = StarlineAuth::Authenticate(cfg);

        QMetaObject::invokeMethod(this, [this, res, uStr, pStr]() {
            m_btnLogin->setEnabled(true);
            m_btnLogin->setText("登 录 激 活 (LOGIN)");

            if (res.success) {
                m_currentUsername = QString::fromStdString(res.username);
                m_currentSessionToken = QString::fromStdString(res.session_token);
                m_currentRole = QString::fromStdString(res.role.empty() ? "USER" : res.role);
                m_currentExpiresAt = QString::fromStdString(res.expires_at);

                // 保存/清除 Token
                if (m_chkRememberToken->isChecked()) {
                    std::string token = StarlineAuth::EncodeCredentialToken(uStr, pStr);
                    StarlineAuth::SaveToken(token);
                } else {
                    StarlineAuth::ClearSavedToken();
                }

                // 写入 DLL 所需会话配置并启动心跳
                StarlineAuth::WriteSessionConfig(res.session_token, res.username);
                StarlineAuth::StartHeartbeat(res.session_token);

                // 更新 Dashboard 界面
                m_lblUserInfo->setText(QString("当前用户: %1").arg(m_currentUsername));
                m_lblUserRole->setText(QString("[%1]").arg(m_currentRole));
                m_lblUserExpiry->setText(QString("有效期: %1").arg(m_currentExpiresAt));

                // 切换到 Dashboard
                m_stack->setCurrentIndex(1);
                m_pollTimer->start();

                appendLog("AUTH", QString("云端鉴权成功！用户: %1 (角色: %2)").arg(m_currentUsername).arg(m_currentRole), "#10B981");
                appendLog("NET", QString("已建立与 %1:%2 的安全信道，会话令牌已激活").arg(StarlineAuth::SERVER_HOST).arg(StarlineAuth::SERVER_PORT), "#3B82F6");
                appendLog("GAME", "正在持续检测 Minecraft 1.8.9 运行状态...", "#F59E0B");

                onPollTimer();
            } else {
                m_lblLoginStatus->setStyleSheet("color: #FF4757; font-size: 12px;");
                m_lblLoginStatus->setText(QString::fromStdString(res.error_message.empty() ? "鉴权失败，请重试" : res.error_message));
            }
        });
    }).detach();
}

void StarlineWindow::onLogoutClicked() {
    StarlineAuth::ClearSavedToken();
    StarlineAuth::StopHeartbeat();
    m_pollTimer->stop();

    m_editPass->clear();
    m_lblLoginStatus->clear();
    m_stack->setCurrentIndex(0);
}

void StarlineWindow::onPollTimer() {
    if (m_isInjecting.load()) return;

    Injector::Process target;
    std::string err;
    bool found = Injector::FindMinecraft(target, err);

    if (found) {
        m_foundPid = target.pid;
        m_gameRunning = true;

        m_lblGameStatusIcon->setText("●");
        m_lblGameStatusIcon->setStyleSheet("font-size: 22px; color: #10B981;");

        QString title = target.window_title.empty() ? "Minecraft 1.8.9" : QString::fromStdString(target.window_title);
        m_lblGameStatusTitle->setText(QString("已发现 Minecraft 1.8.9 目标进程 (PID: %1)").arg(m_foundPid));
        m_lblGameStatusDetail->setText(QString("窗口: \"%1\" | LWJGL: 已装载 | 状态: 准备就绪").arg(title));

        if (!m_injected) {
            m_btnInject->setEnabled(true);
            m_btnInject->setText("▶ 立即注入 Starline (INJECT)");

            // 若勾选了自动注入且未注入过，自动触发
            if (m_chkAutoInject->isChecked()) {
                onInjectClicked();
            }
        }
    } else {
        m_foundPid = 0;
        m_gameRunning = false;
        m_injected = false;

        m_lblGameStatusIcon->setText("○");
        m_lblGameStatusIcon->setStyleSheet("font-size: 22px; color: #F59E0B;");
        m_lblGameStatusTitle->setText("等待 Minecraft 1.8.9 启动中...");
        m_lblGameStatusDetail->setText("支持任意 1.8.9 客户端环境 (Vanilla / Forge / Lunar / Badlion / HMCL / PCL2 等)");

        m_btnInject->setEnabled(false);
        m_btnInject->setText("等待 Minecraft 启动中...");
    }
}

void StarlineWindow::onInjectClicked() {
    if (m_isInjecting.load() || m_foundPid == 0) return;

    m_isInjecting.store(true);
    m_btnInject->setEnabled(false);
    m_btnInject->setText("正在注入中...");

    unsigned long targetPid = m_foundPid;
    std::string sessionToken = m_currentSessionToken.toStdString();

    std::thread([this, targetPid, sessionToken]() {
        // 步骤 1: 云端拉取
        QMetaObject::invokeMethod(this, [this]() {
            setInjectProgress(20, "正在向云端安全服务器申请模块下载令牌...");
            appendLog("CLOUD", "正在请求单次动态分发令牌...", "#3B82F6");
        });

        std::string dllPath;
        std::string downloadErr;
        bool dlOk = StarlineAuth::DownloadClientDll(sessionToken, dllPath, downloadErr);

        if (!dlOk) {
            QMetaObject::invokeMethod(this, [this, downloadErr]() {
                setInjectProgress(0, "云端模块下载失败");
                appendLog("ERROR", QString("拉取失败: %1").arg(QString::fromStdString(downloadErr)), "#EF4444");
                m_btnInject->setEnabled(true);
                m_btnInject->setText("▶ 重试注入 (INJECT)");
                m_isInjecting.store(false);
            });
            return;
        }

        // 步骤 2: 注入准备
        QMetaObject::invokeMethod(this, [this, dllPath]() {
            setInjectProgress(60, "云端核心拉取完成，正在映射至目标进程内存...");
            appendLog("CLOUD", QString("模块已缓存至临时目录: %1").arg(QString::fromStdString(dllPath)), "#10B981");
            appendLog("INJECT", QString("正在对 PID %1 执行远程线程注入...").arg(m_foundPid), "#F59E0B");
        });

        // 步骤 3: 注入执行
        auto logFn = [this](const std::string &log) {
            QString ql = QString::fromStdString(log);
            QMetaObject::invokeMethod(this, [this, ql]() {
                appendLog("INJECT", ql, "#A0A5B5");
            });
        };

        bool injectOk = Injector::Inject(targetPid, dllPath, logFn);

        // 步骤 4: 结果呈现
        QMetaObject::invokeMethod(this, [this, injectOk]() {
            m_isInjecting.store(false);
            if (injectOk) {
                m_injected = true;
                setInjectProgress(100, "★ Starline 注入成功！请切换回游戏按 RightShift 打开菜单");
                appendLog("SUCCESS", "Starline 注入成功！模块已在游戏进程中激活运行", "#10B981");
                m_btnInject->setEnabled(false);
                m_btnInject->setText("✔ 已注入到当前游戏 (INJECTED)");
            } else {
                setInjectProgress(0, "注入失败，请查看日志或以管理员身份运行");
                appendLog("ERROR", "注入失败！如果被杀软拦截，请添加白名单或使用管理员权限运行注入器", "#EF4444");
                m_btnInject->setEnabled(true);
                m_btnInject->setText("▶ 重新注入 (RETRY)");
            }
        });
    }).detach();
}

void StarlineWindow::setInjectProgress(int percent, const QString &statusText) {
    m_progressBar->setValue(percent);
    m_lblProgressStatus->setText("状态: " + statusText);
}

void StarlineWindow::appendLog(const QString &tag, const QString &text, const QString &color) {
    QString timeStr = QDateTime::currentDateTime().toString("HH:mm:ss");
    QString line = QString("<span style='color:#555B6E;'>[%1]</span> <span style='color:%2;font-weight:700;'>[%3]</span> <span style='color:#E2E4E9;'>%4</span>")
                       .arg(timeStr)
                       .arg(color)
                       .arg(tag)
                       .arg(text.toHtmlEscaped());
    m_txtConsole->append(line);
    m_txtConsole->verticalScrollBar()->setValue(m_txtConsole->verticalScrollBar()->maximum());
}
