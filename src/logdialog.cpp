#include "logdialog.h"
#include "docker.h"
#include "i18n.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

LogDialog::LogDialog(const QString &title, const QString &unit, QWidget *parent, Logs::Level level)
    : QDialog(parent), m_unit(unit)
{
    build(title, level);
}

LogDialog::LogDialog(const QString &title, Docker *docker, const QString &containerId, QWidget *parent)
    : QDialog(parent), m_container(containerId), m_docker(docker)
{
    build(title, Logs::Level::All);
}

void LogDialog::build(const QString &title, Logs::Level level)
{
    setAttribute(Qt::WA_DeleteOnClose);            // al cerrarla deja de leer
    m_title = title;
    setWindowTitle(T("Registro de %1 — ServiPanel").arg(title));
    resize(960, 600);
    auto *v = new QVBoxLayout(this);

    // Búsqueda
    auto *find = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setPlaceholderText(T("Buscar en el registro (Enter: siguiente)"));
    m_search->setAccessibleName(T("Buscar en el registro"));
    m_search->setClearButtonEnabled(true);
    find->addWidget(m_search, 1);
    auto *prev = new QToolButton;
    prev->setArrowType(Qt::UpArrow);
    prev->setAccessibleName(T("Coincidencia anterior"));
    prev->setToolTip(T("Coincidencia anterior (Mayús+Enter)"));
    auto *next = new QToolButton;
    next->setArrowType(Qt::DownArrow);
    next->setAccessibleName(T("Siguiente coincidencia"));
    next->setToolTip(T("Siguiente coincidencia (Enter)"));
    find->addWidget(prev);
    find->addWidget(next);
    m_count = new QLabel;
    m_count->setMinimumWidth(QFontMetrics(m_count->font()).horizontalAdvance(QStringLiteral("9999 de 9999 ")));
    find->addWidget(m_count);
    m_only = new QCheckBox(T("Solo las líneas que coinciden"));
    find->addWidget(m_only);
    v->addLayout(find);

    // Qué mostrar
    auto *filters = new QHBoxLayout;
    m_level = new QComboBox;
    m_level->addItem(T("Todo"));
    m_level->addItem(T("Avisos y errores"));
    m_level->addItem(T("Solo errores"));
    m_level->setCurrentIndex(int(level));
    m_level->setAccessibleName(T("Qué líneas mostrar"));
    m_range = new QComboBox;
    m_range->addItem(T("Últimas 400 líneas"));
    m_range->addItem(T("Última hora"));
    m_range->addItem(T("Hoy"));
    m_range->setAccessibleName(T("Desde cuándo"));
    if (m_docker) {
        m_level->hide();                           // los contenedores no tienen niveles: stdout y stderr
    } else {
        m_range->addItem(T("Desde que encendiste la PC"));
        auto *ll = new QLabel(T("Mostrar:"));
        ll->setBuddy(m_level);
        filters->addWidget(ll);
        filters->addWidget(m_level);
    }
    auto *rl = new QLabel(T("Desde:"));
    rl->setBuddy(m_range);
    filters->addWidget(rl);
    filters->addWidget(m_range);
    filters->addStretch(1);
    v->addLayout(filters);

    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setAccessibleName(T("Registro de %1").arg(title));
    m_text->setMaximumBlockCount(0);
    v->addWidget(m_text, 1);

    auto *row = new QHBoxLayout;
    m_note = new QLabel(T("Se actualiza solo cada 2 segundos."));
    m_note->setWordWrap(true);
    row->addWidget(m_note, 1);
    m_pause = new QPushButton(T("Pausar"));
    m_pause->setCheckable(true);
    m_pause->setAccessibleName(T("Pausar la actualización del registro"));
    auto *copy = new QPushButton(T("Copiar"));
    copy->setToolTip(T("Copia lo que se ve (con el filtro aplicado)"));
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_text->toPlainText()); });
    auto *close = new QPushButton(T("Cerrar"));
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    row->addWidget(m_pause);
    row->addWidget(copy);
    row->addWidget(close);
    v->addLayout(row);

    m_timer = new QTimer(this);
    m_timer->setInterval(2000);
    connect(m_timer, &QTimer::timeout, this, &LogDialog::refresh);
    connect(m_pause, &QPushButton::toggled, this, [this](bool paused) {
        m_pause->setText(paused ? T("Seguir") : T("Pausar"));
        if (paused) {
            m_timer->stop();
        } else {
            m_timer->start();
            refresh();
        }
    });
    connect(m_search, &QLineEdit::textChanged, this, [this] {
        m_current = -1;
        if (m_only->isChecked())
            render();
        else
            findMatches();
        if (!m_matches.isEmpty())
            step(1);
    });
    connect(m_search, &QLineEdit::returnPressed, this, [this] { step(1); });
    connect(next, &QToolButton::clicked, this, [this] { step(1); });
    connect(prev, &QToolButton::clicked, this, [this] { step(-1); });
    auto *back = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Return), m_search);
    back->setContext(Qt::WidgetShortcut);
    connect(back, &QShortcut::activated, this, [this] { step(-1); });
    auto *f3 = new QShortcut(QKeySequence(Qt::Key_F3), this);
    connect(f3, &QShortcut::activated, this, [this] { step(1); });
    auto *sf3 = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3), this);
    connect(sf3, &QShortcut::activated, this, [this] { step(-1); });
    auto *ctrlF = new QShortcut(QKeySequence::Find, this);
    connect(ctrlF, &QShortcut::activated, this, [this] {
        m_search->setFocus();
        m_search->selectAll();
    });
    connect(m_only, &QCheckBox::toggled, this, [this] {
        m_current = -1;
        render();
    });
    auto refetch = [this] {
        m_lastKey.clear();
        refresh();
    };
    connect(m_level, &QComboBox::currentIndexChanged, this, refetch);
    connect(m_range, &QComboBox::currentIndexChanged, this, refetch);

    m_timer->start();
    refresh();
    m_search->setFocus();
}

