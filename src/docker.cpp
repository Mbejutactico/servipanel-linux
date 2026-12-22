#include "docker.h"
#include "i18n.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QRegularExpression>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <memory>

// Códigos propios (negativos) cuando no hubo respuesta HTTP
enum { kNoSocket = -1, kNoPermission = -2, kRefused = -3, kTimeout = -4, kOther = -5 };

QList<int> Container::publishedPorts() const
{
    QList<int> out;
    for (const PortMap &p : ports)
        if (p.publicPort > 0 && p.type != QLatin1String("udp") && !out.contains(p.publicPort))
            out << p.publicPort;
    std::sort(out.begin(), out.end());
    return out;
}

namespace DockerApi {

bool parseResponse(const QByteArray &raw, int *status, QByteArray *body, QHash<QByteArray, QByteArray> *headers)
{
    const qsizetype end = raw.indexOf("\r\n\r\n");
    if (end < 0 || !raw.startsWith("HTTP/1."))
        return false;
    const QList<QByteArray> lines = raw.left(end).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    bool ok = false;
    const int code = first.value(1).toInt(&ok);
    if (!ok)
        return false;
    QHash<QByteArray, QByteArray> h;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype c = lines.at(i).indexOf(':');
        if (c > 0)
            h.insert(lines.at(i).left(c).trimmed().toLower(), lines.at(i).mid(c + 1).trimmed());
    }
    QByteArray data = raw.mid(end + 4);
    if (h.value("transfer-encoding").toLower().contains("chunked")) {
        QByteArray out;
        qsizetype pos = 0;
        while (true) {
            const qsizetype eol = data.indexOf("\r\n", pos);
            if (eol < 0)
                return false;
            bool hexOk = false;
            const qsizetype size = data.mid(pos, eol - pos).split(';').value(0).trimmed().toLongLong(&hexOk, 16);
            if (!hexOk || size < 0)
                return false;
            if (size == 0)
                break;
            if (eol + 2 + size > data.size())
                return false;
            out += data.mid(eol + 2, size);
            pos = eol + 2 + size + 2;
        }
        data = out;
    } else if (h.contains("content-length")) {
        const qsizetype len = h.value("content-length").toLongLong();
        if (data.size() < len)
            return false;
        data.truncate(len);
    }
    *status = code;
    *body = data;
    if (headers)
        *headers = h;
    return true;
}

QList<Container> parseContainers(const QByteArray &json)
{
    static const QRegularExpression exited(QStringLiteral("^Exited \\((\\d+)\\)"));
    QList<Container> out;
    const QJsonArray arr = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        Container c;
        c.id = o.value(QLatin1String("Id")).toString();
        c.name = o.value(QLatin1String("Names")).toArray().first().toString();
        if (c.name.startsWith(QLatin1Char('/')))
            c.name.remove(0, 1);
        if (c.name.isEmpty())
            c.name = c.id.left(12);
        c.image = o.value(QLatin1String("Image")).toString();
        if (c.image.startsWith(QLatin1String("sha256:")))
            c.image = c.image.mid(7, 12);
        c.state = o.value(QLatin1String("State")).toString();
        c.status = o.value(QLatin1String("Status")).toString();
        c.project = o.value(QLatin1String("Labels")).toObject().value(QLatin1String("com.docker.compose.project")).toString();
        const QRegularExpressionMatch m = exited.match(c.status);
        if (m.hasMatch())
            c.exitCode = m.captured(1).toInt();
        const QJsonArray ports = o.value(QLatin1String("Ports")).toArray();
        for (const QJsonValue &pv : ports) {
            const QJsonObject p = pv.toObject();
            PortMap pm{p.value(QLatin1String("PrivatePort")).toInt(), p.value(QLatin1String("PublicPort")).toInt(),
                       p.value(QLatin1String("Type")).toString()};
            bool dup = false;          // Docker repite cada puerto para IPv4 e IPv6
            for (const PortMap &x : std::as_const(c.ports))
                dup |= x.privatePort == pm.privatePort && x.publicPort == pm.publicPort && x.type == pm.type;
            if (!dup)
                c.ports << pm;
        }
        if (!c.id.isEmpty())
            out << c;
    }
    std::sort(out.begin(), out.end(), [](const Container &a, const Container &b) {
        if (a.project != b.project) {
            if (a.project.isEmpty() || b.project.isEmpty())
                return b.project.isEmpty();        // los de Compose primero, agrupados
            return a.project < b.project;
        }
        return a.name < b.name;
    });
    return out;
}

