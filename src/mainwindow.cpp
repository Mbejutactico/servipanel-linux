#include "mainwindow.h"
#include "icons.h"
#include "logdialog.h"
#include "polkitrule.h"
#include "switch.h"
#include "sysinfo.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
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
QLabel#name { font-weight: bold; font-size: 14px; }
QLabel#dim { color: palette(placeholder-text); }
QLabel#statval { font-weight: bold; }
QPushButton#small { padding: 3px 10px; }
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
    titles->addWidget(label(QStringLiteral("Servicios de desarrollo de tu PC"), "dim"));
    head->addLayout(titles, 1);
    auto *add = new QPushButton(QStringLiteral("＋ Agregar servicio"));
    add->setAccessibleName(QStringLiteral("Agregar un servicio que no está en la lista"));
    add->setToolTip(QStringLiteral("Agregar cualquier servicio de systemd (por ejemplo, tu propia API)"));
    connect(add, &QPushButton::clicked, this, &MainWindow::addService);
    head->addWidget(add);
    v->addLayout(head);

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

    // Ajustes
    auto *opts = new QFrame;
    opts->setObjectName(QStringLiteral("card"));
    auto *o = new QVBoxLayout(opts);
    o->setContentsMargins(14, 8, 14, 8);
    auto addSetting = [&](const QString &key, const QString &text, bool def) {
        auto *r = new QHBoxLayout;
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        auto *sw = new Switch(text);
        l->setBuddy(sw);
        sw->setOn(m_settings.value(key, def).toBool());
        r->addWidget(l, 1);
        r->addWidget(sw);
        o->addLayout(r);
        m_settingSwitches.insert(key, sw);
        return sw;
    };
    Switch *nopass = addSetting(QStringLiteral("nopass"), QStringLiteral("Iniciar y detener sin pedir contraseña"), false);
    connect(nopass, &Switch::changed, this, &MainWindow::setNoPassword);
    auto *noteRow = new QHBoxLayout;
    m_nopassNote = label(QString(), "dim");
    m_nopassNote->setWordWrap(true);
    noteRow->addWidget(m_nopassNote, 1);
    m_nopassUpdate = new QPushButton(QStringLiteral("Actualizar"));
    m_nopassUpdate->setObjectName(QStringLiteral("small"));
    m_nopassUpdate->setAccessibleName(QStringLiteral("Actualizar la lista de servicios que no piden contraseña"));
    connect(m_nopassUpdate, &QPushButton::clicked, this, [this] { setNoPassword(true); });
    noteRow->addWidget(m_nopassUpdate);
    o->addLayout(noteRow);
    Switch *tray = addSetting(QStringLiteral("tray"), QStringLiteral("Al cerrar, seguir junto al reloj si hay servicios activos"), true);
    connect(tray, &Switch::changed, this, [this](bool on) { m_settings.setValue(QStringLiteral("tray"), on); });
    Switch *warn = addSetting(QStringLiteral("notify"), QStringLiteral("Avisarme si un servicio se detiene solo"), true);
    connect(warn, &Switch::changed, this, [this](bool on) { m_settings.setValue(QStringLiteral("notify"), on); });
    auto *iconRow = new QHBoxLayout;
    auto *iconLbl = new QLabel(QStringLiteral("Ícono junto al reloj:"));
    m_trayKind = new QComboBox;
    m_trayKind->addItem(QStringLiteral("Monocromo (según el panel)"), QStringLiteral("mono"));
    m_trayKind->addItem(QStringLiteral("Monocromo claro (panel oscuro)"), QStringLiteral("mono-light"));
    m_trayKind->addItem(QStringLiteral("Monocromo oscuro (panel claro)"), QStringLiteral("mono-dark"));
    m_trayKind->addItem(QStringLiteral("A color"), QStringLiteral("color"));
    m_trayKind->setCurrentIndex(qMax(0, m_trayKind->findData(m_settings.value(QStringLiteral("trayIcon"), QStringLiteral("mono")))));
    iconLbl->setBuddy(m_trayKind);
    connect(m_trayKind, &QComboBox::currentIndexChanged, this, [this] {
        m_settings.setValue(QStringLiteral("trayIcon"), m_trayKind->currentData());
        if (m_tray)
            m_tray->setIcon(Icons::tray(m_trayKind->currentData().toString()));
    });
    iconRow->addWidget(iconLbl);
    iconRow->addWidget(m_trayKind, 1);
    o->addLayout(iconRow);
    v->addWidget(opts);

    m_status = label(QString(), "dim");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);

    setCentralWidget(root);
    resize(660, 780);
    setMinimumWidth(560);

    QString why;
    if (!m_backend->available(&why))
        m_status->setText(why);
    setupTray();
    rebuild();
    refreshNoPasswordNote();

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
    const QList<Service> services = Services::resolve(m_backend, &missing);
    for (const Service &s : services)
        buildCard(s);
    if (services.isEmpty()) {
        auto *empty = label(QStringLiteral("No encontré servicios de desarrollo instalados.\n"
                                           "Instala alguno con tu gestor de paquetes (por ejemplo: sudo pacman -S mariadb) "
                                           "o agrega tu propio servicio con «＋ Agregar servicio»."), "dim");
        empty->setWordWrap(true);
        m_list->addWidget(empty);
    }
    m_missing = label(missing.isEmpty() ? QString()
                                        : QStringLiteral("No instalados: %1").arg(missing.join(QStringLiteral(", "))), "dim");
    m_missing->setWordWrap(true);
    m_list->addWidget(m_missing);
    m_list->addStretch(1);
    poll();
    rebuildTrayMenu();
    refreshNoPasswordNote();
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
    c.sw = new Switch(QStringLiteral("Iniciar o detener %1").arg(s.spec.name));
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
    c.ports = stat(0, s.spec.ports.size() > 1 ? QStringLiteral("Puertos") : QStringLiteral("Puerto"));
    c.memory = stat(1, QStringLiteral("Memoria"));
    c.cpu = stat(2, QStringLiteral("CPU"));
    c.uptime = stat(3, QStringLiteral("Encendido"));
    grid->setColumnStretch(4, 1);
    v->addLayout(grid);

    auto *tools = new QHBoxLayout;
    c.restart = new QPushButton(QStringLiteral("Reiniciar"));
    c.restart->setObjectName(QStringLiteral("small"));
    c.restart->setAccessibleName(QStringLiteral("Reiniciar %1").arg(s.spec.name));
    tools->addWidget(c.restart);
    auto *logs = new QPushButton(QStringLiteral("Registro"));
    logs->setObjectName(QStringLiteral("small"));
    logs->setAccessibleName(QStringLiteral("Ver el registro de %1").arg(s.spec.name));
    tools->addWidget(logs);
    if (!s.spec.webScheme.isEmpty() && !s.spec.ports.isEmpty()) {
        c.web = new QPushButton(QStringLiteral("Navegador"));
        c.web->setObjectName(QStringLiteral("small"));
        c.web->setAccessibleName(QStringLiteral("Abrir %1 en el navegador").arg(s.spec.name));
        const QUrl url(QStringLiteral("%1://localhost:%2").arg(s.spec.webScheme).arg(s.spec.ports.first()));
        connect(c.web, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(url); });
        tools->addWidget(c.web);
    }
    for (const QString &dir : s.spec.configDirs) {
        if (QFileInfo(dir).isDir()) {
            auto *cfg = new QPushButton(QStringLiteral("Configuración"));
            cfg->setObjectName(QStringLiteral("small"));
            cfg->setAccessibleName(QStringLiteral("Abrir la carpeta de configuración de %1").arg(s.spec.name));
            cfg->setToolTip(dir);
            connect(cfg, &QPushButton::clicked, this, [dir] { QDesktopServices::openUrl(QUrl::fromLocalFile(dir)); });
            tools->addWidget(cfg);
            break;
        }
    }
    if (s.spec.id.startsWith(QLatin1String("custom:"))) {
        auto *rm = new QToolButton;
        rm->setText(QStringLiteral("Quitar"));
        rm->setAccessibleName(QStringLiteral("Quitar %1 de la lista").arg(s.spec.name));
        rm->setToolTip(QStringLiteral("Quitar de la lista (no desinstala nada)"));
        connect(rm, &QToolButton::clicked, this, [this, s] { removeService(s); });
        tools->addWidget(rm);
    }
    tools->addStretch(1);
    c.boot = new QCheckBox(QStringLiteral("Iniciar al encender la PC"));
    c.boot->setAccessibleName(QStringLiteral("Iniciar %1 al encender la PC").arg(s.spec.name));
    tools->addWidget(c.boot);
    v->addLayout(tools);

    const QString unit = s.unit;
    connect(c.sw, &Switch::changed, this, [this, unit](bool on) {
        for (const ServiceCard &card : std::as_const(m_cards))
            if (card.svc.unit == unit)
                request(card, on ? QStringLiteral("start") : QStringLiteral("stop"));
    });
    connect(c.restart, &QPushButton::clicked, this, [this, unit] {
        for (const ServiceCard &card : std::as_const(m_cards))
            if (card.svc.unit == unit)
                request(card, QStringLiteral("restart"));
    });
    connect(c.boot, &QCheckBox::clicked, this, [this, unit](bool on) {
        for (const ServiceCard &card : std::as_const(m_cards))
            if (card.svc.unit == unit)
                request(card, on ? QStringLiteral("enable") : QStringLiteral("disable"));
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
        return QStringLiteral("Falló");
    }
    if (st.active == QLatin1String("activating")) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return QStringLiteral("Iniciando…");
    }
    if (st.active == QLatin1String("deactivating")) {
        *color = QColor(0xf0, 0xb4, 0x29);
        return QStringLiteral("Deteniendo…");
    }
    if (st.running()) {
        *color = dark ? QColor(0x2f, 0xd2, 0x7a) : QColor(0x1f, 0x9d, 0x5c);
        return QStringLiteral("Activo");
    }
    *color = QColor(0x8b, 0x93, 0xa0);
    return QStringLiteral("Detenido");
}

