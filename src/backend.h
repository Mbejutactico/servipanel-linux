// Acceso a los servicios: systemd por D-Bus (real) o una simulación (modo demo y pruebas).
#pragma once
#include <QHash>
#include <QSet>
#include <QDBusMessage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <limits>

struct ServiceState {
    QString unit;
    bool exists = false;          // la unidad está instalada
    QString description;
    QString active;               // active, inactive, failed, activating, deactivating, reloading
    QString sub;                  // running, dead, exited...
    QString unitFileState;        // enabled, disabled, static, masked...
    uint mainPid = 0;
    quint64 memory = 0;           // bytes (0 = desconocido)
    quint64 cpuNsec = std::numeric_limits<quint64>::max();   // max = desconocido
    qint64 activeSinceUsec = 0;   // momento en que pasó a activo (µs desde 1970)
    QString result;               // success, exit-code, signal...

    static ServiceState unknown(const QString &u) { ServiceState s; s.unit = u; return s; }
    bool running() const { return active == QLatin1String("active") || active == QLatin1String("reloading"); }
    bool busy() const { return active == QLatin1String("activating") || active == QLatin1String("deactivating"); }
    bool failed() const { return active == QLatin1String("failed"); }
    bool enabled() const { return unitFileState.startsWith(QLatin1String("enabled")); }
};

class Backend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Real (systemd) o simulación si SERVIPANEL_DEMO=1
    static Backend *create(QObject *parent = nullptr);
    virtual QString name() const = 0;
    virtual bool available(QString *why = nullptr) = 0;
    // Estado actual de una unidad, esperando la respuesta (modo terminal; máx. ~1,5 s)
    virtual ServiceState query(const QString &unit) = 0;
    // Pide el estado sin esperar: cuando llega, emite stateUpdated. La interfaz usa esto y nunca se
    // congela aunque systemd tarde. Si ya hay un pedido en curso para esa unidad, no se repite.
    virtual void refresh(const QString &unit) = 0;
    // Último estado conocido (sin consultar)
    ServiceState cached(const QString &unit) const { return m_cache.value(unit, ServiceState::unknown(unit)); }
    // start, stop, restart, enable, disable. Asíncrono: termina con actionFinished.
    virtual void act(const QString &unit, const QString &verb) = 0;
    // Versión que espera el resultado (para el modo terminal). Devuelve "" si salió bien, o el error.
    QString actAndWait(const QString &unit, const QString &verb, int timeoutMs = 120000);

    static bool validVerb(const QString &verb);
    // Puertos que están escuchando y qué programa usa uno. En la simulación son inventados, para que
    // las pruebas no dependan de lo que corre en la PC donde se ejecutan.
    virtual QSet<int> listeningPorts();
    virtual QString portOwner(int port);

Q_SIGNALS:
    void actionFinished(const QString &unit, const QString &verb, bool ok, const QString &error);
    void stateUpdated(const QString &unit);
protected:
    QHash<QString, ServiceState> m_cache;
};

class SystemdBackend : public Backend {
    Q_OBJECT
public:
    using Backend::Backend;
    QString name() const override { return QStringLiteral("systemd"); }
    bool available(QString *why) override;
    ServiceState query(const QString &unit) override;
    void refresh(const QString &unit) override;
    void act(const QString &unit, const QString &verb) override;
    // Traduce un error de D-Bus/polkit a un mensaje para la persona
    static QString friendlyError(const QString &dbusName, const QString &message);
private:
    // Arma el estado a partir de las propiedades de las interfaces Unit y Service
    static ServiceState fromProps(const QString &unit, const QVariantMap &u, const QVariantMap &sv);
    void fetchProps(const QString &unit, const QString &path);
    QHash<QString, QString> m_paths;   // unidad -> ruta del objeto en D-Bus
    QSet<QString> m_inflight;          // unidades con un pedido en curso
};

class DemoBackend : public Backend {
    Q_OBJECT
public:
    explicit DemoBackend(QObject *parent = nullptr);
    QString name() const override { return QStringLiteral("demo"); }
    bool available(QString *) override { return true; }
    ServiceState query(const QString &unit) override;
    void refresh(const QString &unit) override;
    void act(const QString &unit, const QString &verb) override;
    void setState(const QString &unit, const QString &active);   // para pruebas
    QSet<int> listeningPorts() override;
    QString portOwner(int port) override;
    QSet<int> busy;            // puertos "ocupados por otro programa" (para pruebas)
private:
    QHash<QString, ServiceState> m_units;
    qint64 m_startNs = 0;
};
