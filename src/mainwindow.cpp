#include "mainwindow.h"
#include "dbtools.h"
#include "i18n.h"
#include "icons.h"
#include "logdialog.h"
#include "logs.h"
#include "polkitrule.h"
#include "sitesdialog.h"
#include "switch.h"
#include "sysinfo.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryFile>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <pwd.h>
#include <unistd.h>

static const char *QSS = R"(
QFrame#card { background: palette(base); border: 1px solid palette(mid); border-radius: 10px; }
QFrame#notice { background: rgba(240, 180, 41, 40); border: 1px solid rgba(240, 180, 41, 140); border-radius: 8px; }
QFrame#reason { background: rgba(214, 69, 69, 28); border: 1px solid rgba(214, 69, 69, 110); border-radius: 8px; }
QFrame#crow { background: palette(base); border: 1px solid palette(mid); border-radius: 8px; }
QLabel#name { font-weight: bold; font-size: 14px; }
QLabel#dim { color: palette(placeholder-text); }
QLabel#statval { font-weight: bold; }
QPushButton#small, QToolButton#small { padding: 3px 10px; }
)";

static QString currentUser()
{
    if (const passwd *pw = getpwuid(getuid()))
        return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER");
}

static QLabel *label(const QString &text, const char *name = nullptr)
{
    auto *l = new QLabel(text);
    if (name)
        l->setObjectName(QLatin1String(name));
    return l;
}

static QPushButton *smallButton(const QString &text, const QString &accessible)
{
    auto *b = new QPushButton(text);
    b->setObjectName(QStringLiteral("small"));
    b->setAccessibleName(accessible);
    return b;
}

QString MainWindow::autostartFile()
{
    QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (cfg.isEmpty())
        cfg = QDir::homePath() + QStringLiteral("/.config");
    return cfg + QStringLiteral("/autostart/servipanel.desktop");
}

MainWindow::MainWindow(Backend *backend, QWidget *parent) : QMainWindow(parent), m_backend(backend)
{
    m_clock.start();
    setWindowTitle(QStringLiteral("ServiPanel"));
    setWindowIcon(Icons::app());
    setStyleSheet(QLatin1String(QSS));
    connect(m_backend, &Backend::actionFinished, this, &MainWindow::onActionFinished);
    connect(m_backend, &Backend::stateUpdated, this, &MainWindow::onStateUpdated);
    m_docker = new Docker(this);
    connect(m_docker, &Docker::updated, this, &MainWindow::updateContainers);
    connect(m_docker, &Docker::actionFinished, this, [this](const QString &id, const QString &verb, bool ok, const QString &error) {
        m_cpending.remove(id);
        if (!ok)
            m_cexpectStop.remove(id);
        if (!ok) {
            QString name = id;
            for (const Container &c : m_docker->containers())
                if (c.id == id)
                    name = c.name;
            m_status->setText(T("No se pudo %1 el contenedor %2: %3")
                                  .arg(verb == QLatin1String("start") ? T("iniciar") : verb == QLatin1String("stop") ? T("detener") : T("reiniciar"),
                                       name, error));
            if (isVisible())
                QMessageBox::warning(this, QStringLiteral("ServiPanel"), m_status->text());
            else
                notify(QStringLiteral("ServiPanel"), m_status->text());
        }
        updateContainers();
    });

    auto *root = new QWidget;
    auto *v = new QVBoxLayout(root);
    v->setContentsMargins(18, 16, 18, 12);
    v->setSpacing(10);

    // Encabezado
    auto *head = new QHBoxLayout;
    auto *ic = new QLabel;
    ic->setPixmap(Icons::app().pixmap(40, 40));
    head->addWidget(ic);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(label(QStringLiteral("ServiPanel"), "name"));
    titles->addWidget(label(T("Servicios de desarrollo de tu PC"), "dim"));
    head->addLayout(titles, 1);
    auto *add = new QPushButton(T("＋ Agregar servicio"));
    add->setAccessibleName(T("Agregar un servicio que no está en la lista"));
    add->setToolTip(T("Agregar cualquier servicio de systemd (por ejemplo, tu propia API)"));
    connect(add, &QPushButton::clicked, this, &MainWindow::addService);
    head->addWidget(add);
    auto *sitesBtn = new QPushButton(T("🔒 Sitios .test"));
    sitesBtn->setAccessibleName(T("Sitios locales con HTTPS (miproyecto.test)"));
    sitesBtn->setToolTip(T("Abrir tus proyectos como https://miproyecto.test, con candado"));
    connect(sitesBtn, &QPushButton::clicked, this, [this] {
        SitesDialog *d = sitesDialog();
        d->setSuggestions(portSuggestions());
        d->refresh();
        d->show();
        d->raise();
        d->activateWindow();
    });
    head->addWidget(sitesBtn);
    auto *settingsBtn = new QPushButton(T("⚙ Ajustes"));
    settingsBtn->setAccessibleName(T("Ajustes de ServiPanel"));
    head->addWidget(settingsBtn);
    v->addLayout(head);

    // Grupos ("Iniciar todo")
    m_groupsRow = new QHBoxLayout;
    m_groupsRow->setSpacing(6);
    v->addLayout(m_groupsRow);

    // Lista de servicios
    auto *listHost = new QWidget;
    m_list = new QVBoxLayout(listHost);
    m_list->setContentsMargins(0, 0, 4, 0);
    m_list->setSpacing(8);
    auto *scroll = new QScrollArea;
    scroll->setWidget(listHost);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    v->addWidget(scroll, 1);

    // Ajustes (en su propia ventana, para que la lista de servicios tenga todo el alto)
    auto *settingsDlg = new QDialog(this);
    settingsDlg->setWindowTitle(T("Ajustes — ServiPanel"));
    settingsDlg->setMinimumWidth(520);
    settingsDlg->setStyleSheet(QLatin1String(QSS));
    auto *o = new QVBoxLayout(settingsDlg);
    o->setContentsMargins(18, 14, 18, 14);
    o->setSpacing(8);
    connect(settingsBtn, &QPushButton::clicked, settingsDlg, [settingsDlg] {
        settingsDlg->show();
        settingsDlg->raise();
        settingsDlg->activateWindow();
    });
    auto addSetting = [&](const QString &key, const QString &text, bool on) {
        auto *r = new QHBoxLayout;
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        auto *sw = new Switch(text);
        l->setBuddy(sw);
        sw->setOn(on);
        r->addWidget(l, 1);
        r->addWidget(sw);
        o->addLayout(r);
        m_settingSwitches.insert(key, sw);
        return sw;
    };
    Switch *nopass = addSetting(QStringLiteral("nopass"), T("Iniciar y detener sin pedir contraseña"),
                                m_settings.value(QStringLiteral("nopass"), false).toBool());
    connect(nopass, &Switch::changed, this, &MainWindow::setNoPassword);
    auto *noteRow = new QHBoxLayout;
    m_nopassNote = label(QString(), "dim");
    m_nopassNote->setWordWrap(true);
    noteRow->addWidget(m_nopassNote, 1);
    m_nopassUpdate = smallButton(T("Actualizar"), T("Actualizar la lista de servicios que no piden contraseña"));
    connect(m_nopassUpdate, &QPushButton::clicked, this, [this] { setNoPassword(true); });
    noteRow->addWidget(m_nopassUpdate);
    o->addLayout(noteRow);
    Switch *autostart = addSetting(QStringLiteral("autostart"), T("Abrir ServiPanel junto al reloj al iniciar sesión"),
                                   QFile::exists(autostartFile()));
    connect(autostart, &Switch::changed, this, &MainWindow::setAutostart);
    Switch *tray = addSetting(QStringLiteral("tray"), T("Al cerrar, seguir junto al reloj si hay servicios activos"),
                              m_settings.value(QStringLiteral("tray"), true).toBool());
    connect(tray, &Switch::changed, this, [this](bool on) { m_settings.setValue(QStringLiteral("tray"), on); });
    Switch *warn = addSetting(QStringLiteral("notify"), T("Avisarme si un servicio se detiene solo"),
                              m_settings.value(QStringLiteral("notify"), true).toBool());
    connect(warn, &Switch::changed, this, [this](bool on) { m_settings.setValue(QStringLiteral("notify"), on); });

    auto *combos = new QGridLayout;
    auto *iconLbl = new QLabel(T("Ícono junto al reloj:"));
    m_trayKind = new QComboBox;
    m_trayKind->addItem(T("Monocromo (según el panel)"), QStringLiteral("mono"));
    m_trayKind->addItem(T("Monocromo claro (panel oscuro)"), QStringLiteral("mono-light"));
    m_trayKind->addItem(T("Monocromo oscuro (panel claro)"), QStringLiteral("mono-dark"));
    m_trayKind->addItem(T("A color"), QStringLiteral("color"));
    m_trayKind->setCurrentIndex(qMax(0, m_trayKind->findData(m_settings.value(QStringLiteral("trayIcon"), QStringLiteral("mono")))));
    iconLbl->setBuddy(m_trayKind);
    connect(m_trayKind, &QComboBox::currentIndexChanged, this, [this] {
        m_settings.setValue(QStringLiteral("trayIcon"), m_trayKind->currentData());
        if (m_tray)
            m_tray->setIcon(Icons::tray(m_trayKind->currentData().toString()));
    });
    combos->addWidget(iconLbl, 0, 0);
    combos->addWidget(m_trayKind, 0, 1);
    auto *langLbl = new QLabel(T("Idioma:"));
    m_language = new QComboBox;
    m_language->addItem(T("Según el sistema"), QStringLiteral("auto"));
    m_language->addItem(QStringLiteral("Español"), QStringLiteral("es"));
    m_language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    m_language->setCurrentIndex(qMax(0, m_language->findData(I18n::setting())));
    langLbl->setBuddy(m_language);
    connect(m_language, &QComboBox::currentIndexChanged, this, [this] {
        m_settings.setValue(QStringLiteral("language"), m_language->currentData());
        const auto answer = QMessageBox::question(this, QStringLiteral("ServiPanel"),
            T("El idioma se aplica al volver a abrir ServiPanel. ¿Reiniciarlo ahora?"));
        if (answer == QMessageBox::Yes) {
            QProcess::startDetached(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"), QStringLiteral("sleep 1; exec \"$0\""), QApplication::applicationFilePath()});
            quitApp();
        }
    });
    combos->addWidget(langLbl, 1, 0);
    combos->addWidget(m_language, 1, 1);
    combos->setColumnStretch(1, 1);
    o->addLayout(combos);
    auto *closeSettings = new QDialogButtonBox(QDialogButtonBox::Close);
    closeSettings->button(QDialogButtonBox::Close)->setText(T("Cerrar"));
    connect(closeSettings, &QDialogButtonBox::rejected, settingsDlg, &QDialog::close);
    o->addWidget(closeSettings);

    m_status = label(QString(), "dim");
    m_status->setTextFormat(Qt::PlainText);         // puede traer nombres de contenedores o errores de afuera
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);

    setCentralWidget(root);
    resize(680, 760);
    setMinimumWidth(580);

    QString why;
    if (!m_backend->available(&why))
        m_status->setText(why);
    setupTray();
    rebuild();

    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer] {
        poll();
        timer->setInterval(isVisible() ? 1500 : 4000);      // con la ventana oculta, revisa menos seguido
    });
    timer->start(1500);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        QTimer::singleShot(500, this, [this] {
            if (m_tray)
                m_tray->setIcon(Icons::tray(m_trayKind->currentData().toString()));
        });
    });