// "2026-12-22T14:37:27.899702221Z" -> µs desde 1970
static qint64 parseStamp(const QByteArray &s)
{
    if (s.size() < 20 || s.at(4) != '-' || s.at(10) != 'T')
        return 0;
    const QDateTime local = QDateTime::fromString(QString::fromLatin1(s.left(19)), QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
    if (!local.isValid())
        return 0;
    const QDateTime dt(local.date(), local.time(), QTimeZone::utc());
    qint64 usec = dt.toMSecsSinceEpoch() * 1000;
    if (s.size() > 20 && s.at(19) == '.') {
        QByteArray frac;
        for (qsizetype i = 20; i < s.size() && frac.size() < 6 && s.at(i) >= '0' && s.at(i) <= '9'; ++i)
            frac += s.at(i);
        usec += frac.leftJustified(6, '0').toLongLong();
    }
    return usec;
}

QList<LogLine> parseLogs(const QByteArray &body, bool multiplexed)
{
    // Se juntan los pedazos de cada salida (stdout/stderr) y después se separan por línea
    QList<QPair<int, QByteArray>> chunks;
    if (multiplexed) {
        qsizetype pos = 0;
        while (pos + 8 <= body.size()) {
            const int stream = uchar(body.at(pos));
            const quint32 size = (quint32(uchar(body.at(pos + 4))) << 24) | (quint32(uchar(body.at(pos + 5))) << 16)
                               | (quint32(uchar(body.at(pos + 6))) << 8) | quint32(uchar(body.at(pos + 7)));
            pos += 8;
            chunks << qMakePair(stream, body.mid(pos, size));
            pos += size;
        }
    } else {
        chunks << qMakePair(1, body);
    }
    QList<LogLine> out;
    QHash<int, QByteArray> pending;
    auto flush = [&](int stream, const QByteArray &rawLine) {
        QByteArray line = rawLine;
        if (line.endsWith('\r'))
            line.chop(1);
        LogLine l;
        const qsizetype sp = line.indexOf(' ');
        const qint64 usec = sp > 0 ? parseStamp(line.left(sp)) : 0;
        if (usec > 0) {
            l.usec = usec;
            line = line.mid(sp + 1);
        }
        l.text = QString::fromUtf8(line);
        if (stream == 2)
            l.source = QStringLiteral("stderr");
        out << l;
    };
    for (const auto &[stream, data] : std::as_const(chunks)) {
        QByteArray buf = pending.take(stream) + data;
        qsizetype nl;
        while ((nl = buf.indexOf('\n')) >= 0) {
            flush(stream, buf.left(nl));
            buf.remove(0, nl + 1);
        }
        if (!buf.isEmpty())
            pending.insert(stream, buf);
    }
    for (auto it = pending.cbegin(); it != pending.cend(); ++it)
        flush(it.key(), it.value());
    return out;
}

QString errorMessage(const QByteArray &body)
{
    const QString m = QJsonDocument::fromJson(body).object().value(QLatin1String("message")).toString();
    return m.isEmpty() ? QString::fromUtf8(body).trimmed().left(300) : m;
}

bool validRef(const QString &ref)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,254}$"));
    return re.match(ref).hasMatch();
}

} // namespace DockerApi

// ---------------------------------------------------------------- cliente

