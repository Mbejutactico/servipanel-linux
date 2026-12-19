// Pruebas de la ventana sin pantalla, con servicios simulados.
#include "backend.h"
#include "mainwindow.h"
#include "switch.h"
#include <QAccessible>
#include <QAccessibleActionInterface>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QtTest>

class TestUi : public QObject {
    Q_OBJECT
    DemoBackend *backend = nullptr;
    MainWindow *win = nullptr;
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        qputenv("XDG_CONFIG_HOME", QByteArray("/tmp/servipanel-test-") + QByteArray::number(QCoreApplication::applicationPid()));
        backend = new DemoBackend(this);
        win = new MainWindow(backend);
        win->show();
        QAccessible::setActive(true);
    }

    void interruptoresConNombre()
    {
        const auto sws = win->switches();
        QVERIFY(sws.size() >= 7 + 3);                       // 7 servicios simulados + 3 ajustes
        for (Switch *s : sws) {
            QAccessibleInterface *i = QAccessible::queryAccessibleInterface(s);
            QVERIFY(i);
            QVERIFY2(!i->text(QAccessible::Name).isEmpty(), "interruptor sin nombre accesible");
            QCOMPARE(i->role(), QAccessible::CheckBox);
            QCOMPARE(s->focusPolicy(), Qt::StrongFocus);
        }
    }

    void estadoInicial()
    {
        QVERIFY(win->serviceSwitch(QStringLiteral("mariadb.service"))->isChecked());
        QVERIFY(!win->serviceSwitch(QStringLiteral("postgresql.service"))->isChecked());
        QVERIFY(!win->serviceSwitch(QStringLiteral("tomcat10.service"))->isChecked());   // falló
    }

    void toggleDeAccesibilidadInicia()
    {
        Switch *sw = win->serviceSwitch(QStringLiteral("postgresql.service"));
        QSignalSpy spy(backend, &Backend::actionFinished);
        QAccessibleInterface *i = QAccessible::queryAccessibleInterface(sw);
        i->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.first().at(1).toString(), QStringLiteral("start"));
        win->poll();
        QVERIFY(backend->query(QStringLiteral("postgresql.service")).running());
        QVERIFY(sw->isChecked());
    }

    void tecladoDetiene()
    {
        Switch *sw = win->serviceSwitch(QStringLiteral("postgresql.service"));
        QSignalSpy spy(backend, &Backend::actionFinished);
        sw->setFocus();
        QTest::keyClick(sw, Qt::Key_Space);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.first().at(1).toString(), QStringLiteral("stop"));
        win->poll();
        QVERIFY(!backend->query(QStringLiteral("postgresql.service")).running());
    }

    void actualizarNoDisparaAcciones()
    {
        QSignalSpy spy(backend, &Backend::actionFinished);
        backend->setState(QStringLiteral("httpd.service"), QStringLiteral("inactive"));  // cambia "por fuera"
        win->poll();
        QVERIFY(!win->serviceSwitch(QStringLiteral("httpd.service"))->isChecked());
        QTest::qWait(800);
        QCOMPARE(spy.count(), 0);                                                       // la app no actuó sola
    }

    void ajusteConToggle()
    {
        Switch *sw = win->settingSwitch(QStringLiteral("notify"));
        QVERIFY(sw);
        const bool before = sw->isChecked();
        QAccessible::queryAccessibleInterface(sw)->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
        QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
        QCOMPARE(st.value(QStringLiteral("notify")).toBool(), !before);
    }

    void cleanupTestCase() { delete win; }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