void LogDialog::refresh()
{
    const auto range = Logs::Range(m_range->currentIndex());
    if (m_docker) {
        if (m_waitingDocker)
            return;
        m_waitingDocker = true;
        qint64 since = 0;
        int tail = 400;
        const QDateTime now = QDateTime::currentDateTime();
        if (range == Logs::Range::Hour) {
            since = now.toSecsSinceEpoch() - 3600;
            tail = 5000;
        } else if (range == Logs::Range::Today) {
            since = QDateTime(now.date(), QTime(0, 0)).toSecsSinceEpoch();
            tail = 5000;
        }
        QPointer<LogDialog> self(this);
        m_docker->logs(m_container, tail, since, [self](const QList<LogLine> &lines, const QString &error) {
            LogDialog *d = self.data();
            if (!d)
                return;                       // se cerró antes de que respondiera Docker
            d->m_waitingDocker = false;
            d->setLines(lines, error.isEmpty() ? QString() : T("No se pudo leer el registro: %1").arg(error));
        });
        return;
    }
    if (m_proc)                                   // la lectura anterior todavía no terminó
        return;
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::finished, this, [this] {
        const QByteArray outText = m_proc->readAllStandardOutput();
        const QString errText = QString::fromUtf8(m_proc->readAllStandardError());
        m_proc->deleteLater();
        m_proc = nullptr;
        const bool noPerm = errText.contains(QLatin1String("insufficient permissions"))
                         || errText.contains(QLatin1String("not seeing messages"))
                         || errText.contains(QLatin1String("No journal files were opened"));
        setLines(Logs::parseJournal(outText),
                 noPerm ? T("Puede que falten líneas: tu usuario no puede leer todo el registro del sistema. Agrégalo al grupo systemd-journal (o wheel) y vuelve a iniciar sesión.")
                        : QString());
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_text->setPlainText(T("No encontré journalctl."));
        m_proc->deleteLater();
        m_proc = nullptr;
        m_timer->stop();
    });
    const auto level = Logs::Level(m_level->currentIndex());
    m_proc->start(Logs::journalctl(), Logs::journalArgs(m_unit, range, level, range == Logs::Range::Last ? 400 : 5000));
}

void LogDialog::setLines(const QList<LogLine> &lines, const QString &note)
{
    if (!note.isEmpty())
        m_note->setText(note);
    // Solo se vuelve a dibujar si algo cambió (así no salta mientras lees)
    QCryptographicHash h(QCryptographicHash::Sha1);
    for (const LogLine &l : lines) {
        h.addData(QByteArray::number(l.usec));
        h.addData(l.text.toUtf8());
    }
    const QByteArray key = h.result();
    if (key == m_lastKey)
        return;
    m_lastKey = key;
    m_lines = lines;
    render();
}

