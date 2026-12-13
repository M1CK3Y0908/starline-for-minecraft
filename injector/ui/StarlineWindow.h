#pragma once

#include <QMainWindow>
#include <QPoint>
#include <QString>
#include <atomic>
#include <memory>

class QLineEdit;
class QPushButton;
class QLabel;
class QCheckBox;
class QProgressBar;
class QTextEdit;
class QStackedWidget;
class QTimer;

class StarlineWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit StarlineWindow(QWidget *parent = nullptr);
    ~StarlineWindow() override;

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void onLoginClicked();
    void onLogoutClicked();
    void onInjectClicked();
    void onPollTimer();
    void appendLog(const QString &tag, const QString &text, const QString &color = "#A0A5B5");
    void setInjectProgress(int percent, const QString &statusText);

private:
    void setupUi();
    QWidget *createTitleBar();
    QWidget *createLoginPage();
    QWidget *createDashboardPage();
    void attemptAutoLoginWithToken();

    // 窗口无边框拖拽
    bool m_dragging = false;
    QPoint m_dragPosition;

    // 堆叠页面
    QStackedWidget *m_stack = nullptr;

    // 登录页组件
    QLineEdit *m_editUser = nullptr;
    QLineEdit *m_editPass = nullptr;
    QCheckBox *m_chkRememberToken = nullptr;
    QPushButton *m_btnLogin = nullptr;
    QLabel *m_lblLoginStatus = nullptr;

    // 控制台/主页组件
    QLabel *m_lblUserInfo = nullptr;
    QLabel *m_lblUserRole = nullptr;
    QLabel *m_lblUserExpiry = nullptr;
    QLabel *m_lblGameStatusIcon = nullptr;
    QLabel *m_lblGameStatusTitle = nullptr;
    QLabel *m_lblGameStatusDetail = nullptr;
    QCheckBox *m_chkAutoInject = nullptr;
    QPushButton *m_btnInject = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_lblProgressStatus = nullptr;
    QTextEdit *m_txtConsole = nullptr;

    // 运行状态
    QTimer *m_pollTimer = nullptr;
    unsigned long m_foundPid = 0;
    bool m_gameRunning = false;
    bool m_injected = false;
    std::atomic<bool> m_isInjecting{false};

    // 当前登录会话信息
    QString m_currentUsername;
    QString m_currentSessionToken;
    QString m_currentRole;
    QString m_currentExpiresAt;
};
