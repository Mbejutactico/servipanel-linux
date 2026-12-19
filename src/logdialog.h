#pragma once
#include <QDialog>
class QPlainTextEdit;
class QProcess;
class QTimer;
class QLabel;

// Registro (journal) de un servicio, se actualiza solo
class LogDialog : public QDialog {
    Q_OBJECT
public:
    LogDialog(const QString &title, const QString &unit, QWidget *parent = nullptr);
private:
    void refresh();
    QString m_unit;
    QPlainTextEdit *m_text;
    QLabel *m_note;
    QProcess *m_proc = nullptr;
    QTimer *m_timer;
};
