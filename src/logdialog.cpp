#include "logdialog.h"
#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

LogDialog::LogDialog(const QString &title, const QString &unit, QWidget *parent) : QDialog(parent), m_unit(unit)
{
    setAttribute(Qt::WA_DeleteOnClose);            // al cerrarla deja de leer
    setWindowTitle(QStringLiteral("Registro de %1 — ServiPanel").arg(title));
    resize(920, 560);
    auto *v = new QVBoxLayout(this);
    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setAccessibleName(QStringLiteral("Registro de %1").arg(title));
    v->addWidget(m_text);
    auto *row = new QHBoxLayout;
    m_note = new QLabel(QStringLiteral("Se actualiza solo cada 2 segundos."));
    m_note->setWordWrap(true);
    row->addWidget(m_note, 1);
    auto *copy = new QPushButton(QStringLiteral("Copiar"));
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_text->toPlainText()); });
    auto *close = new QPushButton(QStringLiteral("Cerrar"));
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    row->addWidget(copy);
    row->addWidget(close);
    v->addLayout(row);
    m_timer = new QTimer(this);
    m_timer->setInterval(2000);
    connect(m_timer, &QTimer::timeout, this, &LogDialog::refresh);
    m_timer->start();
    refresh();
}

void LogDialog::refresh()
{
    if (m_proc)                                   // la lectura anterior todavía no terminó
        return;
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::finished, this, [this] {
        const QString outText = QString::fromUtf8(m_proc->readAllStandardOutput());
        const QString errText = QString::fromUtf8(m_proc->readAllStandardError());
        m_proc->deleteLater();
        m_proc = nullptr;
        QString content = outText.trimmed();
        const bool noPerm = errText.contains(QLatin1String("insufficient permissions"))
                         || errText.contains(QLatin1String("not seeing messages"))
                         || outText.contains(QLatin1String("No journal files were opened"));
        if (noPerm)
            m_note->setText(QStringLiteral("Puede que falten líneas: tu usuario no puede leer todo el registro del sistema. "
                                           "Agrégalo al grupo systemd-journal (o wheel) y vuelve a iniciar sesión."));
        if (content.isEmpty())
            content = QStringLiteral("(Todavía no hay registros de %1)").arg(m_unit);
        if (content == m_text->toPlainText())
            return;
        QScrollBar *bar = m_text->verticalScrollBar();
        const bool atEnd = bar->value() >= bar->maximum() - 4;
        m_text->setPlainText(content);
        if (atEnd)
            bar->setValue(bar->maximum());
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_text->setPlainText(QStringLiteral("No encontré journalctl."));
        m_proc->deleteLater();
        m_proc = nullptr;
        m_timer->stop();
    });
    m_proc->start(QStringLiteral("journalctl"),
                  {QStringLiteral("-u"), m_unit, QStringLiteral("-n"), QStringLiteral("400"), QStringLiteral("--no-pager"),
                   QStringLiteral("-o"), QStringLiteral("short-iso")});
}
