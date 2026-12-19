// ServiPanel — panel para iniciar, detener y vigilar servicios de desarrollo en Linux.
// https://github.com/Mbejutactico/servipanel-linux
#include "backend.h"
#include "cli.h"
#include "i18n.h"
#include "icons.h"
#include "mainwindow.h"
#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>
#include <cstdio>
#include <unistd.h>

int main(int argc, char *argv[])
{
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);

    if (args.contains(QLatin1String("--version"))) {
        std::printf("ServiPanel %s\n", SERVIPANEL_VERSION);
        return 0;
    }
    if (isCliCommand(args)) {
        QCoreApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("servipanel"));
        return runCli(args);
    }
    for (const QString &a : std::as_const(args)) {
        if (a != QLatin1String("--tray")) {
            std::fprintf(stderr, "%s\n\n", qPrintable(T("Opción desconocida: %1").arg(a)));
            printHelp();
            return 2;
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("ServiPanel"));
    app.setApplicationVersion(QStringLiteral(SERVIPANEL_VERSION));
    app.setDesktopFileName(QStringLiteral("servipanel"));
    app.setWindowIcon(Icons::app());
    app.setQuitOnLastWindowClosed(false);

    // Una sola instancia: si ya está abierta, se muestra esa ventana
    const QString serverName = QStringLiteral("servipanel-%1").arg(getuid());
    {
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(300)) {
            probe.write("show");
            probe.waitForBytesWritten(300);
            return 0;
        }
    }
    QLocalServer::removeServer(serverName);
    QLocalServer server;
    server.listen(serverName);

    Backend *backend = Backend::create(&app);
    MainWindow win(backend);
    QObject::connect(&server, &QLocalServer::newConnection, &win, [&] {
        if (QLocalSocket *c = server.nextPendingConnection())
            c->deleteLater();
        win.showWindow();
    });

    if (!args.contains(QLatin1String("--tray")) || !QSystemTrayIcon::isSystemTrayAvailable())
        win.show();

    // Para pruebas y capturas: guarda la ventana como imagen y sale
    const QString snapshot = qEnvironmentVariable("SERVIPANEL_SNAPSHOT");
    if (!snapshot.isEmpty())
        QTimer::singleShot(1500, &win, [&] {
            win.poll();
            const bool ok = win.grab().save(snapshot);
            QApplication::exit(ok ? 0 : 1);
        });
    return app.exec();
}