void LogDialog::render()
{
    QScrollBar *bar = m_text->verticalScrollBar();
    const bool atEnd = bar->value() >= bar->maximum() - 4;
    const int keep = bar->value();
    const QString needle = m_search->text();
    const bool only = m_only->isChecked() && !needle.isEmpty();
    const bool dark = palette().color(QPalette::Base).lightness() < 128;
    QTextCharFormat normal, error, warning, dim;
    error.setForeground(dark ? QColor(0xff, 0x7b, 0x72) : QColor(0xc0, 0x26, 0x26));
    warning.setForeground(dark ? QColor(0xf0, 0xb4, 0x29) : QColor(0x9a, 0x67, 0x00));
    dim.setForeground(palette().color(QPalette::PlaceholderText));

    m_text->setUpdatesEnabled(false);
    m_text->clear();
    QTextCursor c(m_text->document());
    c.beginEditBlock();
    bool first = true;
    int shown = 0;
    for (const LogLine &l : std::as_const(m_lines)) {
        if (only && !Logs::matches(l, needle))
            continue;
        if (!first)
            c.insertBlock();
        first = false;
        const QTextCharFormat &f = l.priority <= 3 ? error : l.priority == 4 ? warning : l.priority >= 7 ? dim : normal;
        c.insertText(Logs::format(l), f);
        ++shown;
    }
    m_placeholder = shown == 0;
    if (shown == 0)
        c.insertText(m_lines.isEmpty() ? T("(Todavía no hay registros de %1)").arg(m_docker ? m_title : m_unit)
                                       : T("(Ninguna línea coincide con «%1»)").arg(needle), dim);
    c.endEditBlock();
    m_text->setUpdatesEnabled(true);
    findMatches();
    if (atEnd)
        bar->setValue(bar->maximum());
    else
        bar->setValue(keep);
    if (m_current >= 0)
        showCurrent();
}

void LogDialog::findMatches()
{
    m_matches.clear();
    const QString needle = Logs::fold(m_search->text());
    m_hits.clear();
    if (!needle.isEmpty() && !m_placeholder) {
        const QString hay = Logs::fold(m_text->toPlainText());
        QTextCharFormat hit;
        hit.setBackground(QColor(0xf0, 0xb4, 0x29, 110));
        for (qsizetype i = hay.indexOf(needle); i >= 0 && m_matches.size() < 5000; i = hay.indexOf(needle, i + needle.size())) {
            m_matches << qMakePair(int(i), int(needle.size()));
            QTextEdit::ExtraSelection s;
            s.cursor = QTextCursor(m_text->document());
            s.cursor.setPosition(int(i));
            s.cursor.setPosition(int(i + needle.size()), QTextCursor::KeepAnchor);
            s.format = hit;
            m_hits << s;
        }
    }
    if (m_current >= m_matches.size())
        m_current = m_matches.isEmpty() ? -1 : int(m_matches.size()) - 1;
    m_text->setExtraSelections(m_hits);
    if (needle.isEmpty())
        m_count->clear();
    else if (m_matches.isEmpty())
        m_count->setText(T("Sin coincidencias"));
    else
        m_count->setText(m_current >= 0 ? T("%1 de %2").arg(m_current + 1).arg(m_matches.size())
                                        : T("%1 coincidencias").arg(m_matches.size()));
}

void LogDialog::step(int delta)
{
    if (m_matches.isEmpty())
        return;
    const int n = int(m_matches.size());
    if (m_current < 0) {
        m_current = n - 1;                 // la primera vez: la más nueva (abajo de todo)
    } else {
        m_current = (m_current + delta + n) % n;
    }
    showCurrent();
    m_count->setText(T("%1 de %2").arg(m_current + 1).arg(n));
}

void LogDialog::showCurrent()
{
    if (m_current < 0 || m_current >= m_matches.size())
        return;
    QList<QTextEdit::ExtraSelection> sel = m_hits;
    QTextCharFormat cur;
    cur.setBackground(QColor(0xff, 0x8c, 0x1a));
    cur.setForeground(Qt::black);
    QTextEdit::ExtraSelection s;
    s.cursor = QTextCursor(m_text->document());
    s.cursor.setPosition(m_matches.at(m_current).first);
    s.cursor.setPosition(m_matches.at(m_current).first + m_matches.at(m_current).second, QTextCursor::KeepAnchor);
    s.format = cur;
    sel << s;
    m_text->setExtraSelections(sel);
    QTextCursor c = s.cursor;
    c.clearSelection();
    m_text->setTextCursor(c);
    m_text->centerCursor();
}

QString LogDialog::shownText() const { return m_text->toPlainText(); }
QString LogDialog::countText() const { return m_count->text(); }
