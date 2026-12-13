#pragma once

#include <QString>

namespace StarlineStyle {

inline const QString &getAppStyleSheet() {
    static const QString style = R"(
        QWidget {
            font-family: "Segoe UI", "Microsoft YaHei", "PingFang SC", sans-serif;
            color: #E2E4E9;
            font-size: 13px;
        }

        #centralWidget {
            background-color: #121316;
            border: 1px solid #282B33;
            border-radius: 12px;
        }

        /* 顶部自定义标题栏 */
        #titleBar {
            background-color: #16181D;
            border-top-left-radius: 12px;
            border-top-right-radius: 12px;
            border-bottom: 1px solid #23252E;
        }

        #appTitle {
            font-size: 15px;
            font-weight: 800;
            color: #FF6A00;
            letter-spacing: 1px;
        }

        #appSubtitle {
            font-size: 12px;
            font-weight: 600;
            color: #FFFFFF;
            letter-spacing: 0.5px;
        }

        #versionBadge {
            background-color: #20232B;
            color: #8C91A0;
            font-size: 10px;
            font-weight: 700;
            padding: 2px 6px;
            border-radius: 4px;
            border: 1px solid #2A2E39;
        }

        #cloudBadge {
            background-color: rgba(16, 185, 129, 0.12);
            color: #10B981;
            font-size: 11px;
            font-weight: 600;
            padding: 3px 10px;
            border-radius: 10px;
            border: 1px solid rgba(16, 185, 129, 0.25);
        }

        #btnMin, #btnClose {
            background: transparent;
            border: none;
            color: #8A8F9E;
            font-size: 14px;
            font-weight: 700;
            border-radius: 4px;
            width: 32px;
            height: 28px;
        }

        #btnMin:hover {
            background-color: #242731;
            color: #FFFFFF;
        }

        #btnClose:hover {
            background-color: #E53935;
            color: #FFFFFF;
        }

        /* 卡片容器 */
        .card {
            background-color: #181920;
            border: 1px solid #262933;
            border-radius: 10px;
        }

        /* 输入框 */
        QLineEdit {
            background-color: #1B1D25;
            border: 1px solid #2D313D;
            border-radius: 8px;
            padding: 8px 12px;
            color: #FFFFFF;
            font-size: 13px;
            selection-background-color: #FF6A00;
        }

        QLineEdit:focus {
            border: 1px solid #FF6A00;
            background-color: #1F212B;
        }

        /* 复选框 */
        QCheckBox {
            spacing: 8px;
            color: #A0A5B5;
            font-size: 12px;
        }

        QCheckBox::indicator {
            width: 16px;
            height: 16px;
            border-radius: 4px;
            border: 1px solid #363B49;
            background-color: #1A1C24;
        }

        QCheckBox::indicator:hover {
            border: 1px solid #FF6A00;
        }

        QCheckBox::indicator:checked {
            background-color: #FF6A00;
            border: 1px solid #FF6A00;
            image: none;
        }

        /* 主橙色按钮 */
        #btnPrimary {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #FF6A00, stop:1 #FF8533);
            border: none;
            border-radius: 8px;
            color: #FFFFFF;
            font-size: 14px;
            font-weight: 700;
            padding: 10px 20px;
        }

        #btnPrimary:hover {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #FF7A1A, stop:1 #FF944D);
        }

        #btnPrimary:pressed {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #E55F00, stop:1 #E57224);
        }

        #btnPrimary:disabled {
            background-color: #232630;
            color: #616575;
            border: 1px solid #2A2D3A;
        }

        /* 次级辅助按钮 */
        #btnSecondary {
            background-color: #20232B;
            border: 1px solid #2F3340;
            border-radius: 6px;
            color: #B2B7C7;
            font-size: 12px;
            font-weight: 600;
            padding: 5px 12px;
        }

        #btnSecondary:hover {
            background-color: #292D38;
            color: #FFFFFF;
            border: 1px solid #3F4455;
        }

        /* 进度条 */
        QProgressBar {
            background-color: #191B22;
            border: 1px solid #282C38;
            border-radius: 5px;
            height: 8px;
            text-align: center;
        }

        QProgressBar::chunk {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #FF6A00, stop:1 #FF944D);
            border-radius: 4px;
        }

        /* 控制台文本框 */
        QTextEdit {
            background-color: #14151B;
            border: 1px solid #232630;
            border-radius: 8px;
            color: #C0C5D4;
            font-family: "Cascadia Code", "Consolas", "Courier New", monospace;
            font-size: 11px;
            line-height: 1.4;
            padding: 6px;
        }

        /* 滚动条美化 */
        QScrollBar:vertical {
            background: #14151B;
            width: 8px;
            border-radius: 4px;
        }

        QScrollBar::handle:vertical {
            background: #2C303E;
            border-radius: 4px;
            min-height: 20px;
        }

        QScrollBar::handle:vertical:hover {
            background: #FF6A00;
        }

        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
    )";
    return style;
}

} // namespace StarlineStyle
