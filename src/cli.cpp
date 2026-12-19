#include "cli.h"
#include "backend.h"
#include "polkitrule.h"
#include "services.h"
#include <pwd.h>
#include <unistd.h>
#include "sysinfo.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QTextStream>
#include <QThread>
#include <cstdio>

static QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}
static QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

static const QStringList kCommands = {"list", "status", "start", "stop", "restart", "enable", "disable", "logs", "help",
                                      "polkit-rule"};

bool isCliCommand(const QStringList &args)
{
    return !args.isEmpty() && (kCommands.contains(args.first()) || args.first() == QLatin1String("--help")
                               || args.first() == QLatin1String("-h"));
}

void printHelp()
{
    out() << "ServiPanel " SERVIPANEL_VERSION " — servicios de desarrollo de tu PC\n\n"
             "Uso:\n"
             "  servipanel                      abre la ventana\n"
             "  servipanel --tray               arranca directo en la bandeja\n"
             "  servipanel list                 servicios instalados y su estado\n"
             "  servipanel status SERVICIO      estado detallado\n"
             "  servipanel start|stop|restart SERVICIO\n"
             "  servipanel enable|disable SERVICIO   iniciar (o no) al encender la PC\n"
             "  servipanel logs SERVICIO        últimas líneas del registro\n"
             "  servipanel polkit-rule          muestra la regla «sin contraseña» para tu usuario (no instala nada)\n"
             "  servipanel --version\n\n"
             "SERVICIO es el nombre corto (mariadb, postgresql, apache, nginx, php-fpm, tomcat, redis,\n"
             "mongodb, docker) o el nombre de la unidad (mariadb.service).\n";
    out().flush();
}

QString stateText(const ServiceState &s)
{
    if (s.failed()) return QStringLiteral("FALLÓ");
    if (s.active == QLatin1String("activating")) return QStringLiteral("INICIANDO");
    if (s.active == QLatin1String("deactivating")) return QStringLiteral("DETENIENDO");
    if (s.running()) return QStringLiteral("ACTIVO");
    return QStringLiteral("DETENIDO");
}

static QString portsText(const ServiceSpec &spec, const QSet<int> &listening)
{
    QStringList p;
    for (int port : spec.ports)
        p << QString::number(port) + (listening.contains(port) ? QStringLiteral("✓") : QStringLiteral("✗"));
    return p.isEmpty() ? QStringLiteral("—") : p.join(QLatin1Char(' '));
}

