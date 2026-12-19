#include "cli.h"
#include "backend.h"
#include "dbtools.h"
#include "i18n.h"
#include "polkitrule.h"
#include "services.h"
#include "sysinfo.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QTextStream>
#include <QThread>
#include <pwd.h>
#include <unistd.h>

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

static const QStringList kCommands = {"list", "status", "start", "stop", "restart", "enable", "disable", "logs",
                                      "help", "polkit-rule", "group", "prepare", "console"};

bool isCliCommand(const QStringList &args)
{
    return !args.isEmpty() && (kCommands.contains(args.first()) || args.first() == QLatin1String("--help")
                               || args.first() == QLatin1String("-h"));
}

void printHelp()
{
    out() << "ServiPanel " SERVIPANEL_VERSION " — " << T("servicios de desarrollo de tu PC") << "\n\n"
          << T("Uso:") << "\n"
          << "  servipanel                         " << T("abre la ventana") << "\n"
          << "  servipanel --tray                  " << T("arranca directo junto al reloj") << "\n"
          << "  servipanel list                    " << T("servicios instalados y su estado") << "\n"
          << "  servipanel status SERVICIO         " << T("estado detallado") << "\n"
          << "  servipanel start|stop|restart SERVICIO [--forzar]\n"
          << "  servipanel enable|disable SERVICIO " << T("iniciar (o no) al encender la PC") << "\n"
          << "  servipanel logs SERVICIO           " << T("últimas líneas del registro") << "\n"
          << "  servipanel group list|start|stop [GRUPO]   " << T("grupos (ej. LAMP)") << "\n"
          << "  servipanel prepare mariadb|postgresql      " << T("prepara los datos la primera vez") << "\n"
          << "  servipanel console mariadb|postgresql      " << T("abre la consola de la base de datos") << "\n"
          << "  servipanel polkit-rule             " << T("muestra la regla «sin contraseña» (no instala nada)") << "\n"
          << "  servipanel --version\n\n"
          << T("SERVICIO es el nombre corto (mariadb, postgresql, apache, nginx, php-fpm, tomcat, redis,\n"
               "mongodb, docker) o el nombre de la unidad (mariadb.service).") << "\n";
    out().flush();
}

QString stateText(const ServiceState &s)
{
    if (s.failed()) return T("FALLÓ");
    if (s.active == QLatin1String("activating")) return T("INICIANDO");
    if (s.active == QLatin1String("deactivating")) return T("DETENIENDO");
    if (s.running()) return T("ACTIVO");
    return T("DETENIDO");
}

static QString portsText(const ServiceSpec &spec, const QSet<int> &listening)
{
    QStringList p;
    for (int port : spec.ports)
        p << QString::number(port) + (listening.contains(port) ? QStringLiteral("✓") : QStringLiteral("✗"));
    return p.isEmpty() ? QStringLiteral("—") : p.join(QLatin1Char(' '));
}

static QString idOf(const Service &s)
{
    return s.spec.id.startsWith(QLatin1String("custom:")) ? s.spec.name : s.spec.id;   // "mi-api"
}

