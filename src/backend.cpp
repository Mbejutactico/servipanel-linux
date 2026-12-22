#include "backend.h"
#include "i18n.h"
#include "sysinfo.h"
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <memory>

static const QString SD = QStringLiteral("org.freedesktop.systemd1");
static const QString SD_PATH = QStringLiteral("/org/freedesktop/systemd1");
static const QString SD_MANAGER = QStringLiteral("org.freedesktop.systemd1.Manager");
static const QString PROPS = QStringLiteral("org.freedesktop.DBus.Properties");

Backend *Backend::create(QObject *parent)
{
    if (qEnvironmentVariableIntValue("SERVIPANEL_DEMO") == 1)
        return new DemoBackend(parent);
    return new SystemdBackend(parent);
}

QSet<int> Backend::listeningPorts() { return SysInfo::listeningPorts(); }
QString Backend::portOwner(int port) { return SysInfo::portOwner(port); }

QSet<int> DemoBackend::listeningPorts()
{
    QSet<int> ports = busy;
    static const QHash<QString, QList<int>> defaults = {
        {"mariadb.service", {3306}}, {"postgresql.service", {5432}}, {"httpd.service", {80, 443}},
        {"tomcat10.service", {8080}}, {"valkey.service", {6379}}, {"servipanel-sitios.service", {443}}};
    for (auto it = m_units.cbegin(); it != m_units.cend(); ++it)
        if (it->running())
            for (int p : defaults.value(it.key()))
                ports.insert(p);
    return ports;
}

QString DemoBackend::portOwner(int port) { return busy.contains(port) ? QStringLiteral("otro-programa") : QString(); }

bool Backend::validVerb(const QString &verb)
{
    static const QStringList verbs = {"start", "stop", "restart", "enable", "disable"};
    return verbs.contains(verb);
}

QString Backend::actAndWait(const QString &unit, const QString &verb, int timeoutMs)
{
    QEventLoop loop;
    QString error = T("No hubo respuesta de systemd.");
    auto conn = connect(this, &Backend::actionFinished, &loop,
                        [&](const QString &u, const QString &v, bool ok, const QString &err) {
                            if (u != unit || v != verb)
                                return;
                            error = ok ? QString() : err;
                            loop.quit();
                        });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    act(unit, verb);
    loop.exec();
    disconnect(conn);
    return error;
}

// ---------------------------------------------------------------- systemd real

bool SystemdBackend::available(QString *why)
{
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        if (why) *why = T("No hay conexión con el bus del sistema (D-Bus).");
        return false;
    }
    if (!bus.interface()->isServiceRegistered(SD)) {
        if (why) *why = T("Este sistema no usa systemd.");
        return false;
    }
    return true;
}

static QDBusMessage callSd(const QDBusMessage &m)
{
    return QDBusConnection::systemBus().call(m, QDBus::Block, 1500);
}

static QDBusMessage getAllMsg(const QString &path, const QString &iface)
{
    QDBusMessage m = QDBusMessage::createMethodCall(SD, path, PROPS, QStringLiteral("GetAll"));
    m << iface;
    return m;
}

static QVariantMap mapOf(const QDBusMessage &r)
{
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
        return {};
    return qdbus_cast<QVariantMap>(r.arguments().constFirst());
}

static const QString IFACE_UNIT = QStringLiteral("org.freedesktop.systemd1.Unit");
static const QString IFACE_SERVICE = QStringLiteral("org.freedesktop.systemd1.Service");

ServiceState SystemdBackend::fromProps(const QString &unit, const QVariantMap &u, const QVariantMap &sv)
{
    ServiceState s;
    s.unit = unit;
    const QString load = u.value(QStringLiteral("LoadState")).toString();
    s.exists = load == QLatin1String("loaded") || load == QLatin1String("masked");
    if (!s.exists)
        return s;
    s.description = u.value(QStringLiteral("Description")).toString();
    s.active = u.value(QStringLiteral("ActiveState")).toString();
    s.sub = u.value(QStringLiteral("SubState")).toString();
    s.unitFileState = u.value(QStringLiteral("UnitFileState")).toString();
    s.activeSinceUsec = qint64(u.value(QStringLiteral("ActiveEnterTimestamp")).toULongLong());
    s.mainPid = sv.value(QStringLiteral("MainPID")).toUInt();
    s.result = sv.value(QStringLiteral("Result")).toString();
    const quint64 none = std::numeric_limits<quint64>::max();
    const quint64 mem = sv.value(QStringLiteral("MemoryCurrent"), QVariant::fromValue(none)).toULongLong();
    s.memory = mem == none ? 0 : mem;
    s.cpuNsec = sv.value(QStringLiteral("CPUUsageNSec"), QVariant::fromValue(none)).toULongLong();
    return s;
}