#endif
}

// ------------------------------------------------------------------ lista

void MainWindow::rebuild()
{
    while (QLayoutItem *it = m_list->takeAt(0)) {
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    m_cards.clear();
    QStringList missing;
    m_services = Services::resolve(m_backend, &missing);
    for (const Service &s : std::as_const(m_services))
        buildCard(s);
    if (m_services.isEmpty()) {
        auto *empty = label(T("No encontré servicios de desarrollo instalados.\nInstala alguno con tu gestor de paquetes "
                              "(por ejemplo: sudo pacman -S mariadb) o agrega tu propio servicio con «＋ Agregar servicio»."), "dim");
        empty->setWordWrap(true);
        m_list->addWidget(empty);
    }
    // Contenedores de Docker, debajo de los servicios
    m_containersBox = new QWidget;
    auto *cv = new QVBoxLayout(m_containersBox);
    cv->setContentsMargins(0, 8, 0, 0);
    cv->setSpacing(6);
    auto *ch = new QHBoxLayout;
    m_containersTitle = label(T("Contenedores"), "name");
    ch->addWidget(m_containersTitle);
    ch->addStretch(1);
    m_showStopped = new QCheckBox(T("Mostrar los detenidos"));
    m_showStopped->setChecked(m_settings.value(QStringLiteral("containersStopped"), true).toBool());
    connect(m_showStopped, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.setValue(QStringLiteral("containersStopped"), on);
        m_rowIds.clear();
        updateContainers();
    });
    ch->addWidget(m_showStopped);
    cv->addLayout(ch);
    m_containersNote = label(QString(), "dim");
    m_containersNote->setTextFormat(Qt::PlainText);
    m_containersNote->setWordWrap(true);
    m_containersNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cv->addWidget(m_containersNote);
    m_containerList = new QVBoxLayout;
    m_containerList->setSpacing(6);
    cv->addLayout(m_containerList);
    m_containersBox->hide();
    m_list->addWidget(m_containersBox);
    m_rows.clear();
    m_rowIds.clear();

    m_missing = label(missing.isEmpty() ? QString() : T("No instalados: %1").arg(missing.join(QStringLiteral(", "))), "dim");
    m_missing->setWordWrap(true);
    m_list->addWidget(m_missing);
    m_list->addStretch(1);
    rebuildGroups();
    poll();
    rebuildTrayMenu();
    refreshNoPasswordNote();
}