Docker::Docker(QObject *parent) : QObject(parent)
{
    m_demo = qEnvironmentVariableIntValue("SERVIPANEL_DEMO") == 1 && !qEnvironmentVariableIsSet("SERVIPANEL_DOCKER_SOCKET");
    m_socket = findSocket();
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(250);
    connect(m_debounce, &QTimer::timeout, this, &Docker::refresh);
    if (m_demo)
        demoInit();
}

void Docker::poll()
{
    if (m_demo || !m_dockerRunning) {
        stopEvents();
        refresh();                                  // no toca el socket (ver refresh)
        return;
    }
    if (m_eventsUp) {
        // Docker avisa cada cambio (y si la conexión se corta, se nota y se vuelve a preguntar):
        // solo una pregunta de control cada 2 minutos
        if (!m_lastRefresh.isValid() || m_lastRefresh.elapsed() > 120000)
            refresh();
        return;
    }
    // Sin eventos todavía (o se cortaron): se pregunta como siempre y se reintenta escucharlos cada 10 s
    if (!m_events && (!m_lastTry.isValid() || m_lastTry.elapsed() > 10000))
        startEvents();
    refresh();
}

void Docker::startEvents()
{
    m_lastTry.start();
    m_eventsBuf.clear();
    auto *s = new QLocalSocket(this);
    m_events = s;
    connect(s, &QLocalSocket::connected, this, [s] {
        // Solo los de contenedores: crear, iniciar, detener, borrar, morir, pausar…
        s->write("GET /events?filters=%7B%22type%22%3A%5B%22container%22%5D%7D HTTP/1.1\r\nHost: docker\r\n"
                 "User-Agent: ServiPanel\r\n\r\n");
    });
    connect(s, &QLocalSocket::readyRead, this, [this, s] {
        const QByteArray data = s->readAll();
        if (!m_eventsUp) {
            m_eventsBuf += data;
            const qsizetype end = m_eventsBuf.indexOf("\r\n\r\n");
            if (end < 0)
                return;
            if (!m_eventsBuf.startsWith("HTTP/1.1 200") && !m_eventsBuf.startsWith("HTTP/1.0 200")) {
                stopEvents();                       // esta versión no tiene eventos: se sigue preguntando
                return;
            }
            m_eventsUp = true;
            const bool more = m_eventsBuf.size() > end + 4;
            m_eventsBuf.clear();
            refresh();                              // desde ahora, la lista solo se pide cuando algo cambia
            if (!more)
                return;
        }
        m_debounce->start();
    });
    auto down = [this, s] {
        if (m_events != s)
            return;
        m_eventsUp = false;
        m_events = nullptr;
        s->deleteLater();
    };
    connect(s, &QLocalSocket::disconnected, this, down);
    connect(s, &QLocalSocket::errorOccurred, this, down);
    s->connectToServer(m_socket);
}

void Docker::stopEvents()
{
    m_eventsUp = false;
    if (QLocalSocket *s = m_events.data()) {
        m_events = nullptr;
        s->disconnect(this);
        s->abort();
        s->deleteLater();
    }
}

QString Docker::contextSocket()
{
    QString dir = qEnvironmentVariable("DOCKER_CONFIG");
    if (dir.isEmpty())
        dir = QDir::homePath() + QStringLiteral("/.docker");
    QString name = qEnvironmentVariable("DOCKER_CONTEXT");
    if (name.isEmpty()) {
        QFile cfg(dir + QStringLiteral("/config.json"));
        if (cfg.open(QIODevice::ReadOnly))
            name = QJsonDocument::fromJson(cfg.readAll()).object().value(QLatin1String("currentContext")).toString();
    }
    if (name.isEmpty() || name == QLatin1String("default"))
        return {};
    // Como el comando docker: contexts/meta/<sha256 del nombre>/meta.json
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex());
    QFile meta(dir + QStringLiteral("/contexts/meta/") + hash + QStringLiteral("/meta.json"));
    if (!meta.open(QIODevice::ReadOnly))
        return {};
    const QString host = QJsonDocument::fromJson(meta.readAll()).object().value(QLatin1String("Endpoints")).toObject()
                             .value(QLatin1String("docker")).toObject().value(QLatin1String("Host")).toString();
    return host.startsWith(QLatin1String("unix://")) ? host.mid(7) : QString();
}