int runCli(const QStringList &args)
{
    const QString cmd = args.value(0);
    if (cmd == QLatin1String("help") || cmd == QLatin1String("--help") || cmd == QLatin1String("-h")) {
        printHelp();
        return 0;
    }
    Backend *b = Backend::create(qApp);
    QString why;
    if (!b->available(&why)) {
        err() << "ServiPanel: " << why << "\n";
        return 2;
    }
    QStringList missing;
    const QList<Service> services = Services::resolve(b, &missing);

    if (cmd == QLatin1String("list")) {
        if (services.isEmpty()) {
            out() << "No encontré servicios de desarrollo instalados.\n";
            return 0;
        }
        const QSet<int> listening = SysInfo::listeningPorts();
        auto idOf = [](const Service &s) {
            return s.spec.id.startsWith(QLatin1String("custom:")) ? s.spec.name : s.spec.id;   // "mi-api"
        };
        int w = 10;
        for (const Service &s : services)
            w = qMax(w, int(idOf(s).size()) + 2);
        out() << QStringLiteral("%1 %2 %3 %4 %5\n").arg("SERVICIO", -w).arg("ESTADO", -11).arg("AL INICIAR", -11)
                     .arg("PUERTOS", -12).arg("UNIDAD");
        for (const Service &s : services) {
            const ServiceState st = b->query(s.unit);
            out() << QStringLiteral("%1 %2 %3 %4 %5\n")
                         .arg(idOf(s), -w)
                         .arg(stateText(st), -11)
                         .arg(st.enabled() ? QStringLiteral("sí") : QStringLiteral("no"), -11)
                         .arg(portsText(s.spec, listening), -12)
                         .arg(s.unit);
        }
        if (!missing.isEmpty())
            out() << "\nNo instalados: " << missing.join(QStringLiteral(", ")) << "\n";
        return 0;
    }

    if (cmd == QLatin1String("polkit-rule")) {
        QStringList units;
        for (const Service &s : services)
            units << s.unit;
        const passwd *pw = getpwuid(getuid());
        const QString rule = PolkitRule::generate(pw ? QString::fromLocal8Bit(pw->pw_name) : QString(), units);
        if (rule.isEmpty()) {
            err() << "No hay servicios instalados o tu nombre de usuario no es compatible.\n";
            return 1;
        }
        out() << rule;
        return 0;
    }

    const QString key = args.value(1);
    if (key.isEmpty()) {
        err() << "Falta el servicio. Ejemplo: servipanel " << cmd << " mariadb\n";
        return 2;
    }
    const Service *svc = Services::find(services, key);
    if (!svc) {
        err() << "No encontré el servicio «" << key << "» instalado. Usa «servipanel list» para ver los disponibles.\n";
        return 1;
    }

    if (cmd == QLatin1String("status")) {
        const ServiceState st = b->query(svc->unit);
        const QSet<int> listening = SysInfo::listeningPorts();
        out() << svc->spec.name << " (" << svc->unit << ")\n"
              << "  Estado:      " << stateText(st) << " (" << st.active << "/" << st.sub << ")\n"
              << "  Al iniciar:  " << (st.enabled() ? "se inicia solo" : "no se inicia solo") << " (" << st.unitFileState << ")\n"
              << "  Puertos:     " << portsText(svc->spec, listening) << "\n";
        if (st.running()) {
            const qint64 since = QDateTime::currentMSecsSinceEpoch() / 1000 - st.activeSinceUsec / 1000000;
            out() << "  PID:         " << st.mainPid << "\n"
                  << "  Memoria:     " << (st.memory ? SysInfo::humanBytes(st.memory) : QStringLiteral("—")) << "\n"
                  << "  Encendido:   hace " << SysInfo::humanDuration(since) << "\n";
        }
        if (st.failed())
            out() << "  Motivo:      " << st.result << " — revisa: servipanel logs " << key << "\n";
        return st.failed() ? 3 : 0;
    }

    if (cmd == QLatin1String("logs")) {
        out().flush();
        return QProcess::execute(QStringLiteral("journalctl"),
                                 {QStringLiteral("-u"), svc->unit, QStringLiteral("-n"), QStringLiteral("200"),
                                  QStringLiteral("--no-pager"), QStringLiteral("-o"), QStringLiteral("short-iso")});
    }

    // start, stop, restart, enable, disable
    const QString error = b->actAndWait(svc->unit, cmd);
    if (!error.isEmpty()) {
        err() << svc->spec.name << ": " << error << "\n";
        return 1;
    }
    if (cmd == QLatin1String("start") || cmd == QLatin1String("restart")) {
        // Esperar a que termine de iniciar (máx. 60 s)
        ServiceState st;
        // El trabajo de systemd queda en cola: al principio puede seguir figurando "inactive"
        for (int i = 0; i < 120; ++i) {
            st = b->query(svc->unit);
            if (st.running() || st.failed() || (!st.busy() && i >= 6))
                break;
            QThread::msleep(500);
        }
        if (st.running()) {                        // un servicio "simple" figura activo y puede caer enseguida
            QThread::msleep(1500);
            st = b->query(svc->unit);
        }
        if (!st.running()) {
            err() << svc->spec.name << " no pudo iniciar (" << st.active << "/" << st.result
                  << "). Revisa: servipanel logs " << key << "\n";
            return 1;
        }
    }
    static const QHash<QString, QString> done = {
        {"start", "iniciado"}, {"stop", "detenido"}, {"restart", "reiniciado"},
        {"enable", "se iniciará al encender la PC"}, {"disable", "ya no se iniciará al encender la PC"}};
    out() << svc->spec.name << ": " << done.value(cmd) << ".\n";
    return 0;
}
