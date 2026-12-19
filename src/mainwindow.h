#pragma once
#include "backend.h"
#include "services.h"
#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QSet>
#include <QSettings>
#include <QSystemTrayIcon>

class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QPushButton;
class QToolButton;
class QVBoxLayout;
class Switch;

// Tarjeta de un servicio en la ventana
struct ServiceCard {
    Service svc;
    QWidget *frame = nullptr;
    QLabel *dot = nullptr, *state = nullptr, *ports = nullptr, *memory = nullptr, *cpu = nullptr, *uptime = nullptr;
    QWidget *firstTime = nullptr;     // aviso "¿primera vez?" de las bases de datos
    Switch *sw = nullptr;
    QCheckBox *boot = nullptr;
    QPushButton *restart = nullptr, *web = nullptr;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Backend *backend, QWidget *parent = nullptr);
    void showWindow();
    // Para pruebas
    QList<Switch *> switches() const;
    Switch *serviceSwitch(const QString &unit) const;
    Switch *settingSwitch(const QString &key) const { return m_settingSwitches.value(key); }
    void startGroup(const QString &name, bool start);
    void poll();
    // Ruta del archivo de inicio con la sesión (~/.config/autostart/servipanel.desktop)
    static QString autostartFile();

protected:
    void closeEvent(QCloseEvent *ev) override;

private:
    void rebuild();
    void rebuildGroups();
    void buildCard(const Service &s);
    void updateCard(ServiceCard &c, const ServiceState &st, const QSet<int> &listening);
    const ServiceCard *card(const QString &unit) const;
    // Pide una acción; antes de iniciar avisa si el puerto ya está ocupado. ask=false: sin preguntar
    void request(const QString &unit, const QString &verb, bool ask = true);
    bool confirmPorts(const QList<const ServiceCard *> &cards);
    void onActionFinished(const QString &unit, const QString &verb, bool ok, const QString &error);
    void onStateUpdated(const QString &unit);
    void notify(const QString &title, const QString &text);
    void setupTray();
    void rebuildTrayMenu();
    void addService();
    void removeService(const Service &s);
    void editGroup(const QString &name);
    void prepareData(const Service &s);
    void setNoPassword(bool on);
    void setAutostart(bool on);
    void refreshNoPasswordNote();
    QStringList managedUnits() const;
    void quitApp();

    Backend *m_backend;
    QSettings m_settings{QStringLiteral("servipanel"), QStringLiteral("servipanel")};
    QList<ServiceCard> m_cards;
    QList<Service> m_services;
    QHash<QString, ServiceState> m_states;
    QSet<int> m_listening;
    QHash<QString, QPair<QString, qint64>> m_pending;     // unidad -> (acción, ms desde el arranque)
    QHash<QString, QPair<quint64, qint64>> m_cpuPrev;     // unidad -> (ns de CPU, ms)
    QHash<QString, QPair<bool, qint64>> m_bootWanted;    // unidad -> (inicio al encender pedido, ms)
    QHash<QString, Switch *> m_settingSwitches;
    QElapsedTimer m_clock;
    QVBoxLayout *m_list = nullptr;
    QHBoxLayout *m_groupsRow = nullptr;
    QLabel *m_missing = nullptr, *m_status = nullptr, *m_nopassNote = nullptr;
    QPushButton *m_nopassUpdate = nullptr;
    QComboBox *m_trayKind = nullptr, *m_language = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    bool m_quitting = false;
    bool m_toldTray = false;
};