// Inicia, detiene… y espera el resultado. Devuelve el código de salida.
static int runAction(Backend *b, const Service &svc, const QString &cmd, bool force)
{
    if (cmd == QLatin1String("start") && !force && !b->query(svc.unit).running()) {
        const QList<int> busy = Services::busyPorts(svc, b->listeningPorts());
        if (!busy.isEmpty()) {
            for (int port : busy) {
                const QString owner = b->portOwner(port);
                err() << svc.spec.name << ": "
                      << (owner.isEmpty() ? T("el puerto %1 ya lo usa otro programa").arg(port)
                                          : T("el puerto %1 ya lo usa «%2»").arg(port).arg(owner)) << "\n";
            }
            err() << T("Detén el otro programa o cambia el puerto. Para iniciar igual: --forzar") << "\n";
            return 1;
        }
    }
    const QString error = b->actAndWait(svc.unit, cmd);
    if (!error.isEmpty()) {
        err() << svc.spec.name << ": " << error << "\n";
        return 1;
    }
    if (cmd == QLatin1String("start") || cmd == QLatin1String("restart")) {
        // El trabajo de systemd queda en cola: al principio puede seguir figurando "inactive"
        ServiceState st;
        for (int i = 0; i < 120; ++i) {
            st = b->query(svc.unit);
            if (st.running() || st.failed() || (!st.busy() && i >= 6))
                break;
            QThread::msleep(500);
        }
        if (st.running()) {                        // un servicio "simple" figura activo y puede caer enseguida
            QThread::msleep(1500);
            st = b->query(svc.unit);
        }
        if (!st.running()) {
            err() << T("%1 no pudo iniciar (%2/%3). Revisa: servipanel logs %4").arg(svc.spec.name, st.active, st.result, idOf(svc)) << "\n";
            return 1;
        }
    }
    QString done;
    if (cmd == QLatin1String("start")) done = T("iniciado");
    else if (cmd == QLatin1String("stop")) done = T("detenido");
    else if (cmd == QLatin1String("restart")) done = T("reiniciado");
    else if (cmd == QLatin1String("enable")) done = T("se iniciará al encender la PC");
    else done = T("ya no se iniciará al encender la PC");
    out() << svc.spec.name << ": " << done << ".\n";
    out().flush();
    return 0;
}