void MainWindow::rebuildGroups()
{
    while (QLayoutItem *it = m_groupsRow->takeAt(0)) {
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    if (m_services.isEmpty())
        return;
    m_groupsRow->addWidget(label(T("Grupos:"), "dim"));
    const QList<Group> groups = Services::groups();
    for (const Group &g : groups) {
        auto *b = new QToolButton;
        b->setObjectName(QStringLiteral("small"));
        b->setText(g.name);
        b->setAccessibleName(T("Grupo %1: iniciar o detener todos sus servicios").arg(g.name));
        b->setToolTip(g.units.join(QStringLiteral(", ")));
        b->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(b);
        const QString name = g.name;
        connect(menu->addAction(T("▶ Iniciar todos")), &QAction::triggered, this, [this, name] { startGroup(name, true); });
        connect(menu->addAction(T("■ Detener todos")), &QAction::triggered, this, [this, name] { startGroup(name, false); });
        menu->addSeparator();
        connect(menu->addAction(T("Editar…")), &QAction::triggered, this, [this, name] { editGroup(name); });
        connect(menu->addAction(T("Borrar")), &QAction::triggered, this, [this, name] {
            QList<Group> gs = Services::groups();
            gs.erase(std::remove_if(gs.begin(), gs.end(), [&](const Group &x) { return x.name == name; }), gs.end());
            Services::saveGroups(gs);
            rebuildGroups();
            rebuildTrayMenu();
        });
        b->setMenu(menu);
        m_groupsRow->addWidget(b);
    }
    auto *addGroup = new QToolButton;
    addGroup->setObjectName(QStringLiteral("small"));
    addGroup->setText(groups.isEmpty() ? T("＋ Crear grupo (ej. LAMP)") : T("＋ Grupo"));
    addGroup->setAccessibleName(T("Crear un grupo de servicios para iniciarlos juntos"));
    connect(addGroup, &QToolButton::clicked, this, [this] { editGroup(QString()); });
    m_groupsRow->addWidget(addGroup);
    m_groupsRow->addStretch(1);
}

void MainWindow::buildCard(const Service &s)
{
    ServiceCard c;
    c.svc = s;
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("card"));
    c.frame = f;
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(14, 10, 14, 10);
    v->setSpacing(6);

    auto *top = new QHBoxLayout;
    c.dot = new QLabel;
    top->addWidget(c.dot);
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    names->addWidget(label(s.spec.name, "name"));
    c.state = new QLabel;
    names->addWidget(c.state);
    top->addLayout(names, 1);
    c.sw = new Switch(T("Iniciar o detener %1").arg(s.spec.name));
    top->addWidget(c.sw, 0, Qt::AlignTop);
    v->addLayout(top);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    auto stat = [&](int col, const QString &title) {
        grid->addWidget(label(title, "dim"), 0, col);
        auto *val = label(QStringLiteral("—"), "statval");
        QFont bold = val->font();
        bold.setBold(true);
        val->setMinimumWidth(QFontMetrics(bold).horizontalAdvance(QStringLiteral("100,0 %  ")));
        grid->addWidget(val, 1, col);
        return val;
    };
    c.ports = stat(0, s.spec.ports.size() > 1 ? T("Puertos") : T("Puerto"));
    if (!s.portSource.isEmpty())
        c.ports->setToolTip(T("Leído de %1").arg(s.portSource));
    c.memory = stat(1, T("Memoria"));
    c.cpu = stat(2, T("CPU"));
    c.uptime = stat(3, T("Encendido"));
    grid->setColumnStretch(4, 1);
    v->addLayout(grid);

    const QString unit = s.unit;
    // Aviso para bases de datos que fallan: casi siempre falta prepararlas la primera vez
    if (DbTools::isDatabase(s.spec.id)) {
        auto *notice = new QFrame;
        notice->setObjectName(QStringLiteral("notice"));
        auto *nl = new QHBoxLayout(notice);
        nl->setContentsMargins(10, 6, 10, 6);
        auto *txt = new QLabel(T("¿Es la primera vez que la usas? Puede que falte preparar los datos."));
        txt->setWordWrap(true);
        nl->addWidget(txt, 1);
        auto *prep = smallButton(T("Preparar"), T("Preparar los datos de %1 por primera vez").arg(s.spec.name));
        connect(prep, &QPushButton::clicked, this, [this, s] { prepareData(s); });
        nl->addWidget(prep);
        notice->hide();
        v->addWidget(notice);
        c.firstTime = notice;
    }

    // Por qué falló: la última línea de error del propio servicio, sin abrir el registro
    {
        auto *box = new QFrame;
        box->setObjectName(QStringLiteral("reason"));
        auto *rl = new QHBoxLayout(box);
        rl->setContentsMargins(10, 6, 10, 6);
        c.reason = new QLabel;
        c.reason->setTextFormat(Qt::PlainText);       // viene del registro: nunca se interpreta como HTML
        c.reason->setWordWrap(true);
        c.reason->setTextInteractionFlags(Qt::TextSelectableByMouse);
        rl->addWidget(c.reason, 1);
        auto *errs = smallButton(T("Ver errores"), T("Ver los errores de %1 en el registro").arg(s.spec.name));
        const QString title = s.spec.name, u = s.unit;
        connect(errs, &QPushButton::clicked, this, [this, title, u] {
            (new LogDialog(title, u, this, Logs::Level::Warnings))->show();
        });
        rl->addWidget(errs, 0, Qt::AlignTop);
        box->hide();
        v->addWidget(box);
        c.reasonBox = box;
    }

    auto *tools = new QHBoxLayout;
    c.restart = smallButton(T("Reiniciar"), T("Reiniciar %1").arg(s.spec.name));
    tools->addWidget(c.restart);
    auto *logs = smallButton(T("Registro"), T("Ver el registro de %1").arg(s.spec.name));
    tools->addWidget(logs);
    if (!s.spec.webScheme.isEmpty() && !s.spec.ports.isEmpty()) {
        c.web = smallButton(T("Navegador"), T("Abrir %1 en el navegador").arg(s.spec.name));
        const QUrl url(QStringLiteral("%1://localhost:%2").arg(s.spec.webScheme).arg(s.spec.ports.first()));
        connect(c.web, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(url); });
        tools->addWidget(c.web);
    }
    if (s.spec.id == QLatin1String("sitios")) {
        auto *sitesBtn = smallButton(T("Sitios…"), T("Ver y cambiar los sitios locales"));
        connect(sitesBtn, &QPushButton::clicked, this, [this] {
            SitesDialog *d = sitesDialog();
            d->setSuggestions(portSuggestions());
            d->refresh();
            d->show();
            d->raise();
        });
        tools->addWidget(sitesBtn);
    }

    // Menú "Más": consola, phpMyAdmin/Adminer, configuración, preparar datos, quitar
    auto *more = new QToolButton;
    more->setObjectName(QStringLiteral("small"));
    more->setText(T("Más"));
    more->setAccessibleName(T("Más opciones de %1").arg(s.spec.name));
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    if (DbTools::isDatabase(s.spec.id)) {
        const QString cmd = DbTools::consoleCommand(s.spec.id);
        connect(menu->addAction(T("Abrir consola (%1)").arg(cmd)), &QAction::triggered, this, [this, cmd, s] {
            if (DbTools::openTerminal(cmd, s.spec.name).isEmpty())
                m_status->setText(T("No encontré una terminal. Ejecuta a mano: %1").arg(cmd));
        });
        const auto web = DbTools::webTools(s.spec.id);
        for (const auto &w : web) {
            const QUrl url(w.second);
            connect(menu->addAction(T("Abrir %1").arg(w.first)), &QAction::triggered, this, [url] { QDesktopServices::openUrl(url); });
        }
        connect(menu->addAction(T("Preparar los datos (primera vez)…")), &QAction::triggered, this, [this, s] { prepareData(s); });
    }
    for (const QString &dir : s.spec.configDirs) {
        if (QFileInfo(dir).isDir()) {
            connect(menu->addAction(T("Abrir carpeta de configuración (%1)").arg(dir)), &QAction::triggered, this,
                    [dir] { QDesktopServices::openUrl(QUrl::fromLocalFile(dir)); });
            break;
        }
    }
    connect(menu->addAction(T("Copiar el nombre de la unidad (%1)").arg(unit)), &QAction::triggered, this,
            [unit] { QGuiApplication::clipboard()->setText(unit); });
    if (s.spec.id.startsWith(QLatin1String("custom:"))) {
        menu->addSeparator();
        connect(menu->addAction(T("Quitar de la lista (no desinstala nada)")), &QAction::triggered, this, [this, s] { removeService(s); });
    }
    more->setMenu(menu);
    tools->addWidget(more);
    tools->addStretch(1);
    c.boot = new QCheckBox(T("Iniciar al encender la PC"));
    c.boot->setAccessibleName(T("Iniciar %1 al encender la PC").arg(s.spec.name));
    tools->addWidget(c.boot);
    v->addLayout(tools);

    connect(c.sw, &Switch::changed, this, [this, unit](bool on) {
        request(unit, on ? QStringLiteral("start") : QStringLiteral("stop"));
    });
    connect(c.restart, &QPushButton::clicked, this, [this, unit] { request(unit, QStringLiteral("restart")); });
    connect(c.boot, &QCheckBox::clicked, this, [this, unit](bool on) {
        request(unit, on ? QStringLiteral("enable") : QStringLiteral("disable"));
    });
    const QString title = s.spec.name;
    connect(logs, &QPushButton::clicked, this, [this, title, unit] { (new LogDialog(title, unit, this))->show(); });

    m_list->addWidget(f);
    m_cards << c;
}

static QString stateLabel(const ServiceState &st, QColor *color, bool dark)
{
    if (st.failed()) {
        *color = dark ? QColor(0xff, 0x6b, 0x6b) : QColor(0xd6, 0x45, 0x45);
        return T("Falló");
    }
    if (st.active == QLatin1String("activating")) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return T("Iniciando…");
    }
    if (st.active == QLatin1String("deactivating")) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return T("Deteniendo…");
    }
    if (st.running()) {
        *color = dark ? QColor(0x2f, 0xd2, 0x7a) : QColor(0x1f, 0x9d, 0x5c);
        return T("Activo");
    }
    *color = QColor(0x8b, 0x93, 0xa0);
    return T("Detenido");
}