QString Docker::engineName() const
{
    if (m_socket.contains(QLatin1String("/.docker/desktop/")))
        return QStringLiteral("Docker Desktop");
    if (m_socket.contains(QLatin1String("podman")))
        return QStringLiteral("Podman");
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!run.isEmpty() && m_socket.startsWith(run))
        return T("Docker sin root");
    return QStringLiteral("Docker");
}

QString Docker::findSocket()
{
    const QString forced = qEnvironmentVariable("SERVIPANEL_DOCKER_SOCKET");
    if (!forced.isEmpty())
        return forced;
    const QString host = qEnvironmentVariable("DOCKER_HOST");
    if (host.startsWith(QLatin1String("unix://")))
        return host.mid(7);
    const QString context = contextSocket();
    if (!context.isEmpty())
        return context;
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QStringList candidates = {QStringLiteral("/var/run/docker.sock"), QStringLiteral("/run/docker.sock"),
                                    run.isEmpty() ? QString() : run + QStringLiteral("/docker.sock"),
                                    run.isEmpty() ? QString() : run + QStringLiteral("/podman/podman.sock"),
                                    QStringLiteral("/run/podman/podman.sock")};
    for (const QString &c : candidates)
        if (!c.isEmpty() && QFileInfo::exists(c))
            return c;
    return QStringLiteral("/var/run/docker.sock");
}

void Docker::setDockerRunning(bool running)
{
    // Solo importa para el Docker del sistema; el de tu usuario (sin root) o Podman no dependen de docker.service
    const bool system = m_socket == QLatin1String("/var/run/docker.sock") || m_socket == QLatin1String("/run/docker.sock");
    m_dockerRunning = running || !system || m_demo;
    if (!m_dockerRunning)
        stopEvents();
}

QString Docker::statusText() const
{
    // Docker Desktop: es un programa que se abre (no un servicio del sistema)
    if (engineName() == QLatin1String("Docker Desktop")
        && (m_status == Status::NoSocket || m_status == Status::Stopped))
        return T("Docker Desktop no está abierto. Ábrelo para ver tus contenedores.");
    switch (m_status) {
    case Status::NoSocket:
        return T("No encontré Docker funcionando en esta PC.");
    case Status::NoPermission:
        return T("Tu usuario no puede usar Docker. Agrégalo al grupo docker (sudo usermod -aG docker $USER) y vuelve a "
                 "iniciar sesión. Ojo: ese grupo equivale a tener permisos de administrador.");
    case Status::Stopped:
        return T("Docker está detenido. Enciéndelo arriba para ver tus contenedores.");
    case Status::Error:
        return T("No se pudo leer la lista de contenedores: %1").arg(m_error);
    case Status::Unknown:
    case Status::Ok:
        break;
    }
    return {};
}

