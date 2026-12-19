// Pruebas del núcleo de ServiPanel (sin pantalla ni systemd).
#include "backend.h"
#include "catalog.h"
#include "i18n.h"
#include "polkitrule.h"
#include "portconfig.h"
#include "sysinfo.h"
#include <QSignalSpy>
#include <QDir>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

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
        static const QRegularExpression call(QStringLiteral("\\bT\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\"\\s*\\)"));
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
                QString key = it.next().captured(1);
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
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
