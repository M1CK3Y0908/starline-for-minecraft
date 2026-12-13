#include <QApplication>
#include "ui/StarlineWindow.h"

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char *argv[]) {
#ifdef _WIN32
    // 启用高 DPI 支持
    SetProcessDPIAware();
#endif

    QApplication app(argc, argv);
    app.setApplicationName("StarlineLoader");
    app.setApplicationDisplayName("Starline Client Loader");
    app.setApplicationVersion("1.0.8");

    StarlineWindow window;
    window.show();

    return app.exec();
}