void Docker::request(const QByteArray &method, const QString &path, Reply done, int timeoutMs)
{
    auto *s = new QLocalSocket(this);
    auto buf = std::make_shared<QByteArray>();
    auto over = std::make_shared<bool>(false);
    auto *timer = new QTimer(s);
    timer->setSingleShot(true);
    auto finish = [=](int code, const QString &error) {
        if (*over)
            return;
        *over = true;
        timer->stop();
        s->disconnect(this);
        s->disconnect(timer);
        int status = code;
        QByteArray body;
        QHash<QByteArray, QByteArray> headers;
        QString err = error;
        if (code == 0 && !DockerApi::parseResponse(*buf, &status, &body, &headers)) {
            status = kOther;
            err = T("Docker respondió algo que no entiendo.");
        }
        s->abort();
        s->deleteLater();
        done(status, body, headers, err);
    };
    connect(s, &QLocalSocket::connected, this, [=] {
        s->write(method + ' ' + path.toUtf8() + " HTTP/1.1\r\nHost: docker\r\nUser-Agent: ServiPanel\r\n"
                 "Connection: close\r\nContent-Length: 0\r\n\r\n");
    });
    connect(s, &QLocalSocket::readyRead, this, [=] { buf->append(s->readAll()); });
    connect(s, &QLocalSocket::disconnected, this, [=] {
        buf->append(s->readAll());
        finish(0, QString());
    });
    connect(s, &QLocalSocket::errorOccurred, this, [=](QLocalSocket::LocalSocketError e) {
        switch (e) {
        case QLocalSocket::PeerClosedError: return;            // lo resuelve "disconnected"
        case QLocalSocket::ServerNotFoundError: finish(kNoSocket, T("No hay socket de Docker.")); return;
        case QLocalSocket::SocketAccessError: finish(kNoPermission, T("Sin permiso para usar Docker.")); return;
        case QLocalSocket::ConnectionRefusedError: finish(kRefused, T("Docker no está funcionando.")); return;
        default: finish(kOther, s->errorString()); return;
        }
    });
    connect(timer, &QTimer::timeout, this, [=] { finish(kTimeout, T("Docker no respondió a tiempo.")); });
    timer->start(timeoutMs);
    s->connectToServer(m_socket);
}

void Docker::refresh()
{
    if (m_demo) {
        m_status = Status::Ok;
        Q_EMIT updated();
        return;
    }
    if (!m_dockerRunning) {
        m_status = Status::Stopped;
        m_containers.clear();
        Q_EMIT updated();
        return;
    }
    if (m_inflight)
        return;
    m_inflight = true;
    m_lastRefresh.start();
    ++m_requests;
    request("GET", QStringLiteral("/containers/json?all=1"),
            [this](int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &, const QString &error) {
        m_inflight = false;
        if (status == kNoSocket) m_status = Status::NoSocket;
        else if (status == kNoPermission) m_status = Status::NoPermission;
        else if (status == kRefused) m_status = Status::Stopped;
        else if (status != 200) {
            m_status = Status::Error;
            m_error = status > 0 ? DockerApi::errorMessage(body) : error;
        } else {
            m_status = Status::Ok;
            m_containers = DockerApi::parseContainers(body);
        }
        if (m_status != Status::Ok)
            m_containers.clear();
        Q_EMIT updated();
    }, 5000);
}

const Container *Docker::find(const QString &key) const
{
    if (key.isEmpty())
        return nullptr;
    for (const Container &c : m_containers)
        if (c.name == key)
            return &c;
    for (const Container &c : m_containers)
        if (key.size() >= 3 && c.id.startsWith(key))
            return &c;
    return nullptr;
}

void Docker::act(const QString &id, const QString &verb)
{
    if (!DockerApi::validRef(id) || (verb != QLatin1String("start") && verb != QLatin1String("stop")
                                     && verb != QLatin1String("restart"))) {
        QTimer::singleShot(0, this, [=] { Q_EMIT actionFinished(id, verb, false, T("Acción desconocida.")); });
        return;
    }
    if (m_demo) {
        QTimer::singleShot(600, this, [=] {
            for (Container &c : m_containers)
                if (c.id == id) {
                    const bool on = verb != QLatin1String("stop");
                    c.state = on ? QStringLiteral("running") : QStringLiteral("exited");
                    c.status = on ? QStringLiteral("Up 1 second") : QStringLiteral("Exited (0) 1 second ago");
                    c.exitCode = on ? -1 : 0;
                }
            Q_EMIT actionFinished(id, verb, true, QString());
            Q_EMIT updated();
        });
        return;
    }
    const QString path = QStringLiteral("/containers/%1/%2%3").arg(id, verb, verb == QLatin1String("start") ? QString() : QStringLiteral("?t=10"));
    request("POST", path, [=](int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &, const QString &error) {
        const bool ok = status == 204 || status == 304;     // 304 = ya estaba así
        QString msg;
        if (!ok)
            msg = status > 0 ? DockerApi::errorMessage(body) : error;
        Q_EMIT actionFinished(id, verb, ok, msg);
        refresh();
    }, 60000);
}

