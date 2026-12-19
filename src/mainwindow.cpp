#include "mainwindow.h"
#include "dbtools.h"
#include "i18n.h"
#include "icons.h"
#include "logdialog.h"
#include "polkitrule.h"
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
        updateCard(c, st, m_listening);
    }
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
