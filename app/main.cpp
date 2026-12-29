#include "controlwindow.h"

#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>

namespace
{
QString ipcSocketName()
{
    const QByteArray bus = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    return QStringLiteral("opensnow-app-%1").arg(qHash(bus), 0, 16);
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("OpenSnow"));
    app.setQuitOnLastWindowClosed(false);

    const QStringList args = app.arguments();
    const bool startSnow = args.contains(QStringLiteral("--start-snow"));
    const bool openUi = args.contains(QStringLiteral("--show"));
    const QString ipcName = ipcSocketName();

    // Single-instance check: if already running, signal existing instance
    {
        QLocalSocket probe;
        probe.connectToServer(ipcName);
        if (probe.waitForConnected(200)) {
            QByteArray cmd = startSnow ? QByteArrayLiteral("START\n") : QByteArrayLiteral("SHOW\n");
            probe.write(cmd);
            probe.flush();
            probe.waitForBytesWritten(200);
            return 0;
        }
    }

    QLocalServer::removeServer(ipcName);
    QLocalServer ipcServer;
    ipcServer.listen(ipcName);

    ControlWindow win;

    QObject::connect(&ipcServer, &QLocalServer::newConnection, &win, [&]() {
        while (QLocalSocket *client = ipcServer.nextPendingConnection()) {
            QObject::connect(client, &QLocalSocket::readyRead, &win, [client, &win]() {
                const QByteArray msg = client->readAll();
                if (msg.contains("START")) {
                    win.startSnowNow();
                } else if (!win.isVisible()) {
                    win.togglePopupVisibility();
                }
                client->disconnectFromServer();
                client->deleteLater();
            });
        }
    });

    win.startSnowNow();
    if (openUi) {
        win.togglePopupVisibility();
    }

    return app.exec();
}