void MainWindow::updateCard(ServiceCard &c, const ServiceState &st, const QSet<int> &listening)
{
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    QColor color;
    QString text = stateLabel(st, &color, dark);
    const bool pending = m_pending.contains(c.svc.unit);
    const QString pverb = m_pending.value(c.svc.unit).first;
    const bool pendingRun = pending && pverb != QLatin1String("enable") && pverb != QLatin1String("disable");
    if (pendingRun && !st.busy()) {
        text = pverb == QLatin1String("stop") ? T("Deteniendo…") : T("Iniciando…");
        color = QColor(0xf0, 0xb4, 0x29);
    }
    if (st.failed() && !st.result.isEmpty() && st.result != QLatin1String("success"))
        text += T(" (%1) — mira el registro").arg(st.result);
    c.dot->setPixmap(Icons::dot(color, 12));
    c.state->setText(QStringLiteral("<span style='color:%1'>%2</span> · %3").arg(color.name(), text.toHtmlEscaped(), c.svc.unit));
    c.state->setAccessibleName(QStringLiteral("%1: %2").arg(c.svc.spec.name, text));
    if (c.firstTime)
        c.firstTime->setVisible(st.failed() && !pendingRun);
    const QString why = m_failures.value(c.svc.unit);
    c.reason->setText(T("Motivo: %1").arg(why.size() > 400 ? why.left(400) + QStringLiteral("…") : why));
    c.reason->setToolTip(why);
    c.reasonBox->setVisible(st.failed() && !pendingRun && !why.isEmpty());

    // Mientras se cumple un pedido, el interruptor muestra lo que pidió la persona (no salta de vuelta)
    bool on = st.running() || st.active == QLatin1String("activating");
    if (pendingRun)
        on = pverb != QLatin1String("stop");
    c.sw->setOn(on);
    c.sw->setBusy(st.busy() || pendingRun);
    c.restart->setEnabled(st.running() && !st.busy() && !pending);

    // Algunos sistemas actualizan el estado de inicio recién tras recargar systemd: se respeta lo pedido
    if (m_bootWanted.contains(c.svc.unit) && (m_bootWanted.value(c.svc.unit).first == st.enabled()
                                              || m_clock.elapsed() - m_bootWanted.value(c.svc.unit).second > 60000))
        m_bootWanted.remove(c.svc.unit);
    c.boot->blockSignals(true);
    c.boot->setChecked(m_bootWanted.contains(c.svc.unit) ? m_bootWanted.value(c.svc.unit).first : st.enabled());
    c.boot->blockSignals(false);
    c.boot->setEnabled(st.unitFileState != QLatin1String("static") && st.unitFileState != QLatin1String("masked"));

    QStringList p;
    bool anyUp = false;
    for (int port : c.svc.spec.ports) {
        const bool up = listening.contains(port);
        anyUp |= up;
        p << QString::number(port) + (up ? QStringLiteral(" ✓") : QString());
    }
    c.ports->setText(p.isEmpty() ? QStringLiteral("—") : p.join(QStringLiteral(" · ")));
    QStringList tip;
    if (!c.svc.portSource.isEmpty())
        tip << T("Leído de %1").arg(c.svc.portSource);
    if (!p.isEmpty())
        tip << (anyUp ? T("✓ = está recibiendo conexiones") : T("Ningún puerto responde todavía"));
    c.ports->setToolTip(tip.join(QLatin1Char('\n')));
    if (c.web)
        c.web->setEnabled(st.running() && anyUp);

    if (st.running()) {
        const quint64 mem = st.memory ? st.memory : SysInfo::processRss(st.mainPid);
        c.memory->setText(mem ? SysInfo::humanBytes(mem) : QStringLiteral("—"));
        const qint64 now = m_clock.elapsed();
        QString cpu = QStringLiteral("…");
        if (st.cpuNsec == std::numeric_limits<quint64>::max()) {
            cpu = QStringLiteral("—");
        } else {
            const auto prev = m_cpuPrev.value(c.svc.unit, {0, -1});
            if (prev.second >= 0 && now > prev.second)
                cpu = QStringLiteral("%1 %").arg(QLocale(I18n::language() == QLatin1String("en") ? QLocale::English : QLocale::Spanish)
                    .toString(SysInfo::cpuPercent(prev.first, st.cpuNsec, (now - prev.second) / 1000.0, QThread::idealThreadCount()), 'f', 1));
            m_cpuPrev.insert(c.svc.unit, {st.cpuNsec, now});
        }
        c.cpu->setText(cpu);
        const qint64 since = st.activeSinceUsec ? QDateTime::currentMSecsSinceEpoch() / 1000 - st.activeSinceUsec / 1000000 : -1;
        c.uptime->setText(since >= 0 ? SysInfo::humanDuration(since) : QStringLiteral("—"));
    } else {
        m_cpuPrev.remove(c.svc.unit);
        c.memory->setText(QStringLiteral("—"));
        c.cpu->setText(QStringLiteral("—"));
        c.uptime->setText(QStringLiteral("—"));
    }
}

void MainWindow::poll()
{
    // Pide el estado de cada servicio sin esperar: las respuestas llegan por onStateUpdated,
    // así la ventana nunca se congela aunque systemd tarde en responder
    m_listening = m_backend->listeningPorts();
    for (const ServiceCard &c : std::as_const(m_cards))
        m_backend->refresh(c.svc.unit);
    // Contenedores: si docker.service está detenido no se toca el socket (lo encendería solo)
    bool dockerInstalled = false, dockerRunning = false;
    for (const ServiceCard &c : std::as_const(m_cards))
        if (c.svc.spec.id == QLatin1String("docker")) {
            dockerInstalled = true;
            const ServiceState st = m_states.value(c.svc.unit, m_backend->cached(c.svc.unit));
            dockerRunning = st.running();
        }
    m_docker->setDockerRunning(!dockerInstalled || dockerRunning);
    if (dockerInstalled || QFileInfo::exists(m_docker->socketPath()) || m_docker->demo()
        || m_docker->engineName() == QLatin1String("Docker Desktop"))
        m_docker->poll();                    // con los eventos de Docker, casi no pregunta
}

void MainWindow::onStateUpdated(const QString &unit)
{
    for (ServiceCard &c : m_cards) {
        if (c.svc.unit != unit)
            continue;
        const ServiceState st = m_backend->cached(unit);
        const ServiceState old = m_states.value(unit);
        const qint64 now = m_clock.elapsed();
        if (m_pending.contains(unit)) {
            const auto [verb, since] = m_pending.value(unit);
            const bool startLike = verb == QLatin1String("start") || verb == QLatin1String("restart");
            const bool settled = !st.busy() && now - since > 1500;
            if (startLike && st.failed() && settled) {
                m_pending.remove(unit);
                notify(T("%1 no pudo iniciar").arg(c.svc.spec.name), T("Revisa el registro para ver el error."));
            } else if ((startLike && st.running() && settled) || (verb == QLatin1String("stop") && !st.running() && settled)
                       || verb == QLatin1String("enable") || verb == QLatin1String("disable") || now - since > 90000) {
                m_pending.remove(unit);
            }
        } else if (old.exists && old.running() && !st.running() && !st.busy()
                   && m_settings.value(QStringLiteral("notify"), true).toBool()) {
            notify(T("%1 se detuvo").arg(c.svc.spec.name), st.failed() ? T("Falló: revisa el registro.") : QString());
        }
        m_states.insert(unit, st);
        if (!st.failed())
            m_failures.remove(unit);
        else if (!m_failures.contains(unit))
            fetchFailure(unit);
        updateCard(c, st, m_listening);
        if (c.svc.spec.id == QLatin1String("docker") && old.running() != st.running())
            QTimer::singleShot(0, this, &MainWindow::poll);   // Docker se encendió o apagó: los contenedores también
    }
}

// Busca en el registro por qué falló el último intento (sin esperar)
void MainWindow::fetchFailure(const QString &unit)
{
    m_failures.insert(unit, QString());
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, unit] {
        p->deleteLater();
        if (!m_failures.contains(unit))
            return;                                     // ya no está fallado
        m_failures.insert(unit, Logs::failureReason(Logs::parseJournal(p->readAllStandardOutput())));
        for (ServiceCard &c : m_cards)
            if (c.svc.unit == unit)
                updateCard(c, m_states.value(unit), m_listening);
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            p->deleteLater();
    });
    p->start(Logs::journalctl(), Logs::journalArgs(unit, Logs::Range::Last, Logs::Level::All, 80));
}

