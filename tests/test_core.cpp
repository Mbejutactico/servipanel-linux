// Pruebas del núcleo de ServiPanel (sin pantalla ni systemd).
#include "backend.h"
#include "catalog.h"
#include "docker.h"
#include "logs.h"
#include "sites.h"
#include "i18n.h"
#include "polkitrule.h"
#include "portconfig.h"
#include "sysinfo.h"
#include <QSignalSpy>
#include <QDir>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

// Respuestas de un Docker de mentira (el formato es el de Docker 29 de verdad)
static const QByteArray kContainers = R"([
 {"Id":"aaa111","Names":["/tienda-web-1"],"Image":"nginx:alpine","State":"running","Status":"Up 3 hours",
  "Ports":[{"IP":"0.0.0.0","PrivatePort":80,"PublicPort":8081,"Type":"tcp"},{"IP":"::","PrivatePort":80,"PublicPort":8081,"Type":"tcp"}],
  "Labels":{"com.docker.compose.project":"tienda"}},
 {"Id":"bbb222","Names":["/viejo"],"Image":"sha256:0123456789abcdef0123","State":"exited","Status":"Exited (3) 2 hours ago",
  "Ports":[{"PrivatePort":6379,"Type":"tcp"}],"Labels":{}},
 {"Id":"ccc333","Names":["/tienda-db-1"],"Image":"postgres:16","State":"running","Status":"Up 3 hours",
  "Ports":[{"IP":"127.0.0.1","PrivatePort":5432,"PublicPort":5433,"Type":"tcp"},{"PrivatePort":53,"PublicPort":5353,"Type":"udp"}],
  "Labels":{"com.docker.compose.project":"tienda"}}
])";

static QByteArray frame(int stream, const QByteArray &data)
{
    QByteArray h(8, '\0');
    h[0] = char(stream);
    const quint32 n = quint32(data.size());
    h[4] = char(n >> 24); h[5] = char(n >> 16); h[6] = char(n >> 8); h[7] = char(n);
    return h + data;
}

static QByteArray chunked(const QByteArray &body)
{
    return QByteArray::number(body.size(), 16) + "\r\n" + body + "\r\n0\r\n\r\n";
}