void MainWindow::updateCard(ServiceCard &c, const ServiceState &st, const QSet<int> &listening)
{
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    QColor color;
    QString text = stateLabel(st, &color, dark);
    const bool pending = m_pending.contains(c.svc.unit);
    if (pending && !st.busy()) {
        const QString verb = m_pending.value(c.svc.unit).first;
        if (verb == QLatin1String("start") || verb == QLatin1String("restart"))
            text = QStringLiteral("Iniciando…");
        else if (verb == QLatin1String("stop"))
            text = QStringLiteral("Deteniendo…");
        if (verb != QLatin1String("enable") && verb != QLatin1String("disable"))
            color = QColor(0xf0, 0xb4, 0x29);
    }
    if (st.failed() && !st.result.isEmpty() && st.result != QLatin1String("success"))
        text += QStringLiteral(" (%1) — mira el registro").arg(st.result);
    c.dot->setPixmap(Icons::dot(color, 12));
    c.state->setText(QStringLiteral("<span style='color:%1'>%2</span> · %3").arg(color.name(), text.toHtmlEscaped(), c.svc.unit));
    c.state->setAccessibleName(QStringLiteral("%1: %2").arg(c.svc.spec.name, text));

    // Mientras se cumple un pedido, el interruptor muestra lo que pidió la persona (no salta de vuelta)
    bool on = st.running() || st.active == QLatin1String("activating");
    if (pending) {
        const QString verb = m_pending.value(c.svc.unit).first;
        if (verb == QLatin1String("start") || verb == QLatin1String("restart"))
            on = true;
        else if (verb == QLatin1String("stop"))
            on = false;
    }
    c.sw->setOn(on);
    c.sw->setBusy(st.busy() || (pending && m_pending.value(c.svc.unit).first != QLatin1String("enable")
                                && m_pending.value(c.svc.unit).first != QLatin1String("disable")));
    c.restart->setEnabled(st.running() && !st.busy() && !pending);
    c.boot->blockSignals(true);
    // Algunos sistemas actualizan el estado de inicio recién tras recargar systemd: se respeta lo pedido
    if (m_bootWanted.contains(c.svc.unit) && (m_bootWanted.value(c.svc.unit).first == st.enabled()
                                              || m_clock.elapsed() - m_bootWanted.value(c.svc.unit).second > 60000))
        m_bootWanted.remove(c.svc.unit);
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
    c.ports->setToolTip(p.isEmpty() ? QString()
                        : anyUp ? QStringLiteral("✓ = está recibiendo conexiones")
                                : QStringLiteral("Ningún puerto responde todavía"));
    if (c.web)
        c.web->setEnabled(st.running() && anyUp);

    if (st.running()) {
        quint64 mem = st.memory ? st.memory : SysInfo::processRss(st.mainPid);
        c.memory->setText(mem ? SysInfo::humanBytes(mem) : QStringLiteral("—"));
        const qint64 now = m_clock.elapsed();
        QString cpu = QStringLiteral("…");
        if (st.cpuNsec == std::numeric_limits<quint64>::max()) {
            cpu = QStringLiteral("—");
        } else {
            const auto prev = m_cpuPrev.value(c.svc.unit, {0, -1});
            if (prev.second >= 0 && now > prev.second)
                cpu = QStringLiteral("%1 %").arg(QLocale(QLocale::Spanish).toString(
                    SysInfo::cpuPercent(prev.first, st.cpuNsec, (now - prev.second) / 1000.0, QThread::idealThreadCount()), 'f', 1));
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
    m_listening = SysInfo::listeningPorts();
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
                notify(QStringLiteral("%1 no pudo iniciar").arg(c.svc.spec.name), QStringLiteral("Revisa el registro para ver el error."));
            } else if ((startLike && st.running() && settled) || (verb == QLatin1String("stop") && !st.running() && settled)
                       || verb == QLatin1String("enable") || verb == QLatin1String("disable") || now - since > 90000) {
                m_pending.remove(unit);
            }
        } else if (old.exists && old.running() && !st.running() && !st.busy()
                   && m_settings.value(QStringLiteral("notify"), true).toBool()) {
            notify(QStringLiteral("%1 se detuvo").arg(c.svc.spec.name),
                   st.failed() ? QStringLiteral("Falló: revisa el registro.") : QString());
        }
        m_states.insert(unit, st);
        updateCard(c, st, m_listening);
    }
}