const ServiceCard *MainWindow::card(const QString &unit) const
{
    for (const ServiceCard &c : m_cards)
        if (c.svc.unit == unit)
            return &c;
    return nullptr;
}

// Antes de iniciar: ¿algún puerto ya lo usa otro programa? Devuelve true si se puede seguir.
bool MainWindow::confirmPorts(const QList<const ServiceCard *> &cards)
{
    m_listening = m_backend->listeningPorts();
    QStringList lines;
    for (const ServiceCard *c : cards) {
        if (m_states.value(c->svc.unit).running())
            continue;
        for (int port : Services::busyPorts(c->svc, m_listening)) {
            const QString owner = m_backend->portOwner(port);
            lines << (owner.isEmpty() ? T("• %1: el puerto %2 ya lo usa otro programa").arg(c->svc.spec.name).arg(port)
                                      : T("• %1: el puerto %2 ya lo usa «%3»").arg(c->svc.spec.name).arg(port).arg(owner));
        }
    }
    if (lines.isEmpty())
        return true;
    return QMessageBox::question(this, QStringLiteral("ServiPanel"),
               T("Puertos ocupados:\n%1\n\nSi lo inicias así, probablemente falle. Detén el otro programa o cambia el puerto. "
                 "¿Iniciar igual?").arg(lines.join(QLatin1Char('\n'))),
               QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void MainWindow::request(const QString &unit, const QString &verb, bool ask)
{
    const ServiceCard *c = card(unit);
    if (!c)
        return;
    if (ask && verb == QLatin1String("start") && !confirmPorts({c})) {
        onStateUpdated(unit);                 // el interruptor vuelve a su lugar
        return;
    }
    m_pending.insert(unit, {verb, m_clock.elapsed()});
    m_status->clear();
    m_backend->act(unit, verb);
    onStateUpdated(unit);
}

void MainWindow::startGroup(const QString &name, bool start)
{
    Group group;
    for (const Group &g : Services::groups())
        if (g.name == name)
            group = g;
    const QList<Service> list = Services::ordered(m_services, group.units, !start);
    if (list.isEmpty())
        return;
    QList<const ServiceCard *> cards;
    for (const Service &s : list)
        if (const ServiceCard *c = card(s.unit))
            cards << c;
    if (start && !confirmPorts(cards))
        return;
    for (const ServiceCard *c : cards) {
        const ServiceState st = m_states.value(c->svc.unit);
        if (start && !st.running())
            request(c->svc.unit, QStringLiteral("start"), false);
        else if (!start && (st.running() || st.busy()))
            request(c->svc.unit, QStringLiteral("stop"), false);
    }
}

void MainWindow::onActionFinished(const QString &unit, const QString &verb, bool ok, const QString &error)
{
    if (ok && (verb == QLatin1String("enable") || verb == QLatin1String("disable")))
        m_bootWanted.insert(unit, {verb == QLatin1String("enable"), m_clock.elapsed()});
    if (!ok) {
        m_pending.remove(unit);
        const ServiceCard *c = card(unit);
        const QString name = c ? c->svc.spec.name : unit;
        QString what;
        if (verb == QLatin1String("start")) what = T("No se pudo iniciar %1: %2");
        else if (verb == QLatin1String("stop")) what = T("No se pudo detener %1: %2");
        else if (verb == QLatin1String("restart")) what = T("No se pudo reiniciar %1: %2");
        else what = T("No se pudo cambiar el inicio automático de %1: %2");
        m_status->setText(what.arg(name, error));
        if (isVisible())
            QMessageBox::warning(this, QStringLiteral("ServiPanel"), m_status->text());
        else
            notify(QStringLiteral("ServiPanel"), m_status->text());
    }
    poll();
}

QList<Switch *> MainWindow::switches() const { return findChildren<Switch *>(); }

Switch *MainWindow::serviceSwitch(const QString &unit) const
{
    const ServiceCard *c = card(unit);
    return c ? c->sw : nullptr;
}

// ------------------------------------------------------------------ agregar / quitar / grupos

void MainWindow::addService()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, T("Agregar servicio"),
        T("Nombre del servicio de systemd (por ejemplo: mi-api o mi-api.service):"), QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    const QString unit = Catalog::normalizeUnit(name);
    if (unit.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"), T("«%1» no es un nombre de servicio válido.").arg(name));
        return;
    }
    if (!m_backend->query(unit).exists) {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"),
            T("No encontré el servicio %1 en el sistema. Comprueba el nombre con:\nsystemctl list-unit-files --type=service").arg(unit));
        return;
    }
    const QString portsText = QInputDialog::getText(this, T("Agregar servicio"),
        T("Puertos que usa %1, separados por coma (opcional, para saber si responde):").arg(unit), QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;
    QList<int> ports;
    const QStringList parts = portsText.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &p : parts) {
        const int n = p.trimmed().toInt();
        if (n > 0 && n < 65536)
            ports << n;
    }
    QList<ServiceSpec> extra = Services::extraFromSettings();
    for (const ServiceSpec &e : std::as_const(extra))
        if (e.units.value(0) == unit)
            return;
    extra << Catalog::custom(unit, ports);
    Services::saveExtra(extra);
    rebuild();
}

void MainWindow::removeService(const Service &s)
{
    QList<ServiceSpec> extra = Services::extraFromSettings();
    extra.erase(std::remove_if(extra.begin(), extra.end(), [&](const ServiceSpec &e) { return e.units.value(0) == s.unit; }),
                extra.end());
    Services::saveExtra(extra);
    rebuild();
}

