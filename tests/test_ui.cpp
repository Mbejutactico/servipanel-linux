// Pruebas de la ventana sin pantalla, con servicios simulados.
#include "backend.h"
#include "i18n.h"
#include "mainwindow.h"
#include "services.h"
#include "switch.h"
#include <QAccessible>
#include <QAccessibleActionInterface>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QApplication>
#include <QFrame>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QMenu>
#include <QToolButton>
#include <QtTest>

class TestUi : public QObject {
    Q_OBJECT
    DemoBackend *backend = nullptr;
    MainWindow *win = nullptr;
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        I18n::setLanguage(QStringLiteral("es"));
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


    void grupoIniciaLosDetenidos()
    {
        Services::saveGroups({Group{QStringLiteral("LAMP"), {QStringLiteral("httpd.service"), QStringLiteral("mariadb.service"),
                                                          QStringLiteral("php-fpm.service")}}});
        QCOMPARE(Services::groups().size(), 1);
        backend->setState(QStringLiteral("httpd.service"), QStringLiteral("inactive"));
        win->poll();
        QSignalSpy spy(backend, &Backend::actionFinished);
        win->startGroup(QStringLiteral("LAMP"), true);
        QVERIFY(spy.wait(3000));
        QTest::qWait(300);
        QCOMPARE(spy.count(), 1);                                   // solo Apache estaba detenido
        QCOMPARE(spy.first().at(0).toString(), QStringLiteral("httpd.service"));
        QVERIFY(backend->query(QStringLiteral("httpd.service")).running());
        spy.clear();
        win->poll();
        win->startGroup(QStringLiteral("LAMP"), false);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 3, 3000);
        // Para detener: al revés del catálogo (primero PHP y Apache, la base de datos al final)
        QCOMPARE(spy.last().at(0).toString(), QStringLiteral("mariadb.service"));
    }

    void inicioConLaSesion()
    {
        Switch *sw = win->settingSwitch(QStringLiteral("autostart"));
        QVERIFY(sw);
        QFile::remove(MainWindow::autostartFile());
        sw->click();
        QFile f(MainWindow::autostartFile());
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.contains(QStringLiteral("Exec=\"") + QCoreApplication::applicationFilePath() + QStringLiteral("\" --tray")));
        f.close();
        sw->click();
        QVERIFY(!QFile::exists(MainWindow::autostartFile()));
    }


    void baseDeDatosOpciones()
    {
        QToolButton *more = nullptr;
        for (QToolButton *b : win->findChildren<QToolButton *>())
            if (b->accessibleName() == QStringLiteral("Más opciones de MariaDB / MySQL"))
                more = b;
        QVERIFY(more && more->menu());
        QStringList texts;
        for (QAction *a : more->menu()->actions())
            texts << a->text();
        QVERIFY(texts.join(QLatin1Char('|')).contains(QStringLiteral("Abrir consola (sudo mariadb)")));
        QVERIFY(texts.join(QLatin1Char('|')).contains(QStringLiteral("Preparar los datos")));
        // Si la base de datos falla, aparece el aviso "¿primera vez?"
        QTest::qWait(1700);                 // que termine el pedido anterior (la prueba del grupo)
        win->poll();
        backend->setState(QStringLiteral("mariadb.service"), QStringLiteral("failed"));
        win->poll();
        QFrame *notice = nullptr;
        for (QFrame *f : win->findChildren<QFrame *>(QStringLiteral("notice")))
            if (f->isVisibleTo(win))
                notice = f;
        QVERIFY(notice);
        backend->setState(QStringLiteral("mariadb.service"), QStringLiteral("active"));
        win->poll();
        for (QFrame *f : win->findChildren<QFrame *>(QStringLiteral("notice")))
            QVERIFY(!f->isVisibleTo(win));
    }


    void puertoOcupadoPregunta()
    {
        // Otro programa usa el 5432: al iniciar PostgreSQL pregunta; respondiendo "No", no se inicia
        backend->busy = {5432};
        QTest::qWait(1700);
        win->poll();
        QString asked;
        QTimer::singleShot(300, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                asked = box->text();
                box->button(QMessageBox::No)->click();
            }
        });
        QSignalSpy spy(backend, &Backend::actionFinished);
        win->serviceSwitch(QStringLiteral("postgresql.service"))->click();
        QVERIFY2(asked.contains(QStringLiteral("5432")), qPrintable(asked));
        QVERIFY(asked.contains(QStringLiteral("otro-programa")));
        QTest::qWait(800);
        QCOMPARE(spy.count(), 0);
        QVERIFY(!backend->query(QStringLiteral("postgresql.service")).running());
        QVERIFY(!win->serviceSwitch(QStringLiteral("postgresql.service"))->isChecked());   // volvió a su lugar
        backend->busy.clear();
    }

    void cleanupTestCase() { delete win; }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