ServiceState SystemdBackend::query(const QString &unit)
{
    QString path = m_paths.value(unit);
    if (path.isEmpty()) {
        QDBusMessage m = QDBusMessage::createMethodCall(SD, SD_PATH, SD_MANAGER, QStringLiteral("LoadUnit"));
        m << unit;
        const QDBusMessage r = callSd(m);
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
            return m_cache.value(unit, ServiceState::unknown(unit));
        path = qdbus_cast<QDBusObjectPath>(r.arguments().constFirst()).path();
        if (path.isEmpty())
            return ServiceState::unknown(unit);
        m_paths.insert(unit, path);
    }
    const QDBusMessage ru = callSd(getAllMsg(path, IFACE_UNIT));
    if (ru.type() != QDBusMessage::ReplyMessage)
        return m_cache.value(unit, ServiceState::unknown(unit));
    const ServiceState s = fromProps(unit, mapOf(ru), mapOf(callSd(getAllMsg(path, IFACE_SERVICE))));
    if (!s.exists)
        m_paths.remove(unit);              // puede instalarse más tarde
    m_cache.insert(unit, s);
    return s;
}

void SystemdBackend::refresh(const QString &unit)
{
    if (m_inflight.contains(unit))         // el pedido anterior todavía no volvió (systemd lento)
        return;
    m_inflight.insert(unit);
    const QString path = m_paths.value(unit);
    if (!path.isEmpty()) {
        fetchProps(unit, path);
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(SD, SD_PATH, SD_MANAGER, QStringLiteral("LoadUnit"));
    m << unit;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, unit](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        const QDBusMessage r = call->reply();
        const QString p = r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()
                        ? qdbus_cast<QDBusObjectPath>(r.arguments().constFirst()).path() : QString();
        if (p.isEmpty()) {
            m_inflight.remove(unit);
            return;
        }
        m_paths.insert(unit, p);
        fetchProps(unit, p);
    });
}

void SystemdBackend::fetchProps(const QString &unit, const QString &path)
{
    auto bus = QDBusConnection::systemBus();
    auto *wu = new QDBusPendingCallWatcher(bus.asyncCall(getAllMsg(path, IFACE_UNIT), 10000), this);
    auto *ws = new QDBusPendingCallWatcher(bus.asyncCall(getAllMsg(path, IFACE_SERVICE), 10000), this);
    auto pending = std::make_shared<int>(2);
    auto done = [this, unit, wu, ws, pending](QDBusPendingCallWatcher *) {
        if (--*pending > 0)
            return;
        const QDBusMessage ru = wu->reply(), rs = ws->reply();
        wu->deleteLater();
        ws->deleteLater();
        m_inflight.remove(unit);
        if (ru.type() != QDBusMessage::ReplyMessage)
            return;                        // sin respuesta: se mantiene el último estado conocido
        const ServiceState s = fromProps(unit, mapOf(ru), mapOf(rs));
        if (!s.exists)
            m_paths.remove(unit);
        m_cache.insert(unit, s);
        Q_EMIT stateUpdated(unit);
    };
    connect(wu, &QDBusPendingCallWatcher::finished, this, done);
    connect(ws, &QDBusPendingCallWatcher::finished, this, done);
}

QString SystemdBackend::friendlyError(const QString &name, const QString &message)
{
    if (name.endsWith(QLatin1String("AccessDenied")) || name.endsWith(QLatin1String("InteractiveAuthorizationRequired"))
        || message.contains(QLatin1String("authoriz"), Qt::CaseInsensitive))
        return T("No se autorizó la acción (contraseña cancelada o sin permiso).");
    if (name.endsWith(QLatin1String("NoSuchUnit")))
        return T("El servicio no está instalado.");
    if (name.endsWith(QLatin1String("NoReply")) || name.endsWith(QLatin1String("Timeout")))
        return T("systemd no respondió a tiempo.");
    return message.isEmpty() ? name : message;
}

void SystemdBackend::act(const QString &unit, const QString &verb)
{
    if (!validVerb(verb)) {
        QTimer::singleShot(0, this, [=] { Q_EMIT actionFinished(unit, verb, false, T("Acción desconocida.")); });
        return;
    }
    QDBusMessage m;
    if (verb == QLatin1String("enable") || verb == QLatin1String("disable")) {
        m = QDBusMessage::createMethodCall(SD, SD_PATH, SD_MANAGER,
                                           verb == QLatin1String("enable") ? QStringLiteral("EnableUnitFiles")
                                                                           : QStringLiteral("DisableUnitFiles"));
        m << QStringList{unit} << false;              // runtime = false (permanente)
        if (verb == QLatin1String("enable"))
            m << false;                                // force = false
    } else {
        const QString method = verb == QLatin1String("start") ? QStringLiteral("StartUnit")
                             : verb == QLatin1String("stop")  ? QStringLiteral("StopUnit")
                                                              : QStringLiteral("RestartUnit");
        m = QDBusMessage::createMethodCall(SD, SD_PATH, SD_MANAGER, method);
        m << unit << QStringLiteral("replace");
    }
    m.setInteractiveAuthorizationAllowed(true);        // polkit puede pedir la contraseña
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 180000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [=](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (call->isError()) {
            const QDBusError e = call->error();
            Q_EMIT actionFinished(unit, verb, false, friendlyError(e.name(), e.message()));
            return;
        }
        if (verb == QLatin1String("enable") || verb == QLatin1String("disable")) {
            // Que systemd vuelva a leer el estado de inicio; si no se autoriza, no importa
            QDBusMessage reload = QDBusMessage::createMethodCall(SD, SD_PATH, SD_MANAGER, QStringLiteral("Reload"));
            QDBusConnection::systemBus().call(reload, QDBus::NoBlock);
            m_paths.remove(unit);
        }
        Q_EMIT actionFinished(unit, verb, true, QString());
    });
}