void MainWindow::editGroup(const QString &oldName)
{
    QList<Group> groups = Services::groups();
    Group current;
    for (const Group &g : std::as_const(groups))
        if (g.name == oldName)
            current = g;
    QDialog dlg(this);
    dlg.setWindowTitle(oldName.isEmpty() ? T("Nuevo grupo") : T("Editar grupo"));
    auto *v = new QVBoxLayout(&dlg);
    auto *nameLbl = new QLabel(T("Nombre del grupo:"));
    auto *nameEdit = new QLineEdit(current.name);
    nameEdit->setPlaceholderText(QStringLiteral("LAMP"));
    nameEdit->setMaxLength(40);
    nameLbl->setBuddy(nameEdit);
    v->addWidget(nameLbl);
    v->addWidget(nameEdit);
    v->addWidget(new QLabel(T("Servicios que se inician y detienen juntos:")));
    QList<QPair<QCheckBox *, QString>> checks;
    for (const Service &s : std::as_const(m_services)) {
        auto *cb = new QCheckBox(QStringLiteral("%1  (%2)").arg(s.spec.name, s.unit));
        cb->setChecked(current.units.contains(s.unit));
        v->addWidget(cb);
        checks << qMakePair(cb, s.unit);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(T("Guardar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(T("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    Group g{Services::cleanGroupName(nameEdit->text()), {}};
    for (const auto &c : std::as_const(checks))
        if (c.first->isChecked())
            g.units << c.second;
    if (g.name.isEmpty() || g.units.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"), T("El grupo necesita un nombre y al menos un servicio."));
        return;
    }
    groups.erase(std::remove_if(groups.begin(), groups.end(),
                                [&](const Group &x) { return x.name == oldName || x.name == g.name; }), groups.end());
    groups << g;
    Services::saveGroups(groups);
    rebuildGroups();
    rebuildTrayMenu();
}

void MainWindow::prepareData(const Service &s)
{
    const QString text = s.spec.id == QLatin1String("mariadb")
        ? T("Esto crea las bases de datos internas de MariaDB (mariadb-install-db), como pide la guía de Arch.\n"
            "Si ya estaban creadas, no se toca nada.\n\nTe va a pedir la contraseña. ¿Continuar?")
        : T("Esto crea la carpeta de datos de PostgreSQL (initdb), como pide la guía de Arch.\n"
            "Si ya estaba creada, no se toca nada.\n\nTe va a pedir la contraseña. ¿Continuar?");
    if (QMessageBox::question(this, T("Preparar %1").arg(s.spec.name), text) != QMessageBox::Yes)
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString output;
    const QString r = DbTools::runPrepare(s.spec.id, &output);
    QApplication::restoreOverrideCursor();
    if (r == QLatin1String("LISTO")) {
        if (QMessageBox::question(this, QStringLiteral("ServiPanel"),
                                  T("Listo: %1 quedó preparado. ¿Iniciarlo ahora?").arg(s.spec.name)) == QMessageBox::Yes)
            request(s.unit, QStringLiteral("start"));
    } else if (r == QLatin1String("YA")) {
        QMessageBox::information(this, QStringLiteral("ServiPanel"),
            T("Los datos de %1 ya estaban preparados, así que no se tocó nada. El problema es otro: revisa el registro.").arg(s.spec.name));
    } else if (r == QLatin1String("DEBIAN")) {
        QMessageBox::information(this, QStringLiteral("ServiPanel"),
            T("En esta distribución el paquete ya prepara PostgreSQL solo. El problema es otro: revisa el registro."));
    } else if (r == QLatin1String("CANCELADO")) {
        m_status->setText(T("Se canceló: no se ingresó la contraseña."));
    } else {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"), T("No se pudo preparar %1:\n\n%2").arg(s.spec.name, output.right(1500)));
    }
    poll();
}

// ------------------------------------------------------------------ sin contraseña (polkit)

QStringList MainWindow::managedUnits() const
{
    QStringList units;
    for (const ServiceCard &c : m_cards)
        units << c.svc.unit;
    units.sort();
    return units;
}

void MainWindow::refreshNoPasswordNote()
{
    if (!m_nopassNote)
        return;
    const bool on = m_settings.value(QStringLiteral("nopass"), false).toBool();
    QStringList saved = m_settings.value(QStringLiteral("nopassUnits")).toStringList();
    saved.sort();
    const bool outdated = on && saved != managedUnits();
    if (!QFileInfo(QStringLiteral("/etc/polkit-1/rules.d")).isDir() || QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        m_nopassNote->setText(T("No disponible: este sistema no tiene polkit con reglas (pkexec y /etc/polkit-1/rules.d)."));
        m_settingSwitches.value(QStringLiteral("nopass"))->setEnabled(false);
    } else if (outdated) {
        m_nopassNote->setText(T("La lista de servicios cambió: actualiza la regla para incluir los nuevos."));
    } else {
        m_nopassNote->setText(on ? T("Activo para %1 servicio(s), solo en tu sesión. Activar el inicio al encender la PC sigue pidiendo contraseña.").arg(saved.size())
                                 : T("Te pide la contraseña una vez para instalar una regla de polkit limitada a tu usuario y a estos servicios."));
    }
    m_nopassUpdate->setVisible(outdated);
}

void MainWindow::setNoPassword(bool on)
{
    Switch *sw = m_settingSwitches.value(QStringLiteral("nopass"));
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    QString program;
    QStringList args;
    QTemporaryFile *tmp = nullptr;
    if (on) {
        const QStringList units = managedUnits();
        const QString rule = PolkitRule::generate(currentUser(), units);
        if (rule.isEmpty()) {
            sw->setOn(false);
            m_status->setText(units.isEmpty() ? T("No hay servicios para incluir en la regla.")
                                              : T("Tu nombre de usuario no es compatible con la regla de polkit."));
            return;
        }
        tmp = new QTemporaryFile(this);
        if (!tmp->open() || tmp->write(rule.toUtf8()) < 0 || !tmp->flush()) {
            sw->setOn(false);
            m_status->setText(T("No pude preparar la regla."));
            delete tmp;
            return;
        }
        program = QStandardPaths::findExecutable(QStringLiteral("install"));
        args = {program, QStringLiteral("-m"), QStringLiteral("644"), QStringLiteral("-o"), QStringLiteral("root"),
                QStringLiteral("-g"), QStringLiteral("root"), tmp->fileName(), QLatin1String(PolkitRule::path())};
    } else {
        program = QStandardPaths::findExecutable(QStringLiteral("rm"));
        args = {program, QStringLiteral("-f"), QLatin1String(PolkitRule::path())};
    }
    sw->setBusy(true);
    sw->setEnabled(false);
    auto *proc = new QProcess(this);
    auto finish = [=](bool ok, const QString &msg) {
        proc->deleteLater();
        if (tmp)
            tmp->deleteLater();
        sw->setBusy(false);
        sw->setEnabled(true);
        if (ok) {
            m_settings.setValue(QStringLiteral("nopass"), on);
            m_settings.setValue(QStringLiteral("nopassUnits"), on ? managedUnits() : QStringList());
        } else {
            sw->setOn(m_settings.value(QStringLiteral("nopass"), false).toBool());
        }
        m_status->setText(msg);
        refreshNoPasswordNote();
    };
    connect(proc, &QProcess::errorOccurred, this, [=](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(false, T("No pude ejecutar pkexec."));
    });
    connect(proc, &QProcess::finished, this, [=](int code, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && code == 0)
            finish(true, on ? T("Listo: ya puedes iniciar y detener estos servicios sin contraseña.")
                            : T("Listo: se quitó la regla; vuelve a pedir contraseña."));
        else if (code == 126 || code == 127)
            finish(false, T("Se canceló: no se ingresó la contraseña."));
        else
            finish(false, T("No se pudo cambiar la regla de polkit (código %1).").arg(code));
    });
    proc->start(pkexec, args);
}

// ------------------------------------------------------------------ inicio con la sesión

void MainWindow::setAutostart(bool on)
{
    const QString file = autostartFile();
    if (!on) {
        QFile::remove(file);
        m_status->setText(T("ServiPanel ya no se abrirá al iniciar sesión."));
        return;
    }
    QDir().mkpath(QFileInfo(file).path());
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_settingSwitches.value(QStringLiteral("autostart"))->setOn(false);
        m_status->setText(T("No pude crear %1.").arg(file));
        return;
    }
    // Ruta completa del programa: funciona aunque ~/.local/bin no esté en el PATH de la sesión
    const QString exe = QApplication::applicationFilePath();
    f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=ServiPanel\nComment=%1\nExec=\"%2\" --tray\n"
                           "Icon=servipanel\nTerminal=false\nX-GNOME-Autostart-enabled=true\n")
                .arg(T("Servicios de desarrollo de tu PC"), exe).toUtf8());
    m_status->setText(T("Listo: ServiPanel se abrirá junto al reloj al iniciar sesión."));
}

// ------------------------------------------------------------------ bandeja

void MainWindow::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(Icons::tray(m_settings.value(QStringLiteral("trayIcon"), QStringLiteral("mono")).toString()), this);
    m_tray->setToolTip(QStringLiteral("ServiPanel"));
    m_trayMenu = new QMenu(this);
    connect(m_trayMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildTrayMenu);
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger) {
            if (isVisible() && !isMinimized())
                hide();
            else
                showWindow();
        }
    });
    m_tray->show();
}

void MainWindow::rebuildTrayMenu()
{
    if (!m_trayMenu)
        return;
    m_trayMenu->clear();
    m_trayMenu->addSection(T("Servicios"));
    for (const ServiceCard &c : std::as_const(m_cards)) {
        const ServiceState st = m_states.value(c.svc.unit);
        QAction *a = m_trayMenu->addAction(c.svc.spec.name);
        a->setCheckable(true);
        a->setChecked(st.running() || st.active == QLatin1String("activating"));
        a->setEnabled(!st.busy() && !m_pending.contains(c.svc.unit));
        const QString unit = c.svc.unit;
        connect(a, &QAction::triggered, this, [this, unit](bool on) {
            request(unit, on ? QStringLiteral("start") : QStringLiteral("stop"));
        });
    }
    if (m_cards.isEmpty())
        m_trayMenu->addAction(T("(sin servicios)"))->setEnabled(false);
    const QList<Container> containers = m_docker->containers();
    if (!containers.isEmpty()) {
        m_trayMenu->addSection(T("Contenedores"));
        int n = 0;
        for (const Container &c : containers) {
            if (++n > 15)
                break;
            QAction *a = m_trayMenu->addAction(c.name);
            a->setCheckable(true);
            a->setChecked(c.running());
            a->setEnabled(!m_cpending.contains(c.id));
            const QString id = c.id;
            connect(a, &QAction::triggered, this, [this, id](bool on) {
                containerAction(id, on ? QStringLiteral("start") : QStringLiteral("stop"));
            });
        }
    }
    const QList<Group> groups = Services::groups();
    if (!groups.isEmpty()) {
        m_trayMenu->addSection(T("Grupos"));
        for (const Group &g : groups) {
            const QString name = g.name;
            connect(m_trayMenu->addAction(T("▶ Iniciar %1").arg(name)), &QAction::triggered, this, [this, name] { startGroup(name, true); });
            connect(m_trayMenu->addAction(T("■ Detener %1").arg(name)), &QAction::triggered, this, [this, name] { startGroup(name, false); });
        }
    }
    m_trayMenu->addSeparator();
    connect(m_trayMenu->addAction(T("Abrir ServiPanel")), &QAction::triggered, this, &MainWindow::showWindow);
    connect(m_trayMenu->addAction(T("Salir")), &QAction::triggered, this, &MainWindow::quitApp);
}

