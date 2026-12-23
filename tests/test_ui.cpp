// Pruebas de la ventana sin pantalla, con servicios simulados.
#include "backend.h"
#include "i18n.h"
#include "logdialog.h"
#include "mainwindow.h"
#include "sitesdialog.h"
#include "services.h"
#include "switch.h"
#include <QAccessible>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>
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
#include <QPointer>
#include <QProcess>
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
        // Los sitios simulados usan el 443, igual que Apache: apagados para que el grupo LAMP no pregunte
        backend->setState(QStringLiteral("servipanel-sitios.service"), QStringLiteral("inactive"));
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


    // ------------------------------------------------------------ contenedores (Docker simulado)

    void contenedoresJuntoALosServicios()
    {
        // Con los avisos encendidos (una prueba anterior los apaga): así vale comprobar cuándo avisa y cuándo no
        QSettings(QStringLiteral("servipanel"), QStringLiteral("servipanel")).setValue(QStringLiteral("notify"), true);
        win->poll();
        QTRY_VERIFY_WITH_TIMEOUT(win->containerSwitch(QStringLiteral("tienda-db-1")), 3000);
        QVERIFY(win->containersSection()->isVisible());
        QVERIFY(win->containerSwitch(QStringLiteral("tienda-db-1"))->isChecked());
        QVERIFY(!win->containerSwitch(QStringLiteral("redis-viejo"))->isChecked());
        QVERIFY2(win->containerState(QStringLiteral("redis-viejo")).contains(QStringLiteral("código 1")), qPrintable(win->containerState(QStringLiteral("redis-viejo"))));
        // Accesible: el interruptor del contenedor tiene nombre
        QAccessibleInterface *i = QAccessible::queryAccessibleInterface(win->containerSwitch(QStringLiteral("tienda-db-1")));
        QVERIFY(i->text(QAccessible::Name).contains(QLatin1String("tienda-db-1")));
        // Detenerlo con el interruptor
        QSignalSpy spy(win->docker(), &Docker::actionFinished);
        win->containerSwitch(QStringLiteral("tienda-db-1"))->click();
        QVERIFY(win->containerState(QStringLiteral("tienda-db-1")).contains(QLatin1String("Deteniendo")));
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.first().at(1).toString(), QStringLiteral("stop"));
        QTRY_VERIFY_WITH_TIMEOUT(!win->containerSwitch(QStringLiteral("tienda-db-1"))->isChecked(), 3000);
        QVERIFY(win->containerState(QStringLiteral("tienda-db-1")).contains(QLatin1String("Detenido")));
        // Ocultar los detenidos
        QCheckBox *stopped = nullptr;
        for (QCheckBox *c : win->containersSection()->findChildren<QCheckBox *>())
            stopped = c;
        QVERIFY(stopped && stopped->text().contains(QLatin1String("(2)")));
        stopped->setChecked(false);
        QVERIFY(!win->containerSwitch(QStringLiteral("redis-viejo")));
        QVERIFY(win->containerSwitch(QStringLiteral("tienda-web-1")));
        stopped->setChecked(true);
        QVERIFY(win->containerSwitch(QStringLiteral("redis-viejo")));
        // Lo detuviste tú: no avisa que «se detuvo»
        win->poll();
        QTest::qWait(300);
        QVERIFY2(!win->lastNotice().contains(QLatin1String("tienda-db-1")), qPrintable(win->lastNotice()));
        // Encenderlo de nuevo
        spy.clear();
        win->containerSwitch(QStringLiteral("tienda-db-1"))->click();
        QVERIFY(spy.wait(3000));
        QTRY_VERIFY_WITH_TIMEOUT(win->containerSwitch(QStringLiteral("tienda-db-1"))->isChecked(), 3000);
        // Se detiene por fuera (otro programa, o se cayó): sí avisa
        QCOMPARE(win->docker()->actAndWait(QStringLiteral("b2c3d4e5f6a7b8c9"), QStringLiteral("stop"), 3000), QString());
        win->poll();
        QTRY_VERIFY_WITH_TIMEOUT(win->lastNotice().contains(QLatin1String("tienda-db-1")), 3000);
        QCOMPARE(win->docker()->actAndWait(QStringLiteral("b2c3d4e5f6a7b8c9"), QStringLiteral("start"), 3000), QString());
        win->poll();
    }

    void motivoDelFallo()
    {
        // Tomcat está fallado en la simulación: la tarjeta dice por qué (del registro, sin abrirlo)
        win->poll();
        QTRY_VERIFY_WITH_TIMEOUT(win->failureText(QStringLiteral("tomcat10.service")).contains(QLatin1String("BindException")), 5000);
        bool shown = false;
        for (QFrame *f : win->findChildren<QFrame *>(QStringLiteral("reason")))
            if (f->isVisibleTo(win))
                for (QLabel *l : f->findChildren<QLabel *>())
                    shown |= l->text().contains(QLatin1String("Motivo: java.net.BindException"));
        QVERIFY(shown);
        // Si vuelve a funcionar, el motivo desaparece
        backend->setState(QStringLiteral("tomcat10.service"), QStringLiteral("active"));
        win->poll();
        QVERIFY(win->failureText(QStringLiteral("tomcat10.service")).isEmpty());
        backend->setState(QStringLiteral("tomcat10.service"), QStringLiteral("failed"));
        win->poll();
    }

    void registroConBusqueda()
    {
        auto *dlg = new LogDialog(QStringLiteral("Tomcat"), QStringLiteral("tomcat10.service"), win);
        dlg->show();
        QTRY_VERIFY_WITH_TIMEOUT(dlg->shownText().contains(QLatin1String("BindException")), 5000);
        QCOMPARE(dlg->shownText().split(QLatin1Char('\n')).size(), 10);
        // Sin acentos: "nandu" encuentra "ñandú"
        dlg->searchBox()->setText(QStringLiteral("nandu"));
        QCOMPARE(dlg->countText(), QStringLiteral("1 de 1"));
        dlg->searchBox()->setText(QStringLiteral("starting"));
        QCOMPARE(dlg->countText(), QStringLiteral("2 de 2"));               // empieza por la más nueva
        QTest::keyClick(dlg->searchBox(), Qt::Key_Return);
        QCOMPARE(dlg->countText(), QStringLiteral("1 de 2"));               // Enter: siguiente (vuelve arriba)
        QTest::keyClick(dlg->searchBox(), Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(dlg->countText(), QStringLiteral("2 de 2"));
        // Solo las líneas que coinciden
        dlg->onlyMatchesBox()->setChecked(true);
        QCOMPARE(dlg->shownText().split(QLatin1Char('\n')).size(), 2);
        dlg->searchBox()->setText(QStringLiteral("no aparece en ninguna"));
        QVERIFY2(dlg->shownText().contains(QStringLiteral("Ninguna línea coincide")), qPrintable(dlg->shownText()));
        QCOMPARE(dlg->countText(), QStringLiteral("Sin coincidencias"));
        dlg->searchBox()->clear();
        dlg->onlyMatchesBox()->setChecked(false);
        // Solo errores: se vuelve a pedir a journalctl con -p err
        dlg->levelBox()->setCurrentIndex(2);
        QTRY_VERIFY_WITH_TIMEOUT(!dlg->shownText().contains(QLatin1String("Iniciando")), 5000);
        QVERIFY(dlg->shownText().contains(QLatin1String("BindException")));
        QVERIFY(dlg->shownText().contains(QLatin1String("error viejo")));
        dlg->close();
        // El de un contenedor
        auto *dd = new LogDialog(QStringLiteral("tienda-web-1"), win->docker(), QStringLiteral("a1b2c3d4e5f6a7b8"), win);
        dd->show();
        QTRY_VERIFY_WITH_TIMEOUT(dd->shownText().contains(QLatin1String("stderr: connect() failed")), 3000);
        QVERIFY(!dd->levelBox()->isVisible());                              // stdout/stderr: no hay niveles
        dd->close();
    }

    void sitiosLocales()
    {
        // Todo dentro de una carpeta temporal que hace de / (el ayudante solo anota las órdenes)
        QTemporaryDir root;
        const QString user = qEnvironmentVariable("USER", QStringLiteral("prueba"));
        const QByteArray r = root.path().toLocal8Bit();
        QString who;
        {
            QProcess id;
            id.start(QStringLiteral("id"), {QStringLiteral("-un")});
            id.waitForFinished();
            who = QString::fromLocal8Bit(id.readAll()).trimmed();
        }
        Q_UNUSED(user)
        const QString home = root.path() + QStringLiteral("/home/") + who;
        QDir().mkpath(home + QStringLiteral("/web"));
        QDir().mkpath(root.path() + QStringLiteral("/etc/ca-certificates/trust-source/anchors"));
        QFile hosts(root.path() + QStringLiteral("/etc/hosts"));
        QVERIFY(hosts.open(QIODevice::WriteOnly));
        hosts.write("127.0.0.1 localhost\n");
        hosts.close();
        qputenv("SERVIPANEL_ROOT", r);
        qputenv("SERVIPANEL_NO_PKEXEC", "1");
        qputenv("SERVIPANEL_TEST_USER", who.toLocal8Bit());
        qputenv("SERVIPANEL_CADDY", "/bin/sh");
        qputenv("XDG_DATA_HOME", (home + QStringLiteral("/.local/share")).toLocal8Bit());

        Sites::save({});              // los ajustes de prueba (~/.qttest) pueden traer algo de una corrida anterior
        SitesDialog *d = win->sitesDialog();
        d->refresh();
        QSignalSpy changed(d, &SitesDialog::changed);
        QCOMPARE(d->addSite({QStringLiteral("tienda.test"), QStringLiteral("puerto"), QStringLiteral("8081")}), QString());
        QVERIFY2(d->busy(), qPrintable(d->lastMessage()));
        QVERIFY(changed.wait(10000));
        QVERIFY2(d->lastMessage().startsWith(QLatin1String("Listo")), qPrintable(d->lastMessage()));
        QFile caddy(root.path() + QStringLiteral("/etc/servipanel/sitios/Caddyfile"));
        QVERIFY(caddy.open(QIODevice::ReadOnly));
        const QString conf = QString::fromUtf8(caddy.readAll());
        caddy.close();
        QVERIFY(conf.contains(QLatin1String("tienda.test {")));
        QVERIFY(conf.contains(QLatin1String("reverse_proxy localhost:8081")));
        QCOMPARE(Sites::load().size(), 1);
        // La primera vez también confía en la autoridad (una sola contraseña)
        QVERIFY(QFile::exists(root.path() + QStringLiteral("/etc/ca-certificates/trust-source/anchors/servipanel-") + who + QStringLiteral(".crt")));
        QVERIFY(Sites::caTrustedBySystem());
        // Cada vez que llega el estado del servicio, la lista no se vuelve a armar (no parpadea, no pierde el clic)
        QPointer<QPushButton> open;
        for (QPushButton *btn : d->findChildren<QPushButton *>())
            if (btn->text() == QStringLiteral("Abrir"))
                open = btn;
        QVERIFY(open);
        backend->refresh(QStringLiteral("servipanel-sitios.service"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(open);
        // En el 8081 no hay nada encendido: lo dice al agregarlo y en la lista, y se borra solo al encenderlo
        QVERIFY2(d->lastMessage().contains(QLatin1String("Nada responde en el puerto 8081")), qPrintable(d->lastMessage()));
        auto rowSays = [d](const QString &text) {
            for (QLabel *l : d->findChildren<QLabel *>())
                if (l->text() == text)
                    return true;
            return false;
        };
        QVERIFY(rowSays(QStringLiteral("→ puerto 8081 · nada responde ahí")));
        backend->busy.insert(8081);
        backend->refresh(QStringLiteral("servipanel-sitios.service"));
        QTRY_VERIFY(rowSays(QStringLiteral("→ puerto 8081")));
        backend->busy.remove(8081);
        backend->refresh(QStringLiteral("servipanel-sitios.service"));
        QTRY_VERIFY(rowSays(QStringLiteral("→ puerto 8081 · nada responde ahí")));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(open);                                                      // y sin volver a armar la lista
        // Nombre repetido: ni se intenta
        QVERIFY(!d->addSite({QStringLiteral("tienda.test"), QStringLiteral("puerto"), QStringLiteral("9000")}).isEmpty());
        // Sugerencias de puertos: los servicios y los contenedores
        bool hasContainer = false;
        for (const auto &sug : win->portSuggestions())
            hasContainer |= sug.second == 8081 && sug.first.contains(QLatin1String("tienda-web-1"));
        QVERIFY(hasContainer);
        // Un error del ayudante se muestra (carpeta que no existe)
        changed.clear();
        QCOMPARE(d->addSite({QStringLiteral("blog.test"), QStringLiteral("carpeta"), home + QStringLiteral("/no-existe")}), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!d->busy(), 10000);
        QVERIFY2(d->lastMessage().contains(QLatin1String("No existe la carpeta")), qPrintable(d->lastMessage()));
        QCOMPARE(Sites::load().size(), 1);                                  // no se guardó
        // Quitar el último: se quita todo
        QCOMPARE(d->removeSite(QStringLiteral("tienda.test")), QString());
        QVERIFY(changed.wait(10000));
        QVERIFY(!QFile::exists(root.path() + QStringLiteral("/etc/servipanel/sitios/Caddyfile")));
        QVERIFY(Sites::load().isEmpty());
        QVERIFY(hosts.open(QIODevice::ReadOnly));
        QVERIFY(!hosts.readAll().contains("tienda.test"));
        for (const char *v : {"SERVIPANEL_ROOT", "SERVIPANEL_NO_PKEXEC", "SERVIPANEL_TEST_USER", "SERVIPANEL_CADDY", "XDG_DATA_HOME"})
            qunsetenv(v);
    }

    void cleanupTestCase() { delete win; }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
