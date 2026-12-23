#pragma once
#include "sites.h"
#include <QDialog>
#include <QPair>
class Backend;
class QLabel;
class QProcess;
class QPushButton;
class QVBoxLayout;

// Ventana «Sitios locales»: https://miproyecto.test con candado, apuntando a un puerto o a una carpeta.
class SitesDialog : public QDialog {
    Q_OBJECT
public:
    // suggestions: puertos de lo que ya tienes (servicios y contenedores) para elegir rápido
    SitesDialog(Backend *backend, const QList<QPair<QString, int>> &suggestions, QWidget *parent = nullptr);
    void setSuggestions(const QList<QPair<QString, int>> &s) { m_suggestions = s; }
    // Para pruebas: agrega o quita sin preguntar (devuelve el error, vacío si salió bien al lanzarlo)
    QString addSite(const Site &s);
    QString removeSite(const QString &name);
    bool busy() const { return m_proc != nullptr; }
    QString lastMessage() const;
    void refresh();

Q_SIGNALS:
    void changed();          // cambió la lista (la ventana principal muestra la tarjeta de los sitios)

private:
    void editSite(const QString &name);
    void updateRows();       // si el servidor de cada sitio responde (sin volver a armar la lista)
    // Aplica la lista: certificados (con tu usuario) y después el ayudante de administrador
    QString apply(const QList<Site> &sites);
    void runHelper(const QStringList &args, const QString &waiting, std::function<void(bool ok, const QString &output)> done);
    Backend *m_backend;
    QList<QPair<QString, int>> m_suggestions;
    QLabel *m_caddy = nullptr, *m_trust = nullptr, *m_service = nullptr, *m_status = nullptr;
    QPushButton *m_installCaddy = nullptr, *m_trustBtn = nullptr, *m_add = nullptr, *m_startBtn = nullptr;
    QVBoxLayout *m_list = nullptr;
    QProcess *m_proc = nullptr;
    QList<Site> m_shown;                // lo que se está mostrando: la lista se redibuja solo si cambia
    QList<QPair<QLabel *, QLabel *>> m_rows;      // nombre y descripción de cada sitio de m_shown
    bool m_shownWorking = false;
    bool m_drawn = false;
};