void MainWindow::notify(const QString &title, const QString &text)
{
    m_lastNotice = title;
    if (m_tray && m_tray->isVisible())
        m_tray->showMessage(title, text, Icons::app(), 5000);
}

void MainWindow::showWindow()
{
    show();
    setWindowState(windowState() & ~Qt::WindowMinimized);
    raise();
    activateWindow();
    poll();
}

void MainWindow::closeEvent(QCloseEvent *ev)
{
    bool anyRunning = false;
    for (const ServiceState &st : std::as_const(m_states))
        anyRunning |= st.running();
    if (!m_quitting && m_tray && anyRunning && m_settings.value(QStringLiteral("tray"), true).toBool()) {
        ev->ignore();
        hide();
        if (!m_toldTray) {
            notify(T("ServiPanel sigue junto al reloj"), T("Desde ahí puedes iniciar y detener los servicios."));
            m_toldTray = true;
        }
        return;
    }
    quitApp();
    ev->accept();
}

void MainWindow::quitApp()
{
    m_quitting = true;
    if (m_tray)
        m_tray->hide();
    QApplication::quit();
}

// ------------------------------------------------------------------ contenedores

static QString containerStateText(const Container &c, QColor *color, bool dark)
{
    if (c.running() && c.state == QLatin1String("restarting")) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return T("Reiniciándose");
    }
    if (c.running()) {
        *color = dark ? QColor(0x2f, 0xd2, 0x7a) : QColor(0x1f, 0x9d, 0x5c);
        return T("Activo");
    }
    if (c.paused()) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return T("En pausa");
    }
    if (c.failedExit() || c.state == QLatin1String("dead")) {
        *color = dark ? QColor(0xff, 0x6b, 0x6b) : QColor(0xd6, 0x45, 0x45);
        return c.failedExit() ? T("Se detuvo con error (código %1)").arg(c.exitCode) : T("Falló");
    }
    *color = QColor(0x8b, 0x93, 0xa0);
    return c.state == QLatin1String("created") ? T("Creado, sin iniciar") : T("Detenido");
}

// Puerto para abrir en el navegador: solo si publica uno que suele ser web (no el de una base de datos)
static QUrl containerUrl(const Container &c)
{
    static const QList<int> web = {80, 443, 8080, 8443, 8000, 8008, 3000, 4000, 4200, 5000, 5173, 8081, 8888, 9000};
    const PortMap *pick = nullptr;
    for (const PortMap &p : c.ports)
        if (p.publicPort > 0 && p.type != QLatin1String("udp") && web.contains(p.privatePort)
            && (!pick || web.indexOf(p.privatePort) < web.indexOf(pick->privatePort)))
            pick = &p;
    if (!pick)
        return {};
    const bool tls = pick->privatePort == 443 || pick->privatePort == 8443;
    return QUrl(QStringLiteral("%1://localhost:%2").arg(tls ? QStringLiteral("https") : QStringLiteral("http")).arg(pick->publicPort));
}