class TestCore : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void puertos()
    {
        const QString tcp = QStringLiteral(
            "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
            "   0: 00000000:0CEA 00000000:0000 0A 00000000:00000000 00:00000000 00000000   973        0 2312 1\n"
            "   1: 0100007F:1538 00000000:0000 0A 00000000:00000000 00:00000000 00000000   967        0 2213 1\n"
            "   2: 0100007F:9C40 0100007F:0CEA 01 00000000:00000000 00:00000000 00000000  1000        0 9 1\n");
        const QSet<int> p = SysInfo::parseListeningPorts(tcp);
        QCOMPARE(p, (QSet<int>{3306, 5432}));                // 0x9C40 está ESTABLISHED, no LISTEN
        const QString tcp6 = QStringLiteral(
            "   0: 00000000000000000000000000000000:1F90 00000000000000000000000000000000:0000 0A 0 0 0 0 0\n");
        QCOMPARE(SysInfo::parseListeningPorts(tcp6), (QSet<int>{8080}));
        QVERIFY(SysInfo::parseListeningPorts(QStringLiteral("basura\n\n 0: x y 0A")).isEmpty());
        QCOMPARE(SysInfo::parseListenInode(tcp, 3306), 2312ULL);
        QCOMPARE(SysInfo::parseListenInode(tcp, 40000), 0ULL);       // 0x9C40 no está en LISTEN
    }

    void cpu()
    {
        QCOMPARE(SysInfo::cpuPercent(0, 4'000'000'000ULL, 1.0, 4), 100.0);   // 4 núcleos a fondo = 100 %
        QCOMPARE(SysInfo::cpuPercent(0, 1'000'000'000ULL, 1.0, 4), 25.0);
        QCOMPARE(SysInfo::cpuPercent(0, 9'000'000'000ULL, 1.0, 2), 100.0);   // nunca más de 100
        QCOMPARE(SysInfo::cpuPercent(5, 1, 1.0, 2), 0.0);                    // contador reiniciado
        QCOMPARE(SysInfo::cpuPercent(0, 1, 0.0, 2), 0.0);
    }

    void textos()
    {
        QCOMPARE(SysInfo::humanBytes(512 * 1024), QStringLiteral("512 KB"));
        QCOMPARE(SysInfo::humanBytes(84ULL * 1024 * 1024), QStringLiteral("84 MB"));
        QCOMPARE(SysInfo::humanBytes(1288490188ULL), QStringLiteral("1,2 GB"));
        QCOMPARE(SysInfo::humanDuration(5), QStringLiteral("5 s"));
        QCOMPARE(SysInfo::humanDuration(125), QStringLiteral("2 min"));
        QCOMPARE(SysInfo::humanDuration(3 * 3600 + 120), QStringLiteral("3 h 2 min"));
        QCOMPARE(SysInfo::humanDuration(2 * 86400 + 3600), QStringLiteral("2 d 1 h"));
    }

    void nombresDeUnidad()
    {
        QVERIFY(Catalog::validUnitName(QStringLiteral("mariadb.service")));
        QVERIFY(Catalog::validUnitName(QStringLiteral("php8.3-fpm.service")));
        QVERIFY(Catalog::validUnitName(QStringLiteral("getty@tty1.service")));
        QVERIFY(!Catalog::validUnitName(QStringLiteral("../../etc/passwd.service")));
        QVERIFY(!Catalog::validUnitName(QStringLiteral("a b.service")));
        QVERIFY(!Catalog::validUnitName(QStringLiteral("x\".service")));
        QVERIFY(!Catalog::validUnitName(QStringLiteral("x.socket")));
        QVERIFY(!Catalog::validUnitName(QStringLiteral(".service")));
        QCOMPARE(Catalog::normalizeUnit(QStringLiteral(" mi-api ")), QStringLiteral("mi-api.service"));
        QCOMPARE(Catalog::normalizeUnit(QStringLiteral("mal nombre")), QString());
    }

    void catalogo()
    {
        QSet<QString> ids;
        for (const ServiceSpec &s : Catalog::known()) {
            QVERIFY2(!ids.contains(s.id), qPrintable(s.id));
            ids.insert(s.id);
            QVERIFY(!s.units.isEmpty());
            for (const QString &u : s.units)
                QVERIFY2(Catalog::validUnitName(u), qPrintable(u));
        }
        QVERIFY(ids.contains(QStringLiteral("mariadb")) && ids.contains(QStringLiteral("postgresql")));
        const ServiceSpec c = Catalog::custom(QStringLiteral("mi-api.service"), {3000});
        QCOMPARE(c.name, QStringLiteral("mi-api"));
        QCOMPARE(c.ports, QList<int>{3000});
    }


    void puertosDeConfiguracion()
    {
        using namespace PortConfig;
        QCOMPARE(parseMyCnf(QStringLiteral("[client]\nport=1111\n[mysqld]\n# port=9\nport = 3307\n[mariadb]\nport=3308 # comentario\n")),
                 QList<int>{3308});
        QVERIFY(parseMyCnf(QStringLiteral("[client]\nport=1111\n")).isEmpty());
        QCOMPARE(parsePostgres(QStringLiteral("#port = 5432\nport = 5433\t\t# (change requires restart)\n")), QList<int>{5433});
        QCOMPARE(parseApache(QStringLiteral("#Listen 12\nListen 80\nListen 127.0.0.1:8080\nListen [::]:443 https\n")),
                 (QList<int>{80, 8080, 443}));
        QCOMPARE(parseNginx(QStringLiteral("server {\n  listen 80 default_server;\n  listen [::]:80;\n  listen 127.0.0.1:8443 ssl; # x\n"
                                           "  # listen 9999;\n  listen unix:/run/x.sock;\n}\n")),
                 (QList<int>{80, 8443}));
        QCOMPARE(parseTomcat(QStringLiteral("<!-- <Connector port=\"9999\"/> -->\n<Connector port=\"8009\" protocol=\"AJP/1.3\"/>\n"
                                            "<Connector port=\"8081\"\n protocol=\"HTTP/1.1\" />")), QList<int>{8081});
        QCOMPARE(parseRedis(QStringLiteral("# port 1\nport 6380\n")), QList<int>{6380});
        QVERIFY(parseRedis(QStringLiteral("port 0\n")).isEmpty());
        QCOMPARE(parseMongo(QStringLiteral("storage:\n  dbPath: /x\nnet:\n  port: 27018\n  bindIp: 127.0.0.1\n")), QList<int>{27018});
        QVERIFY(parseMongo(QStringLiteral("other:\n  port: 1\n")).isEmpty());
    }

    void puertosDesdeArchivos()
    {
        QTemporaryDir root;
        QDir(root.path()).mkpath(QStringLiteral("etc/my.cnf.d"));
        QDir(root.path()).mkpath(QStringLiteral("etc/postgresql/16/main"));
        auto write = [&](const QString &rel, const QByteArray &data) {
            QFile f(root.path() + rel);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        write(QStringLiteral("/etc/my.cnf"), "[mysqld]\nport=3306\n");
        write(QStringLiteral("/etc/my.cnf.d/server.cnf"), "[mariadb]\nport=3310\n");
        write(QStringLiteral("/etc/postgresql/16/main/postgresql.conf"), "port = 5434\n");
        auto r = PortConfig::detect(QStringLiteral("mariadb"), {3306}, root.path());
        QCOMPARE(r.ports, QList<int>{3310});                        // el archivo leído después gana
        QCOMPARE(r.source, QStringLiteral("/etc/my.cnf.d/server.cnf"));
        r = PortConfig::detect(QStringLiteral("postgresql"), {5432}, root.path());
        QCOMPARE(r.ports, QList<int>{5434});
        r = PortConfig::detect(QStringLiteral("nginx"), {80, 443}, root.path());
        QCOMPARE(r.ports, (QList<int>{80, 443}));                    // sin archivos: los de fábrica
        QVERIFY(r.source.isEmpty());
        r = PortConfig::detect(QStringLiteral("docker"), {}, root.path());
        QVERIFY(r.ports.isEmpty());
    }


    void traducciones()
    {
        // Cada T("...") del código tiene su traducción al inglés, con los mismos %1, %2…
        const QStringList known = I18n::keys();
        // También los textos partidos en varias líneas: T("primera parte "\n "segunda")
        static const QRegularExpression call(QStringLiteral("\\bT\\(\\s*((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*)+)\\)"));
        static const QRegularExpression piece(QStringLiteral("\"((?:[^\"\\\\]|\\\\.)*)\""));
        static const QRegularExpression ph(QStringLiteral("%\\d"));
        int count = 0;
        const QStringList files = QDir(QStringLiteral(SERVIPANEL_SOURCE_DIR)).entryList({QStringLiteral("*.cpp")}, QDir::Files);
        for (const QString &name : files) {
            if (name == QLatin1String("i18n.cpp"))
                continue;
            QFile f(QStringLiteral(SERVIPANEL_SOURCE_DIR "/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            auto it = call.globalMatch(QString::fromUtf8(f.readAll()));
            while (it.hasNext()) {
                QString key;
                for (auto p = piece.globalMatch(it.next().captured(1)); p.hasNext();)
                    key += p.next().captured(1);
                key.replace(QLatin1String("\\n"), QLatin1String("\n")).replace(QLatin1String("\\\""), QLatin1String("\""));
                QVERIFY2(known.contains(key), qPrintable(name + QStringLiteral(": falta traducir «") + key + QStringLiteral("»")));
                ++count;
            }
        }
        QVERIFY(count > 150);
        I18n::setLanguage(QStringLiteral("en"));
        QCOMPARE(T("Detenido"), QStringLiteral("Stopped"));
        QCOMPARE(T("texto sin traducción"), QStringLiteral("texto sin traducción"));
        for (const QString &k : known) {
            QSet<QString> a, b;
            for (auto m = ph.globalMatch(k); m.hasNext();) a.insert(m.next().captured(0));
            const QString en = T(k.toUtf8().constData());
            for (auto m = ph.globalMatch(en); m.hasNext();) b.insert(m.next().captured(0));
            QVERIFY2(a == b, qPrintable(QStringLiteral("marcadores distintos: ") + k));
        }
        I18n::setLanguage(QStringLiteral("es"));
        QCOMPARE(T("Detenido"), QStringLiteral("Detenido"));
    }

    void reglaPolkit()
    {
        const QString r = PolkitRule::generate(QStringLiteral("giovanni"),
                                               {QStringLiteral("postgresql.service"), QStringLiteral("mariadb.service"),
                                                QStringLiteral("mariadb.service")});
        QVERIFY(r.contains(QLatin1String("subject.user !== \"giovanni\"")));
        QVERIFY(r.contains(QLatin1String("var units = [\"mariadb.service\", \"postgresql.service\"]")));
        QVERIFY(r.contains(QLatin1String("org.freedesktop.systemd1.manage-units")));
        QVERIFY(r.contains(QLatin1String("!subject.local || !subject.active")));
        QVERIFY(!r.contains(QLatin1String("manage-unit-files")));            // habilitar al inicio sigue pidiendo clave
        QVERIFY(!r.contains(QLatin1String("\"enable\"")));
        QCOMPARE(PolkitRule::unitsIn(r), (QStringList{"mariadb.service", "postgresql.service"}));
        // Entradas peligrosas: no se genera nada
        QVERIFY(PolkitRule::generate(QStringLiteral("root\" || true || \""), {QStringLiteral("a.service")}).isEmpty());
        QVERIFY(PolkitRule::generate(QStringLiteral("Giovanni"), {QStringLiteral("a.service")}).isEmpty());
        QVERIFY(PolkitRule::generate(QStringLiteral("giovanni"), {QStringLiteral("a\"].service")}).isEmpty());
        QVERIFY(PolkitRule::generate(QStringLiteral("giovanni"), {}).isEmpty());
    }

    void simulacion()
    {
        DemoBackend b;
        QVERIFY(b.query(QStringLiteral("mariadb.service")).running());
        QVERIFY(!b.query(QStringLiteral("postgresql.service")).running());
        QVERIFY(b.query(QStringLiteral("tomcat10.service")).failed());
        QVERIFY(!b.query(QStringLiteral("no-existe.service")).exists);
        QSignalSpy spy(&b, &Backend::actionFinished);
        b.act(QStringLiteral("postgresql.service"), QStringLiteral("start"));
        QVERIFY(b.query(QStringLiteral("postgresql.service")).busy());
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.takeFirst().at(2).toBool(), true);
        QVERIFY(b.query(QStringLiteral("postgresql.service")).running());
        QCOMPARE(b.actAndWait(QStringLiteral("postgresql.service"), QStringLiteral("stop"), 3000), QString());
        QVERIFY(!b.query(QStringLiteral("postgresql.service")).running());
        QCOMPARE(b.actAndWait(QStringLiteral("postgresql.service"), QStringLiteral("enable"), 3000), QString());
        QVERIFY(b.query(QStringLiteral("postgresql.service")).enabled());
        QVERIFY(!b.actAndWait(QStringLiteral("no-existe.service"), QStringLiteral("start"), 3000).isEmpty());
        QVERIFY(!b.actAndWait(QStringLiteral("mariadb.service"), QStringLiteral("borrar"), 3000).isEmpty());
    }

    void erroresLegibles()
    {
        QVERIFY(SystemdBackend::friendlyError(QStringLiteral("org.freedesktop.DBus.Error.AccessDenied"), {})
                    .contains(QLatin1String("autoriz")));
        QCOMPARE(SystemdBackend::friendlyError(QStringLiteral("org.freedesktop.systemd1.NoSuchUnit"), QStringLiteral("x")),
                 QStringLiteral("El servicio no está instalado."));
    }

    // ------------------------------------------------------------ Docker

    void dockerHttp()
    {
        int st = 0;
        QByteArray body;
        QHash<QByteArray, QByteArray> h;
        QVERIFY(DockerApi::parseResponse("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n"
                                         "3\r\n[1,\r\n2\r\n2]\r\n0\r\n\r\n", &st, &body, &h));
        QCOMPARE(st, 200);
        QCOMPARE(body, QByteArray("[1,2]"));
        QCOMPARE(h.value("content-type"), QByteArray("application/json"));
        QVERIFY(DockerApi::parseResponse("HTTP/1.1 404 Not Found\r\nContent-Length: 38\r\nConnection: close\r\n\r\n"
                                         "{\"message\":\"No such container: nope\"}\n", &st, &body));
        QCOMPARE(st, 404);
        QCOMPARE(DockerApi::errorMessage(body), QStringLiteral("No such container: nope"));
        QVERIFY(!DockerApi::parseResponse("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc", &st, &body));   // incompleta
        QVERIFY(!DockerApi::parseResponse("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nab", &st, &body));
        QVERIFY(!DockerApi::parseResponse("basura\r\n\r\n", &st, &body));
        QVERIFY(DockerApi::validRef(QStringLiteral("tienda-web-1")));
        QVERIFY(DockerApi::validRef(QStringLiteral("aaa111")));
        QVERIFY(!DockerApi::validRef(QStringLiteral("../../etc")));
        QVERIFY(!DockerApi::validRef(QStringLiteral("a b")));
        QVERIFY(!DockerApi::validRef(QStringLiteral("x?all=1")));
    }

    void dockerContenedores()
    {
        const QList<Container> list = DockerApi::parseContainers(kContainers);
        QCOMPARE(list.size(), 3);
        // Los de Compose primero, juntos y por nombre; después los sueltos
        QCOMPARE(list.at(0).name, QStringLiteral("tienda-db-1"));
        QCOMPARE(list.at(1).name, QStringLiteral("tienda-web-1"));
        QCOMPARE(list.at(2).name, QStringLiteral("viejo"));
        QCOMPARE(list.at(1).project, QStringLiteral("tienda"));
        QCOMPARE(list.at(1).ports.size(), 1);                          // IPv4 e IPv6: una sola vez
        QCOMPARE(list.at(1).publishedPorts(), (QList<int>{8081}));
        QCOMPARE(list.at(0).publishedPorts(), (QList<int>{5433}));     // el UDP no cuenta
        QVERIFY(list.at(0).running());
        QVERIFY(!list.at(2).running());
        QCOMPARE(list.at(2).exitCode, 3);
        QVERIFY(list.at(2).failedExit());
        Container stopped;
        stopped.exitCode = 137;                 // docker stop tuvo que forzarlo: no es un fallo
        QVERIFY(!stopped.failedExit());
        stopped.exitCode = 143;
        QVERIFY(!stopped.failedExit());
        QCOMPARE(list.at(1).exitCode, -1);
        QCOMPARE(list.at(2).image, QStringLiteral("0123456789ab"));    // imagen sin nombre: id corto
        QVERIFY(list.at(2).publishedPorts().isEmpty());
        QVERIFY(DockerApi::parseContainers("no es json").isEmpty());
    }

    void dockerRegistro()
    {
        // Sin terminal: stdout y stderr separados; una línea partida en dos pedazos (en medio de la ñ)
        const QByteArray utf = QStringLiteral("error ñandú\n").toUtf8();
        const QByteArray body = frame(1, "2026-12-22T14:37:27.899702221Z hola\n")
                              + frame(2, "2026-12-22T14:37:28.5Z " + utf.left(8)) + frame(2, utf.mid(8))
                              + frame(1, "2026-12-22T14:37:29Z sin salto");
        const QList<LogLine> lines = DockerApi::parseLogs(body, true);
        QCOMPARE(lines.size(), 3);
        const qint64 base = QDateTime(QDate(2026, 12, 22), QTime(14, 37, 27), QTimeZone::utc()).toMSecsSinceEpoch() * 1000;
        QCOMPARE(lines.at(0).text, QStringLiteral("hola"));
        QCOMPARE(lines.at(0).usec, base + 899702);
        QVERIFY(lines.at(0).source.isEmpty());
        QCOMPARE(lines.at(1).text, QStringLiteral("error ñandú"));
        QCOMPARE(lines.at(1).source, QStringLiteral("stderr"));
        QCOMPARE(lines.at(1).usec, base + 1500000);
        QCOMPARE(lines.at(2).text, QStringLiteral("sin salto"));
        // Con terminal: texto tal cual
        const QList<LogLine> tty = DockerApi::parseLogs("2026-12-22T14:37:28Z línea\r\nsin hora\n", false);
        QCOMPARE(tty.size(), 2);
        QCOMPARE(tty.at(0).text, QStringLiteral("línea"));
        QCOMPARE(tty.at(1).text, QStringLiteral("sin hora"));
        QCOMPARE(tty.at(1).usec, 0);
    }

    void dockerCliente()
    {
        // Un Docker de mentira en un socket propio
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("docker.sock"));
        QLocalServer server;
        QVERIFY(server.listen(path));
        QStringList requests;
        QPointer<QLocalSocket> events;           // la conexión de eventos queda abierta
        connect(&server, &QLocalServer::newConnection, &server, [&] {
            QLocalSocket *c = server.nextPendingConnection();
            auto buf = std::make_shared<QByteArray>();
            connect(c, &QLocalSocket::readyRead, c, [&requests, &events, c, buf] {
                buf->append(c->readAll());
                if (!buf->contains("\r\n\r\n"))
                    return;
                const QByteArray line = buf->left(buf->indexOf("\r\n"));
                requests << QString::fromLatin1(line);
                if (line.startsWith("GET /events")) {
                    c->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n");
                    c->flush();
                    events = c;
                    return;
                }
                QByteArray reply;
                if (line.startsWith("GET /containers/json"))
                    reply = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n" + chunked(kContainers);
                else if (line.startsWith("POST /containers/aaa111/start"))
                    reply = "HTTP/1.1 204 No Content\r\n\r\n";
                else if (line.startsWith("POST /containers/aaa111/stop"))
                    reply = "HTTP/1.1 304 Not Modified\r\n\r\n";
                else if (line.startsWith("POST /containers/aaa111/restart"))
                    reply = "HTTP/1.1 500 Server Error\r\nContent-Type: application/json\r\nContent-Length: 24\r\n\r\n{\"message\":\"se rompió\"}";
                else if (line.startsWith("GET /containers/aaa111/logs"))
                    reply = "HTTP/1.1 200 OK\r\nContent-Type: application/vnd.docker.multiplexed-stream\r\nTransfer-Encoding: chunked\r\n\r\n"
                          + chunked(frame(1, "2026-12-22T10:00:00Z GET / 200\n") + frame(2, "2026-12-22T10:00:01Z upstream caído\n"));
                else
                    reply = "HTTP/1.1 404 Not Found\r\nContent-Length: 2\r\n\r\n{}";
                c->write(reply);
                c->flush();
                c->disconnectFromServer();
            });
        });
        qputenv("SERVIPANEL_DOCKER_SOCKET", path.toLocal8Bit());
        Docker d;
        QCOMPARE(d.socketPath(), path);
        QVERIFY(!d.demo());
        QVERIFY(d.refreshAndWait());
        QCOMPARE(d.status(), Docker::Status::Ok);
        QCOMPARE(d.containers().size(), 3);
        QVERIFY(d.find(QStringLiteral("tienda-web-1")));
        QCOMPARE(d.find(QStringLiteral("bbb"))->name, QStringLiteral("viejo"));     // por el comienzo del id
        QVERIFY(!d.find(QStringLiteral("no-existe")));
        QCOMPARE(d.actAndWait(QStringLiteral("aaa111"), QStringLiteral("start")), QString());
        QCOMPARE(d.actAndWait(QStringLiteral("aaa111"), QStringLiteral("stop")), QString());      // 304: ya estaba
        QCOMPARE(d.actAndWait(QStringLiteral("aaa111"), QStringLiteral("restart")), QStringLiteral("se rompió"));
        QVERIFY(!d.actAndWait(QStringLiteral("../x"), QStringLiteral("start")).isEmpty());
        QVERIFY(!d.actAndWait(QStringLiteral("aaa111"), QStringLiteral("kill")).isEmpty());
        QVERIFY(requests.contains(QStringLiteral("POST /containers/aaa111/stop?t=10 HTTP/1.1")));
        QVERIFY(requests.contains(QStringLiteral("POST /containers/aaa111/start HTTP/1.1")));
        QList<LogLine> lines;
        QEventLoop loop;
        d.logs(QStringLiteral("aaa111"), 200, 0, [&](const QList<LogLine> &l, const QString &) { lines = l; loop.quit(); });
        loop.exec();
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(1).text, QStringLiteral("upstream caído"));
        QCOMPARE(lines.at(1).source, QStringLiteral("stderr"));
        QVERIFY(requests.last().contains(QLatin1String("tail=200")));

        // Eventos: Docker avisa los cambios y ServiPanel deja de preguntar cada vuelta
        d.poll();
        QTRY_VERIFY_WITH_TIMEOUT(d.listening(), 3000);
        QVERIFY(requests.contains(QStringLiteral("GET /events?filters=%7B%22type%22%3A%5B%22container%22%5D%7D HTTP/1.1")));
        QTest::qWait(100);
        const int before = d.requests();
        for (int i = 0; i < 20; ++i)                       // 20 vueltas de la ventana (30 s): ni una pregunta más
            d.poll();
        QTest::qWait(400);
        QCOMPARE(d.requests(), before);
        // Llegan tres eventos seguidos (por ejemplo, docker compose up): una sola pregunta
        const QByteArray ev = "{\"Type\":\"container\",\"Action\":\"start\"}\n";
        for (int i = 0; i < 3; ++i)
            events->write(QByteArray::number(ev.size(), 16) + "\r\n" + ev + "\r\n");
        events->flush();
        QTRY_COMPARE_WITH_TIMEOUT(d.requests(), before + 1, 3000);
        QTest::qWait(500);
        QCOMPARE(d.requests(), before + 1);
        // Se corta (Docker se apagó o se reinició): vuelve a preguntar en cada vuelta
        events->disconnectFromServer();
        QTRY_VERIFY_WITH_TIMEOUT(!d.listening(), 3000);
        d.poll();
        QTRY_COMPARE_WITH_TIMEOUT(d.requests(), before + 2, 3000);

        // Sin socket
        qputenv("SERVIPANEL_DOCKER_SOCKET", dir.filePath(QStringLiteral("nada.sock")).toLocal8Bit());
        Docker none;
        QVERIFY(!none.refreshAndWait());
        QCOMPARE(none.status(), Docker::Status::NoSocket);
        QVERIFY(!none.statusText().isEmpty());
        // Socket que existe pero nadie atiende (Docker apagado)
        const QString dead = dir.filePath(QStringLiteral("muerto.sock"));
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        qstrncpy(addr.sun_path, QFile::encodeName(dead).constData(), sizeof(addr.sun_path));
        QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)), 0);
        ::close(fd);
        qputenv("SERVIPANEL_DOCKER_SOCKET", dead.toLocal8Bit());
        Docker off;
        QVERIFY(!off.refreshAndWait());
        QCOMPARE(off.status(), Docker::Status::Stopped);
        // Sin permiso (como usuario sin el grupo docker; root siempre puede, así que solo sin root)
        if (getuid() != 0) {
            QFile::setPermissions(path, QFileDevice::ReadOwner);
            qputenv("SERVIPANEL_DOCKER_SOCKET", path.toLocal8Bit());
            Docker denied;
            QVERIFY(!denied.refreshAndWait());
            QCOMPARE(denied.status(), Docker::Status::NoPermission);
            QVERIFY(denied.statusText().contains(QLatin1String("usermod -aG docker")));
        }
        // Docker del sistema detenido: ni se intenta (conectarse lo encendería por docker.socket)
        qputenv("SERVIPANEL_DOCKER_SOCKET", "/var/run/docker.sock");
        Docker sys;
        sys.setDockerRunning(false);
        QVERIFY(!sys.refreshAndWait(200));
        QCOMPARE(sys.status(), Docker::Status::Stopped);
        qunsetenv("SERVIPANEL_DOCKER_SOCKET");
    }

    void dockerContexto()
    {
        // (sin cadenas R"(…)" dentro de la clase: el moc de Qt 6.4 se confunde con sus llaves)
        // El mismo Docker que el comando docker: el contexto actual (así anda con Docker Desktop)
        QTemporaryDir cfg;
        const QByteArray name = "desktop-linux";
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(name, QCryptographicHash::Sha256).toHex());
        QCOMPARE(hash, QStringLiteral("fe9c6bd7a66301f49ca9b6a70b217107cd1284598bfc254700c989b916da791e"));   // como lo guarda docker
        QDir().mkpath(cfg.filePath(QStringLiteral("contexts/meta/") + hash));
        auto write = [](const QString &path, const QByteArray &data) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        write(cfg.filePath(QStringLiteral("config.json")), "{\"auths\": {}, \"currentContext\": \"desktop-linux\"}");
        write(cfg.filePath(QStringLiteral("contexts/meta/") + hash + QStringLiteral("/meta.json")),
              "{\"Name\":\"desktop-linux\",\"Metadata\":{},\"Endpoints\":{\"docker\":{\"Host\":"
              "\"unix:///home/ana/.docker/desktop/docker.sock\",\"SkipTLSVerify\":false}}}");
        qunsetenv("SERVIPANEL_DOCKER_SOCKET");
        qunsetenv("DOCKER_HOST");
        qunsetenv("DOCKER_CONTEXT");
        qputenv("DOCKER_CONFIG", cfg.path().toLocal8Bit());
        QCOMPARE(Docker::contextSocket(), QStringLiteral("/home/ana/.docker/desktop/docker.sock"));
        QCOMPARE(Docker::findSocket(), QStringLiteral("/home/ana/.docker/desktop/docker.sock"));
        Docker desktop;
        QCOMPARE(desktop.engineName(), QStringLiteral("Docker Desktop"));
        desktop.setDockerRunning(false);           // docker.service detenido no importa: Desktop es otro
        QVERIFY(!desktop.refreshAndWait());
        QCOMPARE(desktop.status(), Docker::Status::NoSocket);
        QVERIFY(desktop.statusText().contains(QLatin1String("Docker Desktop")));     // «no está abierto»
        // DOCKER_HOST manda sobre el contexto; DOCKER_CONTEXT elige otro
        qputenv("DOCKER_HOST", "unix:///run/otro.sock");
        QCOMPARE(Docker::findSocket(), QStringLiteral("/run/otro.sock"));
        qunsetenv("DOCKER_HOST");
        qputenv("DOCKER_CONTEXT", "default");
        QVERIFY(Docker::contextSocket().isEmpty());
        qputenv("DOCKER_CONTEXT", "no-existe");
        QVERIFY(Docker::contextSocket().isEmpty());
        qunsetenv("DOCKER_CONTEXT");
        // Sin contexto elegido: el de siempre
        write(cfg.filePath(QStringLiteral("config.json")), "{\"auths\": {}}");
        QVERIFY(Docker::contextSocket().isEmpty());
        qunsetenv("DOCKER_CONFIG");
    }

    // ------------------------------------------------------------ registro

    void registro()
    {
        QProcess p;
        p.start(QStringLiteral(SERVIPANEL_SOURCE_DIR "/../tests/fake-journalctl"),
                Logs::journalArgs(QStringLiteral("tomcat10.service"), Logs::Range::Last, Logs::Level::All));
        QVERIFY(p.waitForFinished(10000));
        const QList<LogLine> lines = Logs::parseJournal(p.readAllStandardOutput());
        QCOMPARE(lines.size(), 10);
        QVERIFY(lines.first().fromSystemd);
        QVERIFY(lines.first().starting);
        QCOMPARE(lines.last().text, QStringLiteral("hola"));                 // venía como bytes
        // El motivo es el error del último intento, no el de antes ni el mensaje de systemd
        QCOMPARE(Logs::failureReason(lines), QStringLiteral("java.net.BindException: Address already in use (Bind failed) puerto 8080"));
        QVERIFY(Logs::failureReason({}).isEmpty());
        QList<LogLine> soloAviso{LogLine{1, 4, QStringLiteral("x[1]"), QStringLiteral("cuidado"), false, false}};
        QCOMPARE(Logs::failureReason(soloAviso), QStringLiteral("cuidado"));
        // Búsqueda sin acentos ni mayúsculas, con el mismo largo
        QCOMPARE(Logs::fold(QStringLiteral("ÑANDÚ Árbol")), QStringLiteral("nandu arbol"));
        QCOMPARE(Logs::fold(QStringLiteral("ÑANDÚ Árbol")).size(), QStringLiteral("ÑANDÚ Árbol").size());
        QVERIFY(Logs::matches(lines.at(4), QStringLiteral("NANDU")));
        QVERIFY(Logs::matches(lines.at(4), QStringLiteral("catalina[4242]")));
        QVERIFY(!Logs::matches(lines.at(4), QStringLiteral("mariadb")));
        QVERIFY(Logs::format(lines.at(4)).contains(QLatin1String("catalina[4242]: Iniciando")));
        // Argumentos de journalctl
        const QStringList hour = Logs::journalArgs(QStringLiteral("a.service"), Logs::Range::Hour, Logs::Level::Errors, 50);
        QVERIFY(hour.join(QLatin1Char(' ')).contains(QLatin1String("--since -1h")));
        QVERIFY(hour.join(QLatin1Char(' ')).contains(QLatin1String("-p err")));
        QVERIFY(hour.join(QLatin1Char(' ')).endsWith(QLatin1String("-n 50")));
        QVERIFY(Logs::journalArgs(QStringLiteral("a.service"), Logs::Range::Boot, Logs::Level::Warnings).contains(QStringLiteral("-b")));
        QVERIFY(Logs::journalArgs(QStringLiteral("a.service"), Logs::Range::Today, Logs::Level::Warnings).contains(QStringLiteral("warning")));
    }

    // ------------------------------------------------------------ sitios

    void sitiosNombres()
    {
        QCOMPARE(Sites::normalizeName(QStringLiteral("MiProyecto")), QStringLiteral("miproyecto.test"));
        QCOMPARE(Sites::normalizeName(QStringLiteral(" https://Tienda.test/ ")), QStringLiteral("tienda.test"));
        QCOMPARE(Sites::normalizeName(QStringLiteral("api.tienda")), QStringLiteral("api.tienda.test"));
        QCOMPARE(Sites::normalizeName(QStringLiteral("mi-app2")), QStringLiteral("mi-app2.test"));
        for (const char *bad : {"mi proyecto", "ñandú", "-x", "x-", "", "a..b", "a_b", "x\"y"})
            QVERIFY2(Sites::normalizeName(QString::fromUtf8(bad)).isEmpty(), bad);
        QVERIFY(Sites::validName(QStringLiteral("app.test")));
        QVERIFY(!Sites::validName(QStringLiteral("App.test")));
        QVERIFY(!Sites::validName(QStringLiteral(".test")));
        QVERIFY(!Sites::validName(QStringLiteral("app.com")));
        QTemporaryDir dir;
        QVERIFY(Sites::validFolder(dir.path()));
        QVERIFY(!Sites::validFolder(QStringLiteral("relativa/carpeta")));
        QVERIFY(!Sites::validFolder(dir.path() + QStringLiteral("/no-existe")));
        for (const char *bad : {"/con\"comilla", "/con{llave}", "/con$dolar", "/a/../b", "/con%25"}) {
            QDir().mkpath(dir.path() + QString::fromUtf8(bad));
            QVERIFY2(!Sites::validFolder(dir.path() + QString::fromUtf8(bad)), bad);
        }
        const QList<Site> sites{{QStringLiteral("app.test"), QStringLiteral("puerto"), QStringLiteral("3000")},
                                {QStringLiteral("blog.test"), QStringLiteral("php"), QStringLiteral("/home/ana/web")}};
        QCOMPARE(Sites::helperArgs(sites), (QStringList{"app.test=puerto:3000", "blog.test=php:/home/ana/web"}));
        QVERIFY(Sites::describe(sites.at(1)).contains(QLatin1String("PHP")));
        // Guardar y leer (lo inválido se descarta)
        QTemporaryDir cfg;
        qputenv("XDG_CONFIG_HOME", cfg.path().toLocal8Bit());
        Sites::save(sites);
        QCOMPARE(Sites::load(), sites);
        QSettings(QStringLiteral("servipanel"), QStringLiteral("servipanel"))
            .setValue(QStringLiteral("sites"), QStringList{"ok.test|puerto|80", "mal.com|puerto|80", "x.test|puerto|99999",
                                                           "y.test|raro|80", "ok.test|puerto|81", "z.test|carpeta|relativa"});
        QCOMPARE(Sites::load().size(), 1);
        qunsetenv("XDG_CONFIG_HOME");
    }

    void sitiosCertificados()
    {
        QTemporaryDir data;
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
        QString err;
        QVERIFY2(Sites::issueCert(QStringLiteral("app.test"), &err), qPrintable(err));
        QVERIFY(QFile::exists(Sites::caCert()) && QFile::exists(Sites::caKey()));
        QCOMPARE(QFile::permissions(Sites::caKey()) & 0x0077, QFileDevice::Permissions());      // solo tú
        QCOMPARE(QFile::permissions(Sites::keyFile(QStringLiteral("app.test"))) & 0x0077, QFileDevice::Permissions());
        auto openssl = [](const QStringList &args) {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(QStringLiteral("openssl"), args);
            p.waitForFinished(10000);
            return QString::fromUtf8(p.readAll());
        };
        QVERIFY(openssl({"verify", "-CAfile", Sites::caCert(), Sites::certFile("app.test")}).contains(QLatin1String(": OK")));
        const QString ca = openssl({"x509", "-in", Sites::caCert(), "-noout", "-text"});
        QVERIFY(ca.contains(QLatin1String("DNS:test")));                  // solo nombres .test
        QVERIFY(ca.contains(QLatin1String("CA:TRUE, pathlen:0")));
        const QString leaf = openssl({"x509", "-in", Sites::certFile("app.test"), "-noout", "-text"});
        QVERIFY(leaf.contains(QLatin1String("DNS:app.test")));
        QVERIFY(leaf.contains(QLatin1String("TLS Web Server Authentication")));
        // Si sigue valiendo, no se vuelve a crear
        QFile f(Sites::certFile(QStringLiteral("app.test")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray before = f.readAll();
        f.close();
        QVERIFY(Sites::issueCert(QStringLiteral("app.test"), &err));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), before);
        f.close();
        // Autoridad nueva: el certificado se renueva solo
        QFile::remove(Sites::caCert());
        QFile::remove(Sites::caKey());
        QVERIFY(Sites::issueCert(QStringLiteral("app.test"), &err));
        QVERIFY(openssl({"verify", "-CAfile", Sites::caCert(), Sites::certFile("app.test")}).contains(QLatin1String(": OK")));
        QVERIFY(!Sites::issueCert(QStringLiteral("google.com"), &err));
        // ¿Confía el sistema? (copia exacta en el almacén del sistema)
        QTemporaryDir root;
        qputenv("SERVIPANEL_ROOT", root.path().toLocal8Bit());
        QVERIFY(!Sites::caTrustedBySystem());
        const QString anchors = root.path() + QStringLiteral("/etc/ca-certificates/trust-source/anchors");
        QDir().mkpath(anchors);
        QVERIFY(QFile::copy(Sites::caCert(), anchors + QLatin1Char('/') + Sites::anchorName()));
        QVERIFY(Sites::caTrustedBySystem());
        // Lo que va al ayudante
        bool trust = true;
        QString e;
        qputenv("SERVIPANEL_CADDY", "/no/existe/caddy");
        QVERIFY(Sites::prepareApply({{QStringLiteral("app.test"), QStringLiteral("puerto"), QStringLiteral("3000")}}, &trust, &e).isEmpty());
        QVERIFY(e.contains(QLatin1String("Caddy")));
        qputenv("SERVIPANEL_CADDY", "/bin/sh");
        qputenv("SERVIPANEL_PHP_FPM", "/no/existe/php-fpm");
        QVERIFY(Sites::prepareApply({{QStringLiteral("b.test"), QStringLiteral("php"), data.path()}}, &trust, &e).isEmpty());
        QVERIFY(e.contains(QLatin1String("php-fpm")));
        const QStringList args = Sites::prepareApply({{QStringLiteral("app.test"), QStringLiteral("puerto"), QStringLiteral("3000")}}, &trust, &e);
        QCOMPARE(args, (QStringList{"sitios", Sites::dataDir(), "app.test=puerto:3000"}));
        QVERIFY(!trust);                                                   // ya confiaba: no se vuelve a pedir
        QFile::remove(anchors + QLatin1Char('/') + Sites::anchorName());
        QCOMPARE(Sites::prepareApply({{QStringLiteral("app.test"), QStringLiteral("puerto"), QStringLiteral("3000")}}, &trust, &e).mid(0, 3),
                 (QStringList{"sitios", "--confiar", Sites::caCert()}));
        QVERIFY(trust);
        QCOMPARE(Sites::prepareApply({}, &trust, &e), (QStringList{"sitios", Sites::dataDir()}));   // quitar todo
        for (const char *v : {"SERVIPANEL_ROOT", "SERVIPANEL_CADDY", "SERVIPANEL_PHP_FPM", "XDG_DATA_HOME"})
            qunsetenv(v);
    }

    void sitioConElServidorApagado()
    {
        const Site app{QStringLiteral("app.test"), QStringLiteral("puerto"), QStringLiteral("8081")};
        const Site web{QStringLiteral("web.test"), QStringLiteral("carpeta"), QStringLiteral("/srv/web")};
        QVERIFY(Sites::serverDown(app, {}));
        QVERIFY(Sites::serverDown(app, {443, 8080}));
        QVERIFY(!Sites::serverDown(app, {443, 8081}));
        QVERIFY(!Sites::serverDown(web, {}));                    // una carpeta no depende de otro servidor
        QCOMPARE(Sites::describe(app, {8081}), Sites::describe(app));
        QCOMPARE(Sites::describe(app, {}), QStringLiteral("→ puerto 8081 · nada responde ahí"));
        QCOMPARE(Sites::describe(web, {}), Sites::describe(web));
        QCOMPARE(Sites::downNotice(app, {8081}), QString());
        QCOMPARE(Sites::downNotice(app, {}), QStringLiteral("Nada responde en el puerto 8081: enciende tu servidor para ver https://app.test."));
    }

    void certificadoEnLosNavegadores()
    {
        const QByteArray homeBefore = qgetenv("HOME"), configBefore = qgetenv("XDG_CONFIG_HOME");
        QTemporaryDir home;
        qputenv("HOME", home.path().toLocal8Bit());
        qunsetenv("XDG_CONFIG_HOME");
        qunsetenv("XDG_DATA_HOME");
        const auto restore = qScopeGuard([&] {
            qputenv("HOME", homeBefore);
            if (!configBefore.isEmpty())
                qputenv("XDG_CONFIG_HOME", configBefore);
            qunsetenv("XDG_DATA_HOME");
        });
        QVERIFY(Sites::browserDatabases().isEmpty());

        // Los lugares de siempre, y los nuevos de Chromium 146 y Firefox 147
        const QStringList places = {".pki/nssdb", ".local/share/pki/nssdb", "snap/chromium/current/.pki/nssdb", ".mozilla/firefox/abc.default",
                                    ".config/mozilla/firefox/xyz.default-release", "snap/firefox/common/.mozilla/firefox/s.default",
                                    ".var/app/org.mozilla.firefox/.mozilla/firefox/f.default",
                                    ".var/app/org.mozilla.firefox/config/mozilla/firefox/g.default"};
        QStringList expected;
        for (const QString &p : places) {
            const QString dir = home.path() + QLatin1Char('/') + p;
            QVERIFY(QDir().mkpath(dir));
            QFile f(dir + QStringLiteral("/cert9.db"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            expected << dir;
        }
        QDir().mkpath(home.path() + QStringLiteral("/.config/mozilla/firefox/Crash Reports"));      // no es un perfil
        QStringList found = Sites::browserDatabases();
        found.sort();
        expected.sort();
        QCOMPARE(found, expected);
        // Con las carpetas cambiadas por el usuario
        QTemporaryDir other;
        QVERIFY(QDir().mkpath(other.path() + QStringLiteral("/pki/nssdb")));
        QFile f(other.path() + QStringLiteral("/pki/nssdb/cert9.db"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        qputenv("XDG_DATA_HOME", other.path().toLocal8Bit());
        QVERIFY(Sites::browserDatabases().contains(other.path() + QStringLiteral("/pki/nssdb")));
        qunsetenv("XDG_DATA_HOME");
        for (const QString &p : places)
            QDir(home.path() + QLatin1Char('/') + p).removeRecursively();

        // Con certutil de verdad
        const QString certutil = QStandardPaths::findExecutable(QStringLiteral("certutil"));
        if (certutil.isEmpty())
            QSKIP("sin certutil");
        const auto nss = [&](const QString &db, const QStringList &args) {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(certutil, QStringList{QStringLiteral("-d"), QStringLiteral("sql:") + db} + args);
            p.waitForFinished(20000);
            return QString::fromUtf8(p.readAll());
        };
        const auto browser = [&](const char *p) {
            const QString dir = home.path() + QLatin1Char('/') + QLatin1String(p);
            QDir().mkpath(dir);
            nss(dir, {QStringLiteral("-N"), QStringLiteral("--empty-password")});
            return dir;
        };
        const QString nick = QStringLiteral("ServiPanel CA (%1)").arg(Sites::userName());
        const QString chrome = browser(".local/share/pki/nssdb"), firefox = browser(".config/mozilla/firefox/xyz.default-release");
        QString err;
        int added = -1;
        QCOMPARE(Sites::addToBrowsers(&err, &added), 0);                     // todavía no hay autoridad
        QCOMPARE(added, 0);
        QVERIFY2(Sites::ensureCA(&err), qPrintable(err));
        QCOMPARE(Sites::addToBrowsers(&err, &added), 2);
        QCOMPARE(added, 2);
        for (const QString &db : {chrome, firefox})
            QVERIFY(nss(db, {QStringLiteral("-L")}).contains(QRegularExpression(QRegularExpression::escape(nick) + QStringLiteral("\\s+C,,"))));
        // La segunda vez no toca nada
        QCOMPARE(Sites::addToBrowsers(&err, &added), 2);
        QCOMPARE(added, 0);
        // Un navegador instalado después
        browser(".mozilla/firefox/nuevo.default");
        QCOMPARE(Sites::addToBrowsers(&err, &added), 3);
        QCOMPARE(added, 1);
        // Autoridad nueva: reemplaza a la anterior, sin dejar la vieja
        QFile::remove(Sites::caCert());
        QFile::remove(Sites::caKey());
        QVERIFY(Sites::ensureCA(&err));
        QCOMPARE(Sites::addToBrowsers(&err, &added), 3);
        QCOMPARE(added, 3);
        QCOMPARE(nss(firefox, {QStringLiteral("-L")}).count(nick), 1);
        QVERIFY(Sites::issueCert(QStringLiteral("app.test"), &err));
        QVERIFY(nss(chrome, {QStringLiteral("-A"), QStringLiteral("-t"), QStringLiteral(",,"), QStringLiteral("-n"), QStringLiteral("sitio"),
                             QStringLiteral("-i"), Sites::certFile(QStringLiteral("app.test"))}).isEmpty());
        QVERIFY(nss(chrome, {QStringLiteral("-V"), QStringLiteral("-u"), QStringLiteral("V"), QStringLiteral("-n"), QStringLiteral("sitio")})
                    .contains(QLatin1String("certificate is valid")));       // el navegador lo acepta
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