void Docker::logs(const QString &id, int tail, qint64 since,
                  std::function<void(const QList<LogLine> &, const QString &)> done)
{
    if (m_demo) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch() * 1000;
        QList<LogLine> lines;
        for (int i = 0; i < 6; ++i) {
            LogLine l;
            l.usec = now - (6 - i) * 7000000LL;
            l.text = i == 4 ? QStringLiteral("connect() failed (111: Connection refused) while connecting to upstream")
                            : QStringLiteral("GET /index.html 200 %1 ms").arg(3 + i);
            if (i == 4)
                l.source = QStringLiteral("stderr");
            lines << l;
        }
        QTimer::singleShot(0, this, [=] { done(lines, QString()); });
        return;
    }
    if (!DockerApi::validRef(id)) {
        QTimer::singleShot(0, this, [=] { done({}, T("Acción desconocida.")); });
        return;
    }
    QString path = QStringLiteral("/containers/%1/logs?stdout=1&stderr=1&timestamps=1").arg(id);
    if (since > 0)
        path += QStringLiteral("&since=%1").arg(since);
    path += QStringLiteral("&tail=%1").arg(tail > 0 ? QString::number(tail) : QStringLiteral("all"));
    request("GET", path, [=](int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &headers, const QString &error) {
        if (status != 200) {
            done({}, status > 0 ? DockerApi::errorMessage(body) : error);
            return;
        }
        // Docker avisa el formato; si no lo dice (versiones viejas), se reconoce por el encabezado de 8 bytes
        const bool mux = headers.value("content-type").contains("multiplexed")
                      || (body.size() >= 8 && uchar(body.at(0)) <= 2 && body.at(1) == 0 && body.at(2) == 0 && body.at(3) == 0);
        done(DockerApi::parseLogs(body, mux), QString());
    }, 15000);
}

bool Docker::refreshAndWait(int timeoutMs)
{
    QEventLoop loop;
    auto c = connect(this, &Docker::updated, &loop, &QEventLoop::quit);
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    refresh();
    if (m_inflight)
        loop.exec();
    disconnect(c);
    return m_status == Status::Ok;
}

QString Docker::actAndWait(const QString &id, const QString &verb, int timeoutMs)
{
    QEventLoop loop;
    QString error = T("Docker no respondió a tiempo.");
    auto c = connect(this, &Docker::actionFinished, &loop, [&](const QString &i, const QString &v, bool ok, const QString &e) {
        if (i != id || v != verb)
            return;
        error = ok ? QString() : e;
        loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    act(id, verb);
    loop.exec();
    disconnect(c);
    return error;
}

void Docker::demoInit()
{
    auto add = [this](const QString &id, const QString &name, const QString &image, const QString &state,
                      const QString &status, const QString &project, QList<PortMap> ports, int exitCode) {
        Container c{id, name, image, state, status, project, ports, exitCode};
        m_containers << c;
    };
    add(QStringLiteral("a1b2c3d4e5f6a7b8"), QStringLiteral("tienda-web-1"), QStringLiteral("nginx:alpine"),
        QStringLiteral("running"), QStringLiteral("Up 3 hours"), QStringLiteral("tienda"), {{80, 8081, QStringLiteral("tcp")}}, -1);
    add(QStringLiteral("b2c3d4e5f6a7b8c9"), QStringLiteral("tienda-db-1"), QStringLiteral("postgres:16"),
        QStringLiteral("running"), QStringLiteral("Up 3 hours"), QStringLiteral("tienda"), {{5432, 5433, QStringLiteral("tcp")}}, -1);
    add(QStringLiteral("c3d4e5f6a7b8c9d0"), QStringLiteral("redis-viejo"), QStringLiteral("redis:7"),
        QStringLiteral("exited"), QStringLiteral("Exited (1) 2 hours ago"), QString(), {{6379, 0, QStringLiteral("tcp")}}, 1);
    m_status = Status::Ok;
}