void MainWindow::rebuildContainers()
{
    while (QLayoutItem *it = m_containerList->takeAt(0)) {
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    m_rows.clear();
    const bool showStopped = m_showStopped->isChecked();
    const QString cli = m_docker->socketPath().contains(QLatin1String("podman")) ? QStringLiteral("podman") : QStringLiteral("docker");
    for (const Container &c : m_docker->containers()) {
        if (!showStopped && !c.running() && !c.paused() && !m_cpending.contains(c.id))
            continue;
        ContainerRow r;
        r.id = c.id;
        auto *f = new QFrame;
        f->setObjectName(QStringLiteral("crow"));
        r.frame = f;
        auto *v = new QVBoxLayout(f);
        v->setContentsMargins(12, 6, 12, 6);
        v->setSpacing(2);
        auto *top = new QHBoxLayout;
        top->setSpacing(8);
        r.dot = new QLabel;
        top->addWidget(r.dot);
        r.title = new QLabel;
        r.title->setTextFormat(Qt::RichText);
        top->addWidget(r.title, 1);
        r.ports = label(QString(), "dim");
        top->addWidget(r.ports);
        top->addSpacing(6);
        r.sw = new Switch(T("Iniciar o detener el contenedor %1").arg(c.name));
        top->addWidget(r.sw);
        v->addLayout(top);
        auto *bottom = new QHBoxLayout;
        r.state = new QLabel;
        bottom->addWidget(r.state, 1);
        r.restart = smallButton(T("Reiniciar"), T("Reiniciar el contenedor %1").arg(c.name));
        r.logs = smallButton(T("Registro"), T("Ver el registro del contenedor %1").arg(c.name));
        r.web = smallButton(T("Navegador"), T("Abrir el contenedor %1 en el navegador").arg(c.name));
        auto *more = new QToolButton;
        more->setObjectName(QStringLiteral("small"));
        more->setText(T("Más"));
        more->setAccessibleName(T("Más opciones del contenedor %1").arg(c.name));
        more->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(more);
        const QString name = c.name, id = c.id;
        connect(menu->addAction(T("Abrir una terminal dentro (%1 exec)").arg(cli)), &QAction::triggered, this, [this, cli, name] {
            const QString cmd = QStringLiteral("%1 exec -it %2 sh -c 'command -v bash >/dev/null && exec bash || exec sh'").arg(cli, name);
            if (DbTools::openTerminal(cmd, name).isEmpty())
                m_status->setText(T("No encontré una terminal. Ejecuta a mano: %1").arg(cmd));
        });
        connect(menu->addAction(T("Copiar el nombre (%1)").arg(name)), &QAction::triggered, this,
                [name] { QGuiApplication::clipboard()->setText(name); });
        connect(menu->addAction(T("Copiar el ID")), &QAction::triggered, this, [id] { QGuiApplication::clipboard()->setText(id); });
        more->setMenu(menu);
        for (QWidget *w : {static_cast<QWidget *>(r.restart), static_cast<QWidget *>(r.logs), static_cast<QWidget *>(r.web),
                           static_cast<QWidget *>(more)})
            bottom->addWidget(w);
        v->addLayout(bottom);
        r.reason = label(QString(), "dim");
        r.reason->setTextFormat(Qt::PlainText);
        r.reason->setWordWrap(true);
        r.reason->hide();
        v->addWidget(r.reason);

        connect(r.sw, &Switch::changed, this, [this, id](bool on) { containerAction(id, on ? QStringLiteral("start") : QStringLiteral("stop")); });
        connect(r.restart, &QPushButton::clicked, this, [this, id] { containerAction(id, QStringLiteral("restart")); });
        connect(r.logs, &QPushButton::clicked, this, [this, id, name] { (new LogDialog(name, m_docker, id, this))->show(); });
        connect(r.web, &QPushButton::clicked, this, [this, id] {
            for (const Container &x : m_docker->containers())
                if (x.id == id)
                    QDesktopServices::openUrl(containerUrl(x));
        });
        m_containerList->addWidget(f);
        m_rows << r;
    }
}

void MainWindow::updateContainers()
{
    if (!m_containersBox)
        return;
    bool dockerInstalled = false;
    for (const ServiceCard &c : std::as_const(m_cards))
        dockerInstalled |= c.svc.spec.id == QLatin1String("docker");
    const Docker::Status status = m_docker->status();
    const QList<Container> list = m_docker->containers();
    const bool desktop = m_docker->engineName() == QLatin1String("Docker Desktop");
    m_containersBox->setVisible(dockerInstalled || desktop || status == Docker::Status::Ok || m_docker->demo()
                                || status == Docker::Status::NoPermission);
    // De qué Docker son (el mismo que usa el comando docker en la terminal)
    m_containersTitle->setText(m_docker->engineName() == QLatin1String("Docker") ? T("Contenedores")
                                                                                   : T("Contenedores · %1").arg(m_docker->engineName()));
    m_containersTitle->setToolTip(m_docker->socketPath());
    int stopped = 0;
    QStringList ids;
    for (const Container &c : list) {
        const bool visible = m_showStopped->isChecked() || c.running() || c.paused() || m_cpending.contains(c.id);
        if (!c.running() && !c.paused())
            ++stopped;
        if (visible)
            ids << c.id;
    }
    m_showStopped->setText(stopped ? T("Mostrar los detenidos (%1)").arg(stopped) : T("Mostrar los detenidos"));
    if (status != Docker::Status::Ok && status != Docker::Status::Unknown)
        m_containersNote->setText(m_docker->statusText());
    else if (list.isEmpty())
        m_containersNote->setText(T("No hay contenedores. Créalos con docker run o docker compose up y aparecen aquí."));
    else if (ids.isEmpty())
        m_containersNote->setText(T("Todos los contenedores están detenidos."));
    else
        m_containersNote->clear();
    m_containersNote->setVisible(!m_containersNote->text().isEmpty());
    if (ids != m_rowIds) {
        m_rowIds = ids;
        rebuildContainers();
    }

    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    const bool warn = m_settings.value(QStringLiteral("notify"), true).toBool();
    for (const Container &c : list) {
        // Aviso si un contenedor que funcionaba se detuvo solo
        const bool was = m_cwasRunning.value(c.id, c.running());
        if (was && !c.running() && !m_cpending.contains(c.id)) {
            if (!m_cexpectStop.remove(c.id) && warn)      // si lo detuviste tú, no se avisa
                notify(T("El contenedor %1 se detuvo").arg(c.name), c.failedExit() ? T("Código de salida %1: revisa su registro.").arg(c.exitCode) : QString());
        }
        if (c.running() && !m_cpending.contains(c.id))
            m_cexpectStop.remove(c.id);
        m_cwasRunning.insert(c.id, c.running());
        if (c.failedExit() && !m_cfailures.contains(c.id + c.status.section(QLatin1Char(' '), 0, 1)))
            fetchContainerFailure(c);
    }
    for (ContainerRow &r : m_rows) {
        const Container *c = nullptr;
        for (const Container &x : list)
            if (x.id == r.id)
                c = &x;
        if (!c)
            continue;
        QColor color;
        QString text = containerStateText(*c, &color, dark);
        const QString pverb = m_cpending.value(c->id);
        if (!pverb.isEmpty()) {
            text = pverb == QLatin1String("stop") ? T("Deteniendo…") : pverb == QLatin1String("restart") ? T("Reiniciando…") : T("Iniciando…");
            color = QColor(0xf0, 0xb4, 0x29);
        }
        r.dot->setPixmap(Icons::dot(color, 10));
        QString info = c->image.toHtmlEscaped();
        if (!c->project.isEmpty())
            info += QStringLiteral(" · ") + T("proyecto %1").arg(c->project).toHtmlEscaped();
        r.title->setText(QStringLiteral("<b>%1</b> <span style='color:palette(placeholder-text)'>%2</span>").arg(c->name.toHtmlEscaped(), info));
        r.state->setText(QStringLiteral("<span style='color:%1'>%2</span>").arg(color.name(), text.toHtmlEscaped()));
        r.state->setAccessibleName(QStringLiteral("%1: %2").arg(c->name, text));
        QStringList p;
        for (const PortMap &pm : c->ports)
            if (pm.publicPort > 0)
                p << QStringLiteral("%1→%2").arg(pm.publicPort).arg(pm.privatePort) + (pm.type == QLatin1String("udp") ? QStringLiteral("/udp") : QString());
        r.ports->setText(p.isEmpty() ? QString() : T("Puertos %1").arg(p.join(QStringLiteral(", "))));
        r.ports->setToolTip(T("Puerto de tu PC → puerto dentro del contenedor"));
        const bool on = pverb.isEmpty() ? (c->running() || c->paused()) : pverb != QLatin1String("stop");
        r.sw->setOn(on);
        r.sw->setBusy(!pverb.isEmpty() || c->state == QLatin1String("restarting"));
        r.restart->setEnabled(c->running() && pverb.isEmpty());
        r.web->setVisible(!containerUrl(*c).isEmpty());
        r.web->setEnabled(c->running());
        const QString why = m_cfailures.value(c->id + c->status.section(QLatin1Char(' '), 0, 1));
        r.reason->setText(T("Motivo: %1").arg(why));
        r.reason->setToolTip(why);
        r.reason->setVisible(c->failedExit() && pverb.isEmpty() && !why.isEmpty());
    }
}

void MainWindow::fetchContainerFailure(const Container &c)
{
    const QString key = c.id + c.status.section(QLatin1Char(' '), 0, 1);
    m_cfailures.insert(key, QString());
    QPointer<MainWindow> self(this);
    m_docker->logs(c.id, 30, 0, [self, key](const QList<LogLine> &lines, const QString &) {
        MainWindow *w = self.data();
        if (!w)
            return;
        // Lo último que escribió en stderr; si no escribió nada ahí, su última línea
        QString why;
        for (const LogLine &l : lines)
            if (!l.text.trimmed().isEmpty() && (l.source == QLatin1String("stderr") || why.isEmpty()))
                why = l.text.simplified();
        for (auto it = lines.crbegin(); it != lines.crend(); ++it)
            if (it->source == QLatin1String("stderr") && !it->text.trimmed().isEmpty()) {
                why = it->text.simplified();
                break;
            }
        w->m_cfailures.insert(key, why.left(400));
        w->updateContainers();
    });
}

void MainWindow::containerAction(const QString &id, const QString &verb)
{
    m_cpending.insert(id, verb);
    if (verb == QLatin1String("stop"))
        m_cexpectStop.insert(id);
    m_status->clear();
    m_docker->act(id, verb);
    updateContainers();
}

Switch *MainWindow::containerSwitch(const QString &name) const
{
    for (const ContainerRow &r : m_rows)
        for (const Container &c : m_docker->containers())
            if (c.id == r.id && c.name == name)
                return r.sw;
    return nullptr;
}

QString MainWindow::containerState(const QString &name) const
{
    for (const ContainerRow &r : m_rows)
        for (const Container &c : m_docker->containers())
            if (c.id == r.id && c.name == name)
                return r.state->accessibleName();
    return {};
}

QString MainWindow::failureText(const QString &unit) const { return m_failures.value(unit); }

QList<QPair<QString, int>> MainWindow::portSuggestions() const
{
    QList<QPair<QString, int>> out;
    for (const ServiceCard &c : m_cards)
        if (c.svc.spec.id != QLatin1String("sitios"))
            for (int p : c.svc.spec.ports)
                if (p != 443)
                    out << qMakePair(c.svc.spec.name, p);
    for (const Container &c : m_docker->containers())
        for (int p : c.publishedPorts())
            out << qMakePair(T("contenedor %1").arg(c.name), p);
    return out;
}

SitesDialog *MainWindow::sitesDialog()
{
    if (!m_sites) {
        m_sites = new SitesDialog(m_backend, portSuggestions(), this);
        m_sites->setStyleSheet(QLatin1String(QSS));
        connect(m_sites, &SitesDialog::changed, this, [this] {
            rebuild();                       // aparece (o desaparece) la tarjeta «Sitios locales»
            if (m_settings.value(QStringLiteral("nopass"), false).toBool())
                refreshNoPasswordNote();
        });
    }
    return m_sites;
}
