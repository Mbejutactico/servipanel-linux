#pragma once
#include "logs.h"
#include <QDialog>
#include <QTextEdit>
class Docker;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QTimer;

// Registro de un servicio (journal) o de un contenedor de Docker. Se actualiza solo; se puede buscar,
// mostrar solo las líneas que coinciden, solo los errores o avisos, y elegir desde cuándo.
class LogDialog : public QDialog {
    Q_OBJECT
public:
    LogDialog(const QString &title, const QString &unit, QWidget *parent = nullptr, Logs::Level level = Logs::Level::All);
    LogDialog(const QString &title, Docker *docker, const QString &containerId, QWidget *parent = nullptr);
    // Para pruebas
    QLineEdit *searchBox() const { return m_search; }
    QCheckBox *onlyMatchesBox() const { return m_only; }
    QComboBox *levelBox() const { return m_level; }
    QString shownText() const;
    QString countText() const;
    int currentMatch() const { return m_current; }
    void refreshNow() { refresh(); }

private:
    void build(const QString &title, Logs::Level level);
    void refresh();
    void setLines(const QList<LogLine> &lines, const QString &note);
    void render();
    void findMatches();
    void step(int delta);
    void showCurrent();
    QString m_title, m_unit, m_container;
    QList<QTextEdit::ExtraSelection> m_hits;
    Docker *m_docker = nullptr;
    QList<LogLine> m_lines;
    QByteArray m_lastKey;
    QPlainTextEdit *m_text = nullptr;
    QLineEdit *m_search = nullptr;
    QCheckBox *m_only = nullptr;
    QComboBox *m_level = nullptr, *m_range = nullptr;
    QLabel *m_count = nullptr, *m_note = nullptr;
    QPushButton *m_pause = nullptr;
    QProcess *m_proc = nullptr;
    bool m_waitingDocker = false;
    bool m_placeholder = false;          // se muestra un aviso, no líneas del registro
    QTimer *m_timer = nullptr;
    QList<QPair<int, int>> m_matches;     // (posición, largo) en el texto mostrado
    int m_current = -1;
};
