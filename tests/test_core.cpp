// Pruebas del núcleo de ServiPanel (sin pantalla ni systemd).
#include "backend.h"
#include "catalog.h"
#include "polkitrule.h"
#include "sysinfo.h"
#include <QSignalSpy>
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
