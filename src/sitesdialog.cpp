#include "sitesdialog.h"
#include "backend.h"
#include "i18n.h"
#include "roothelper.h"
#include "sysinfo.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

static const QString kUnit = QStringLiteral("servipanel-sitios.service");

SitesDialog::SitesDialog(Backend *backend, const QList<QPair<QString, int>> &suggestions, QWidget *parent)
    : QDialog(parent), m_backend(backend), m_suggestions(suggestions)
{
    setWindowTitle(T("Sitios locales — ServiPanel"));
    setMinimumWidth(640);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(18, 14, 18, 14);
    v->setSpacing(10);
    auto *intro = new QLabel(T("Abre tus proyectos con nombres como <b>https://miproyecto.test</b>, con candado y sin avisos del "
                               "navegador. Cada sitio apunta a un puerto de tu PC (tu app, Apache, Tomcat, un contenedor…) o a una carpeta."));
    intro->setWordWrap(true);
    v->addWidget(intro);

    auto *prep = new QGridLayout;
    prep->setColumnStretch(0, 1);
    m_caddy = new QLabel;
    m_caddy->setWordWrap(true);
    m_installCaddy = new QPushButton(T("Instalar Caddy…"));
    m_installCaddy->setAccessibleName(T("Instalar Caddy, el servidor que atiende los sitios"));
    prep->addWidget(m_caddy, 0, 0);
    prep->addWidget(m_installCaddy, 0, 1);
    m_trust = new QLabel;
    m_trust->setWordWrap(true);
    m_trustBtn = new QPushButton(T("Confiar…"));
    m_trustBtn->setAccessibleName(T("Hacer que tu PC confíe en el certificado de desarrollo"));
    prep->addWidget(m_trust, 1, 0);
    prep->addWidget(m_trustBtn, 1, 1);
    m_service = new QLabel;
    m_service->setWordWrap(true);
    m_startBtn = new QPushButton(T("Iniciar"));
    m_startBtn->setAccessibleName(T("Iniciar el servicio de los sitios"));
    prep->addWidget(m_service, 2, 0);
    prep->addWidget(m_startBtn, 2, 1);
    v->addLayout(prep);

    auto *box = new QFrame;
    box->setObjectName(QStringLiteral("card"));
    m_list = new QVBoxLayout(box);
    m_list->setContentsMargins(12, 8, 12, 8);
    v->addWidget(box);

    auto *bottom = new QHBoxLayout;
    m_add = new QPushButton(T("＋ Agregar sitio…"));
    m_add->setAccessibleName(T("Agregar un sitio local"));
    bottom->addWidget(m_add);
    m_status = new QLabel;
    m_status->setTextFormat(Qt::PlainText);           // mensajes del ayudante (rutas, errores)
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bottom->addWidget(m_status, 1);
    v->addLayout(bottom);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(T("Cerrar"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    v->addWidget(buttons);

    connect(m_add, &QPushButton::clicked, this, [this] { editSite(QString()); });
    connect(m_installCaddy, &QPushButton::clicked, this, [this] {
        runHelper({QStringLiteral("instalar"), QStringLiteral("caddy")}, T("Instalando Caddy…"), [this](bool ok, const QString &out) {
            m_status->setText(ok ? T("Listo: Caddy quedó instalado.") : out);
        });
    });
    connect(m_trustBtn, &QPushButton::clicked, this, [this] {
        QString err;
        if (!Sites::ensureCA(&err)) {
            m_status->setText(err);
            return;
        }
        runHelper({QStringLiteral("confiar"), Sites::caCert()}, T("Esperando la contraseña…"), [this](bool ok, const QString &out) {
            if (!ok) {
                m_status->setText(out);
                return;
            }
            QString e;
            Sites::addToBrowsers(&e);
            m_status->setText(T("Listo: tu PC confía en el certificado de desarrollo. Si el navegador estaba abierto, ciérralo y ábrelo."));
        });
    });
    connect(m_startBtn, &QPushButton::clicked, this, [this] {
        if (m_backend->cached(kUnit).exists) {
            m_backend->act(kUnit, QStringLiteral("start"));
            return;
        }
        const QString err = apply(Sites::load());
        if (!err.isEmpty())
            m_status->setText(err);
    });
    connect(m_backend, &Backend::stateUpdated, this, [this](const QString &unit) {
        if (unit == kUnit)
            refresh();
    });
    refresh();
}

QString SitesDialog::lastMessage() const { return m_status->text(); }

void SitesDialog::refresh()
{
    const bool working = m_proc != nullptr;
    const bool hasCaddy = !Sites::caddy().isEmpty();
    m_caddy->setText(hasCaddy ? T("✓ Caddy está instalado (es el que atiende los sitios).")
                              : T("✗ Falta Caddy, el servidor que atiende los sitios."));
    m_installCaddy->setVisible(!hasCaddy);
    const bool hasCA = QFileInfo::exists(Sites::caCert());
    const bool trusted = hasCA && Sites::caTrustedBySystem();
    m_trust->setText(trusted ? T("✓ Tu PC confía en el certificado de desarrollo (solo sirve para nombres .test).")
                     : hasCA ? T("✗ Tu PC todavía no confía en el certificado de desarrollo: el navegador avisaría.")
                             : T("• El certificado de desarrollo se crea al agregar el primer sitio."));
    m_trustBtn->setVisible(hasCA && !trusted);
    const QList<Site> sites = Sites::load();
    const ServiceState st = m_backend->cached(kUnit);
    m_startBtn->setText(T("Iniciar"));
    if (sites.isEmpty()) {
        m_service->setText(T("• Todavía no hay sitios."));
        m_startBtn->hide();
    } else if (!st.exists) {
        // Guardados pero sin el servicio (se borró a mano, o falló al crearlo): se puede volver a crear
        m_service->setText(T("✗ El servicio de los sitios no está creado."));
        m_startBtn->setText(T("Crear de nuevo"));
        m_startBtn->show();
    } else {
        m_service->setText(st.running() ? T("✓ Los sitios están funcionando.")
                           : st.failed() ? T("✗ El servicio de los sitios falló: mira su registro en la ventana principal.")
                                         : T("• El servicio de los sitios está detenido."));
        m_startBtn->setVisible(!st.running() && !st.busy());
    }

    m_add->setEnabled(!working);
    m_installCaddy->setEnabled(!working);
    m_trustBtn->setEnabled(!working);
    // El estado del servicio llega cada segundo y medio: la lista solo se redibuja si cambió algo
    if (m_drawn && sites == m_shown && working == m_shownWorking) {
        updateRows();
        return;
    }
    m_drawn = true;
    m_shown = sites;
    m_shownWorking = working;
    m_rows.clear();
    while (QLayoutItem *it = m_list->takeAt(0)) {
        if (it->widget())
            it->widget()->deleteLater();
        delete it;
    }
    if (sites.isEmpty()) {
        auto *empty = new QLabel(T("No hay sitios. Agrega el primero con «＋ Agregar sitio…»."));
        empty->setObjectName(QStringLiteral("dim"));
        m_list->addWidget(empty);
    }
    for (const Site &s : sites) {
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 2, 0, 2);
        auto *names = new QVBoxLayout;
        names->setSpacing(0);
        auto *name = new QLabel(QStringLiteral("<b>%1</b>").arg(s.url().toHtmlEscaped()));
        name->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *what = new QLabel;
        what->setTextFormat(Qt::PlainText);
        what->setObjectName(QStringLiteral("dim"));
        what->setMinimumWidth(80);
        what->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // una ruta larga no ensancha la ventana
        names->addWidget(name);
        names->addWidget(what);
        m_rows << qMakePair(name, what);
        h->addLayout(names, 1);
        auto *open = new QPushButton(T("Abrir"));
        open->setObjectName(QStringLiteral("small"));
        open->setAccessibleName(T("Abrir %1 en el navegador").arg(s.name));
        const QUrl url(s.url());
        connect(open, &QPushButton::clicked, this, [url] { QDesktopServices::openUrl(url); });
        auto *edit = new QPushButton(T("Editar…"));
        edit->setObjectName(QStringLiteral("small"));
        edit->setAccessibleName(T("Editar %1").arg(s.name));
        const QString n = s.name;
        connect(edit, &QPushButton::clicked, this, [this, n] { editSite(n); });
        auto *del = new QPushButton(T("Quitar"));
        del->setObjectName(QStringLiteral("small"));
        del->setAccessibleName(T("Quitar %1").arg(s.name));
        connect(del, &QPushButton::clicked, this, [this, n] {
            if (QMessageBox::question(this, QStringLiteral("ServiPanel"),
                    T("¿Quitar %1? Tu proyecto no se toca: solo deja de abrirse con ese nombre.").arg(n)) != QMessageBox::Yes)
                return;
            const QString err = removeSite(n);
            if (!err.isEmpty())
                m_status->setText(err);
        });
        for (QPushButton *b : {open, edit, del}) {
            b->setEnabled(!working);
            h->addWidget(b);
        }
        m_list->addWidget(row);
    }
    updateRows();
}

void SitesDialog::updateRows()
{
    if (m_rows.isEmpty())
        return;
    const QSet<int> listening = m_backend->listeningPorts();
    for (int i = 0; i < m_rows.size() && i < m_shown.size(); ++i) {
        const Site &s = m_shown.at(i);
        const QString text = Sites::describe(s, listening);
        QLabel *what = m_rows.at(i).second;
        if (what->text() == text)
            continue;
        what->setText(text);
        what->setToolTip(Sites::serverDown(s, listening) ? Sites::downNotice(s, listening) : text);
        m_rows.at(i).first->setAccessibleName(QStringLiteral("%1 %2").arg(s.name, text));
    }
}

void SitesDialog::editSite(const QString &oldName)
{
    QList<Site> sites = Sites::load();
    Site current{QString(), QStringLiteral("puerto"), QString()};
    for (const Site &s : std::as_const(sites))
        if (s.name == oldName)
            current = s;
    QDialog dlg(this);
    dlg.setWindowTitle(oldName.isEmpty() ? T("Agregar sitio") : T("Editar sitio"));
    dlg.setMinimumWidth(520);
    auto *v = new QVBoxLayout(&dlg);
    auto *nameLbl = new QLabel(T("Nombre (termina en .test):"));
    auto *name = new QLineEdit(current.name);
    name->setPlaceholderText(QStringLiteral("miproyecto.test"));
    nameLbl->setBuddy(name);
    v->addWidget(nameLbl);
    v->addWidget(name);

    auto *kindPort = new QRadioButton(T("Un puerto de tu PC (tu app, Apache, Tomcat, un contenedor…)"));
    auto *kindDir = new QRadioButton(T("Una carpeta con los archivos del sitio"));
    auto *group = new QButtonGroup(&dlg);
    group->addButton(kindPort);
    group->addButton(kindDir);
    v->addWidget(kindPort);
    auto *portRow = new QHBoxLayout;
    portRow->setContentsMargins(24, 0, 0, 0);
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(current.kind == QLatin1String("puerto") && !current.target.isEmpty() ? current.target.toInt() : 3000);
    port->setAccessibleName(T("Puerto"));
    portRow->addWidget(new QLabel(T("Puerto:")));
    portRow->addWidget(port);
    auto *pick = new QComboBox;
    pick->addItem(T("Elegir de lo que tienes…"), 0);
    for (const auto &sug : std::as_const(m_suggestions))
        pick->addItem(QStringLiteral("%1 (%2)").arg(sug.first).arg(sug.second), sug.second);
    pick->setAccessibleName(T("Elegir un puerto de tus servicios y contenedores"));
    pick->setEnabled(pick->count() > 1);
    connect(pick, &QComboBox::activated, &dlg, [pick, port](int i) {
        if (pick->itemData(i).toInt() > 0)
            port->setValue(pick->itemData(i).toInt());
    });
    portRow->addWidget(pick, 1);
    v->addLayout(portRow);
    v->addWidget(kindDir);
    auto *dirRow = new QHBoxLayout;
    dirRow->setContentsMargins(24, 0, 0, 0);
    auto *dir = new QLineEdit(current.kind != QLatin1String("puerto") ? current.target : QString());
    dir->setPlaceholderText(QDir::homePath() + QStringLiteral("/proyectos/miproyecto/public"));
    dir->setAccessibleName(T("Carpeta del sitio"));
    auto *browse = new QPushButton(T("Elegir…"));
    connect(browse, &QPushButton::clicked, &dlg, [&dlg, dir] {
        const QString d = QFileDialog::getExistingDirectory(&dlg, T("Carpeta del sitio"), dir->text().isEmpty() ? QDir::homePath() : dir->text());
        if (!d.isEmpty())
            dir->setText(d);
    });
    dirRow->addWidget(dir, 1);
    dirRow->addWidget(browse);
    v->addLayout(dirRow);
    auto *php = new QCheckBox(T("Con PHP"));
    const bool hasPhp = !Sites::phpFpm().isEmpty();
    php->setChecked(current.kind == QLatin1String("php") || (current.name.isEmpty() && hasPhp));
    php->setEnabled(hasPhp);
    if (!hasPhp)
        php->setText(T("Con PHP (instala php-fpm para usarlo)"));
    auto *phpRow = new QHBoxLayout;
    phpRow->setContentsMargins(24, 0, 0, 0);
    phpRow->addWidget(php);
    if (!hasPhp) {
        auto *installPhp = new QPushButton(T("Instalar PHP…"));
        connect(installPhp, &QPushButton::clicked, &dlg, [this, php, installPhp] {
            installPhp->setEnabled(false);
            runHelper({QStringLiteral("instalar"), QStringLiteral("php-fpm")}, T("Instalando PHP…"), [php, installPhp](bool ok, const QString &) {
                const bool now = !Sites::phpFpm().isEmpty();
                php->setEnabled(now);
                php->setChecked(now);
                php->setText(T("Con PHP"));
                installPhp->setVisible(!now);
                installPhp->setEnabled(!ok);
            });
        });
        phpRow->addWidget(installPhp);
    }
    phpRow->addStretch(1);
    v->addLayout(phpRow);
    (current.kind == QLatin1String("puerto") ? kindPort : kindDir)->setChecked(true);
    auto sync = [=] {
        const bool p = kindPort->isChecked();
        port->setEnabled(p);
        pick->setEnabled(p && pick->count() > 1);
        dir->setEnabled(!p);
        browse->setEnabled(!p);
        php->setEnabled(!p && !Sites::phpFpm().isEmpty());
    };
    connect(kindPort, &QRadioButton::toggled, &dlg, sync);
    sync();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(oldName.isEmpty() ? T("Agregar") : T("Guardar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(T("Cancelar"));
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const QString n = Sites::normalizeName(name->text());
        if (n.isEmpty()) {
            QMessageBox::warning(&dlg, QStringLiteral("ServiPanel"),
                T("«%1» no es un nombre válido. Usa letras sin acentos, números y guiones; por ejemplo: miproyecto.test").arg(name->text()));
            return;
        }
        for (const Site &s : std::as_const(sites))
            if (s.name == n && s.name != oldName) {
                QMessageBox::warning(&dlg, QStringLiteral("ServiPanel"), T("Ya hay un sitio llamado %1.").arg(n));
                return;
            }
        if (kindPort->isChecked() && port->value() == 443) {
            QMessageBox::warning(&dlg, QStringLiteral("ServiPanel"), T("El puerto 443 es el de los sitios: elige el puerto de tu app."));
            return;
        }
        if (kindDir->isChecked() && !Sites::validFolder(dir->text())) {
            QMessageBox::warning(&dlg, QStringLiteral("ServiPanel"),
                T("Elige una carpeta que exista (sin comillas, llaves ni los signos % $ ` | en el nombre)."));
            return;
        }
        current = kindPort->isChecked() ? Site{n, QStringLiteral("puerto"), QString::number(port->value())}
                                        : Site{n, php->isChecked() ? QStringLiteral("php") : QStringLiteral("carpeta"), dir->text()};
        dlg.accept();
    });
    v->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;

    // ¿Otro programa usa el puerto 443? Los sitios no podrían iniciar
    if (SysInfo::listeningPorts().contains(443) && !m_backend->cached(kUnit).running()) {
        const QString owner = SysInfo::portOwner(443);
        if (QMessageBox::question(this, QStringLiteral("ServiPanel"),
                (owner.isEmpty() ? T("Otro programa ya usa el puerto 443 (el de HTTPS).")
                                 : T("«%1» ya usa el puerto 443 (el de HTTPS).").arg(owner))
                + QStringLiteral("\n\n") + T("Los sitios no van a poder iniciar hasta que lo detengas. ¿Guardar igual?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
    }
    QList<Site> next;
    for (const Site &s : std::as_const(sites))
        if (s.name != oldName)
            next << s;
    next << current;
    const QString err = apply(next);
    if (!err.isEmpty())
        QMessageBox::warning(this, QStringLiteral("ServiPanel"), err);
}

QString SitesDialog::addSite(const Site &s)
{
    QList<Site> sites = Sites::load();
    for (const Site &o : std::as_const(sites))
        if (o.name == s.name)
            return T("Ya hay un sitio llamado %1.").arg(s.name);
    sites << s;
    return apply(sites);
}

QString SitesDialog::removeSite(const QString &name)
{
    QList<Site> sites = Sites::load();
    sites.erase(std::remove_if(sites.begin(), sites.end(), [&](const Site &s) { return s.name == name; }), sites.end());
    return apply(sites);
}

QString SitesDialog::apply(const QList<Site> &sites)
{
    if (m_proc)
        return T("Espera a que termine lo anterior.");
    bool trustNow = false;
    QString error;
    const QStringList args = Sites::prepareApply(sites, &trustNow, &error);
    if (args.isEmpty())
        return error;
    runHelper(args, T("Esperando la contraseña…"), [this, sites, trustNow](bool ok, const QString &out) {
        if (!ok) {
            m_status->setText(out);
            refresh();
            return;
        }
        const QList<Site> before = Sites::load();
        Sites::save(sites);
        QString msg = sites.isEmpty() ? T("Listo: se quitaron los sitios.") : T("Listo: los sitios están configurados.");
        if (!sites.isEmpty()) {
            // Siempre, no solo la primera vez: puede haber un navegador nuevo desde entonces
            QString e;
            int added = 0;
            const int n = Sites::addToBrowsers(&e, &added);
            if (trustNow && n < 0 && !Sites::browserDatabases().isEmpty())
                msg += QLatin1Char(' ') + T("Para que Firefox y Chrome confíen en el certificado, instala certutil (paquete nss) y vuelve a tocar «Confiar…».");
            if (trustNow || added > 0)
                msg += QLatin1Char(' ') + T("Si el navegador estaba abierto, ciérralo y ábrelo.");
            // Los que se agregaron o cambiaron recién y apuntan a un servidor apagado
            const QSet<int> listening = m_backend->listeningPorts();
            for (const Site &s : sites)
                if (!before.contains(s) && Sites::serverDown(s, listening))
                    msg += QLatin1Char('\n') + Sites::downNotice(s, listening);
        }
        m_status->setText(msg);
        m_backend->refresh(kUnit);
        refresh();
        Q_EMIT changed();
    });
    return {};
}

void SitesDialog::runHelper(const QStringList &args, const QString &waiting, std::function<void(bool, const QString &)> done)
{
    const QStringList cmd = RootHelper::command(args);
    if (cmd.size() < 2) {
        done(false, T("No pude preparar el ayudante de administrador."));
        return;
    }
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    m_status->setText(waiting);
    refresh();
    connect(m_proc, &QProcess::finished, this, [this, done](int code, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(m_proc->readAll());
        m_proc->deleteLater();
        m_proc = nullptr;
        const bool ok = status == QProcess::NormalExit && code == 0;
        QString msg;
        if (!ok) {
            if (code == 126 || code == 127)
                msg = T("Se canceló: no se ingresó la contraseña.");
            else {
                QStringList errors;
                const QStringList lines = out.split(QLatin1Char('\n'));
                for (const QString &l : lines)
                    if (l.startsWith(QLatin1String("ERROR: ")))
                        errors << l.mid(7);
                msg = errors.isEmpty() ? T("Algo falló (código %1): %2").arg(code).arg(out.trimmed().right(400)) : errors.join(QLatin1Char('\n'));
            }
        }
        done(ok, msg);
        refresh();
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_proc->deleteLater();
        m_proc = nullptr;
        done(false, T("No pude ejecutar pkexec."));
        refresh();
    });
    m_proc->start(cmd.first(), cmd.mid(1));
}