void MainWindow::request(const ServiceCard &c, const QString &verb)
{
    m_pending.insert(c.svc.unit, {verb, m_clock.elapsed()});
    m_status->clear();
    m_backend->act(c.svc.unit, verb);
    poll();
}

void MainWindow::onActionFinished(const QString &unit, const QString &verb, bool ok, const QString &error)
{
    if (ok && (verb == QLatin1String("enable") || verb == QLatin1String("disable")))
        m_bootWanted.insert(unit, {verb == QLatin1String("enable"), m_clock.elapsed()});
    if (!ok) {
        m_pending.remove(unit);
        QString name = unit;
        for (const ServiceCard &c : std::as_const(m_cards))
            if (c.svc.unit == unit)
                name = c.svc.spec.name;
        static const QHash<QString, QString> what = {{"start", "iniciar"}, {"stop", "detener"}, {"restart", "reiniciar"},
                                                     {"enable", "activar el inicio automático de"},
                                                     {"disable", "desactivar el inicio automático de"}};
        m_status->setText(QStringLiteral("No se pudo %1 %2: %3").arg(what.value(verb), name, error));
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
    for (const ServiceCard &c : m_cards)
        if (c.svc.unit == unit)
            return c.sw;
    return nullptr;
}

// ------------------------------------------------------------------ agregar / quitar

void MainWindow::addService()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Agregar servicio"),
        QStringLiteral("Nombre del servicio de systemd (por ejemplo: mi-api o mi-api.service):"),
        QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    const QString unit = Catalog::normalizeUnit(name);
    if (unit.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"), QStringLiteral("«%1» no es un nombre de servicio válido.").arg(name));
        return;
    }
    if (!m_backend->query(unit).exists) {
        QMessageBox::warning(this, QStringLiteral("ServiPanel"),
                             QStringLiteral("No encontré el servicio %1 en el sistema. Comprueba el nombre con:\n"
                                            "systemctl list-unit-files --type=service").arg(unit));
        return;
    }
    const QString portsText = QInputDialog::getText(this, QStringLiteral("Agregar servicio"),
        QStringLiteral("Puertos que usa %1, separados por coma (opcional, para saber si responde):").arg(unit),
        QLineEdit::Normal, QString(), &ok);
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
        m_nopassNote->setText(QStringLiteral("No disponible: este sistema no tiene polkit con reglas (pkexec y /etc/polkit-1/rules.d)."));
        m_settingSwitches.value(QStringLiteral("nopass"))->setEnabled(false);
    } else if (outdated) {
        m_nopassNote->setText(QStringLiteral("La lista de servicios cambió: actualiza la regla para incluir los nuevos."));
    } else {
        m_nopassNote->setText(on ? QStringLiteral("Activo para %1 servicio(s), solo en tu sesión. Activar el inicio al encender la PC sigue pidiendo contraseña.").arg(saved.size())
                                 : QStringLiteral("Te pide la contraseña una vez para instalar una regla de polkit limitada a tu usuario y a estos servicios."));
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
            m_status->setText(units.isEmpty() ? QStringLiteral("No hay servicios para incluir en la regla.")
                                              : QStringLiteral("Tu nombre de usuario no es compatible con la regla de polkit."));
            return;
        }
        tmp = new QTemporaryFile(this);
        if (!tmp->open() || tmp->write(rule.toUtf8()) < 0 || !tmp->flush()) {
            sw->setOn(false);
            m_status->setText(QStringLiteral("No pude preparar la regla."));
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
    connect(proc, &QProcess::errorOccurred, this, [=](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        proc->deleteLater();
        if (tmp)
            tmp->deleteLater();
        sw->setBusy(false);
        sw->setEnabled(true);
        sw->setOn(m_settings.value(QStringLiteral("nopass"), false).toBool());
        m_status->setText(QStringLiteral("No pude ejecutar pkexec."));
    });
    connect(proc, &QProcess::finished, this, [=](int code, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (tmp)
            tmp->deleteLater();
        sw->setBusy(false);
        sw->setEnabled(true);
        const bool ok = status == QProcess::NormalExit && code == 0;
        if (ok) {
            m_settings.setValue(QStringLiteral("nopass"), on);
            m_settings.setValue(QStringLiteral("nopassUnits"), on ? managedUnits() : QStringList());
            m_status->setText(on ? QStringLiteral("Listo: ya puedes iniciar y detener estos servicios sin contraseña.")
                                 : QStringLiteral("Listo: se quitó la regla; vuelve a pedir contraseña."));
        } else {
            sw->setOn(m_settings.value(QStringLiteral("nopass"), false).toBool());
            m_status->setText(code == 126 || code == 127 ? QStringLiteral("Se canceló: no se ingresó la contraseña.")
                                                         : QStringLiteral("No se pudo cambiar la regla de polkit (código %1).").arg(code));
        }
        refreshNoPasswordNote();
    });
    proc->start(pkexec, args);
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
    m_trayMenu->addSection(QStringLiteral("Servicios"));
    for (const ServiceCard &c : std::as_const(m_cards)) {
        const ServiceState st = m_states.value(c.svc.unit);
        QAction *a = m_trayMenu->addAction(c.svc.spec.name);
        a->setCheckable(true);
        a->setChecked(st.running() || st.active == QLatin1String("activating"));
        a->setEnabled(!st.busy() && !m_pending.contains(c.svc.unit));
        const QString unit = c.svc.unit;
        connect(a, &QAction::triggered, this, [this, unit](bool on) {
            for (const ServiceCard &card : std::as_const(m_cards))
                if (card.svc.unit == unit)
                    request(card, on ? QStringLiteral("start") : QStringLiteral("stop"));
        });
    }
    if (m_cards.isEmpty())
        m_trayMenu->addAction(QStringLiteral("(sin servicios)"))->setEnabled(false);
    m_trayMenu->addSeparator();
    connect(m_trayMenu->addAction(QStringLiteral("Abrir ServiPanel")), &QAction::triggered, this, &MainWindow::showWindow);
    connect(m_trayMenu->addAction(QStringLiteral("Salir")), &QAction::triggered, this, &MainWindow::quitApp);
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
            notify(QStringLiteral("ServiPanel sigue junto al reloj"),
                   QStringLiteral("Desde ahí puedes iniciar y detener los servicios."));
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