// ---------------------------------------------------------------- simulación

DemoBackend::DemoBackend(QObject *parent) : Backend(parent)
{
    m_startNs = QDateTime::currentMSecsSinceEpoch() * 1000000LL;
    auto add = [&](const QString &unit, const QString &active, const QString &file, uint pid, quint64 mb,
                   const QString &desc) {
        ServiceState s;
        s.unit = unit;
        s.exists = true;
        s.description = desc;
        s.active = active;
        s.sub = active == QLatin1String("active") ? QStringLiteral("running") : QStringLiteral("dead");
        s.unitFileState = file;
        s.mainPid = active == QLatin1String("active") ? pid : 0;
        s.memory = active == QLatin1String("active") ? mb * 1024 * 1024 : 0;
        s.cpuNsec = 0;
        s.activeSinceUsec = (QDateTime::currentMSecsSinceEpoch() - 2 * 3600 * 1000 - 17 * 60 * 1000) * 1000LL;
        s.result = active == QLatin1String("failed") ? QStringLiteral("exit-code") : QStringLiteral("success");
        m_units.insert(unit, s);
    };
    add(QStringLiteral("mariadb.service"), "active", "enabled", 1201, 96, "MariaDB database server");
    add(QStringLiteral("postgresql.service"), "inactive", "disabled", 0, 0, "PostgreSQL database server");
    add(QStringLiteral("httpd.service"), "active", "disabled", 1388, 23, "Apache Web Server");
    add(QStringLiteral("php-fpm.service"), "active", "disabled", 1390, 41, "The PHP FastCGI Process Manager");
    add(QStringLiteral("tomcat10.service"), "failed", "disabled", 0, 0, "Tomcat 10 servlet container");
    add(QStringLiteral("valkey.service"), "inactive", "disabled", 0, 0, "Advanced key-value store");
    add(QStringLiteral("docker.service"), "active", "enabled", 1502, 58, "Docker Application Container Engine");
    add(QStringLiteral("servipanel-sitios.service"), "active", "enabled", 1610, 19, "ServiPanel: sitios locales con HTTPS");
}

void DemoBackend::refresh(const QString &unit)
{
    m_cache.insert(unit, query(unit));
    Q_EMIT stateUpdated(unit);
}

ServiceState DemoBackend::query(const QString &unit)
{
    ServiceState s = m_units.value(unit);
    s.unit = unit;
    if (s.exists && s.running()) {
        // CPU simulada: sube de a poco para que se vea un porcentaje
        const qint64 now = QDateTime::currentMSecsSinceEpoch() * 1000000LL;
        s.cpuNsec = quint64((now - m_startNs) / 50);
    }
    return s;
}

void DemoBackend::setState(const QString &unit, const QString &active)
{
    if (!m_units.contains(unit))
        return;
    ServiceState &s = m_units[unit];
    s.active = active;
    s.sub = active == QLatin1String("active") ? QStringLiteral("running") : QStringLiteral("dead");
    s.mainPid = active == QLatin1String("active") ? 4242 : 0;
    s.memory = active == QLatin1String("active") ? 64ULL * 1024 * 1024 : 0;
    s.activeSinceUsec = QDateTime::currentMSecsSinceEpoch() * 1000LL;
}

void DemoBackend::act(const QString &unit, const QString &verb)
{
    if (!m_units.contains(unit) || !validVerb(verb)) {
        QTimer::singleShot(0, this, [=] {
            Q_EMIT actionFinished(unit, verb, false, T("El servicio no está instalado."));
        });
        return;
    }
    if (verb == QLatin1String("enable") || verb == QLatin1String("disable")) {
        m_units[unit].unitFileState = verb == QLatin1String("enable") ? QStringLiteral("enabled") : QStringLiteral("disabled");
        QTimer::singleShot(0, this, [=] { Q_EMIT actionFinished(unit, verb, true, QString()); });
        return;
    }
    setState(unit, verb == QLatin1String("stop") ? QStringLiteral("deactivating") : QStringLiteral("activating"));
    QTimer::singleShot(600, this, [=] {
        setState(unit, verb == QLatin1String("stop") ? QStringLiteral("inactive") : QStringLiteral("active"));
        Q_EMIT actionFinished(unit, verb, true, QString());
    });
}