int runCli(const QStringList &argsIn)
{
    QStringList args = argsIn;
    const bool force = args.removeAll(QStringLiteral("--forzar")) + args.removeAll(QStringLiteral("--force")) > 0;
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
            out() << T("No encontré servicios de desarrollo instalados.") << "\n";
            return 0;
        }
        const QSet<int> listening = b->listeningPorts();
        int w = 10;
        for (const Service &s : services)
            w = qMax(w, int(idOf(s).size()) + 2);
        out() << QStringLiteral("%1 %2 %3 %4 %5\n").arg(T("SERVICIO"), -w).arg(T("ESTADO"), -11).arg(T("AL INICIAR"), -11)
                     .arg(T("PUERTOS"), -12).arg(T("UNIDAD"));
        for (const Service &s : services) {
            const ServiceState st = b->query(s.unit);
            out() << QStringLiteral("%1 %2 %3 %4 %5\n")
                         .arg(idOf(s), -w)
                         .arg(stateText(st), -11)
                         .arg(st.enabled() ? T("sí") : T("no"), -11)
                         .arg(portsText(s.spec, listening), -12)
                         .arg(s.unit);
        }
        if (!missing.isEmpty())
            out() << "\n" << T("No instalados: %1").arg(missing.join(QStringLiteral(", "))) << "\n";
        return 0;
    }

    if (cmd == QLatin1String("polkit-rule")) {
        QStringList units;
        for (const Service &s : services)
            units << s.unit;
        const passwd *pw = getpwuid(getuid());
        const QString rule = PolkitRule::generate(pw ? QString::fromLocal8Bit(pw->pw_name) : QString(), units);
        if (rule.isEmpty()) {
            err() << T("No hay servicios instalados o tu nombre de usuario no es compatible.") << "\n";
            return 1;
        }
        out() << rule;
        return 0;
    }

    if (cmd == QLatin1String("group")) {
        const QString sub = args.value(1, QStringLiteral("list"));
        const QList<Group> groups = Services::groups();
        if (sub == QLatin1String("list")) {
            if (groups.isEmpty())
                out() << T("No hay grupos. Créalos desde la ventana (＋ Crear grupo).") << "\n";
            for (const Group &g : groups)
                out() << g.name << ": " << g.units.join(QStringLiteral(", ")) << "\n";
            return 0;
        }
        if (sub != QLatin1String("start") && sub != QLatin1String("stop")) {
            err() << T("Uso: servipanel group list|start|stop GRUPO") << "\n";
            return 2;
        }
        const QString name = args.mid(2).join(QLatin1Char(' '));
        const auto it = std::find_if(groups.begin(), groups.end(),
                                     [&](const Group &g) { return g.name.compare(name, Qt::CaseInsensitive) == 0; });
        if (it == groups.end()) {
            err() << T("No existe el grupo «%1». Usa «servipanel group list».").arg(name) << "\n";
            return 1;
        }
        int code = 0;
        const QList<Service> list = Services::ordered(services, it->units, sub == QLatin1String("stop"));
        for (const Service &s : list) {
            const ServiceState st = b->query(s.unit);
            if (sub == QLatin1String("start") && st.running())
                out() << s.spec.name << ": " << T("ya estaba activo") << ".\n";
            else if (sub == QLatin1String("stop") && !st.running() && !st.busy())
                out() << s.spec.name << ": " << T("ya estaba detenido") << ".\n";
            else
                code |= runAction(b, s, sub, force);
        }
        return code;
    }

    const QString key = args.value(1);
    if (key.isEmpty()) {
        err() << T("Falta el servicio. Ejemplo: servipanel %1 mariadb").arg(cmd) << "\n";
        return 2;
    }
    const Service *svc = Services::find(services, key);
    if (!svc) {
        err() << T("No encontré el servicio «%1» instalado. Usa «servipanel list» para ver los disponibles.").arg(key) << "\n";
        return 1;
    }

    if (cmd == QLatin1String("status")) {
        const ServiceState st = b->query(svc->unit);
        const QSet<int> listening = b->listeningPorts();
        auto row = [](const QString &title, const QString &value) {
            return QStringLiteral("  %1 %2\n").arg(title, -12).arg(value);
        };
        out() << svc->spec.name << " (" << svc->unit << ")\n"
              << row(T("Estado:"), QStringLiteral("%1 (%2/%3)").arg(stateText(st), st.active, st.sub))
              << row(T("Al iniciar:"), QStringLiteral("%1 (%2)").arg(st.enabled() ? T("se inicia solo") : T("no se inicia solo"), st.unitFileState))
              << row(T("Puertos:"), portsText(svc->spec, listening)
                     + (svc->portSource.isEmpty() ? QString() : QStringLiteral("  (%1)").arg(svc->portSource)));
        if (st.running()) {
            const qint64 since = QDateTime::currentMSecsSinceEpoch() / 1000 - st.activeSinceUsec / 1000000;
            out() << row(QStringLiteral("PID:"), QString::number(st.mainPid))
                  << row(T("Memoria:"), st.memory ? SysInfo::humanBytes(st.memory) : QStringLiteral("—"))
                  << row(T("Encendido:"), T("hace %1").arg(SysInfo::humanDuration(since)));
        }
        if (st.failed()) {
            out() << row(T("Motivo:"), st.result + QStringLiteral(" — ") + T("revisa: servipanel logs %1").arg(key));
            if (DbTools::isDatabase(svc->spec.id))
                out() << "  " << T("¿Primera vez? Prepara los datos con: servipanel prepare %1").arg(svc->spec.id) << "\n";
        }
        return st.failed() ? 3 : 0;
    }

    if (cmd == QLatin1String("logs")) {
        out().flush();
        return QProcess::execute(QStringLiteral("journalctl"),
                                 {QStringLiteral("-u"), svc->unit, QStringLiteral("-n"), QStringLiteral("200"),
                                  QStringLiteral("--no-pager"), QStringLiteral("-o"), QStringLiteral("short-iso")});
    }

    if (cmd == QLatin1String("prepare") || cmd == QLatin1String("console")) {
        if (!DbTools::isDatabase(svc->spec.id)) {
            err() << T("Solo para MariaDB y PostgreSQL.") << "\n";
            return 2;
        }
        if (cmd == QLatin1String("console")) {
            out().flush();
            return QProcess::execute(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), DbTools::consoleCommand(svc->spec.id)});
        }
        out() << T("Preparando %1 (te va a pedir la contraseña)…").arg(svc->spec.name) << "\n";
        out().flush();
        QString output;
        const QString r = DbTools::runPrepare(svc->spec.id, &output);
        if (r == QLatin1String("LISTO")) {
            out() << T("Listo. Ahora: servipanel start %1").arg(svc->spec.id) << "\n";
            return 0;
        }
        if (r == QLatin1String("YA") || r == QLatin1String("DEBIAN")) {
            out() << T("Ya estaba preparado; no se tocó nada.") << "\n";
            return 0;
        }
        err() << output << "\n" << T("No se pudo preparar (%1).").arg(r) << "\n";
        return 1;
    }

    // start, stop, restart, enable, disable
    return runAction(b, *svc, cmd, force);
}
