// Contenedores de Docker (o de Podman, que entiende la misma API), por su socket local.
// No usa el comando docker: habla HTTP por el socket, sin esperar (la ventana nunca se congela).
#pragma once
#include "logs.h"
#include <QHash>
#include <QList>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>
class QLocalSocket;
class QTimer;

struct PortMap {
    int privatePort = 0;   // puerto dentro del contenedor
    int publicPort = 0;    // puerto en tu PC (0 = no publicado)
    QString type;          // tcp, udp
};

struct Container {
    QString id, name, image, state, status;   // state: running, exited, created, paused, restarting, dead
    QString project;                          // proyecto de Docker Compose (si tiene)
    QList<PortMap> ports;
    int exitCode = -1;                        // de "Exited (3) hace 5 min"; -1 = no se sabe
    bool running() const { return state == QLatin1String("running") || state == QLatin1String("restarting"); }
    bool paused() const { return state == QLatin1String("paused"); }
    // Terminó con error. 130, 137 y 143 son las señales de detenerlo (Ctrl+C, docker stop que tuvo que
    // forzar, docker stop): eso es detenerlo, no un fallo.
    bool failedExit() const { return exitCode > 0 && exitCode != 130 && exitCode != 137 && exitCode != 143; }
    QList<int> publishedPorts() const;        // puertos TCP de tu PC, sin repetir
};

namespace DockerApi {
// Respuesta HTTP completa (status, encabezados en minúsculas y cuerpo; entiende "chunked").
// false si está incompleta o no es HTTP.
bool parseResponse(const QByteArray &raw, int *status, QByteArray *body, QHash<QByteArray, QByteArray> *headers = nullptr);
QList<Container> parseContainers(const QByteArray &json);
// Registro de un contenedor (con timestamps=1). multiplexed: el formato de Docker que separa
// stdout y stderr (contenedores sin terminal); lo de stderr sale como aviso.
QList<LogLine> parseLogs(const QByteArray &body, bool multiplexed);
// Texto de error que devuelve Docker ({"message": "..."})
QString errorMessage(const QByteArray &body);
// Nombre o id seguro para usar en la dirección de la API
bool validRef(const QString &ref);
}

class Docker : public QObject {
    Q_OBJECT
public:
    enum class Status { Unknown, Ok, NoSocket, NoPermission, Stopped, Error };
    using Reply = std::function<void(int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &headers,
                                     const QString &error)>;

    explicit Docker(QObject *parent = nullptr);
    // Socket a usar, el mismo que el comando docker: SERVIPANEL_DOCKER_SOCKET, DOCKER_HOST (unix://),
    // el contexto actual (DOCKER_CONTEXT o el de ~/.docker/config.json: así anda con Docker Desktop),
    // /var/run/docker.sock, Docker sin root ($XDG_RUNTIME_DIR/docker.sock) o Podman
    static QString findSocket();
    // Dirección del contexto de Docker elegido ("" si es el de siempre o no hay)
    static QString contextSocket();
    // "Docker Desktop", "Podman", "Docker sin root" o "Docker"
    QString engineName() const;
    QString socketPath() const { return m_socket; }
    bool demo() const { return m_demo; }
    // Con Docker detenido no se toca el socket: si está docker.socket, conectarse lo encendería solo
    void setDockerRunning(bool running);
    // Pide la lista (sin esperar); al llegar emite updated()
    void refresh();
    // Lo que llama la ventana en cada vuelta. Si Docker avisa los cambios (eventos), casi no pregunta:
    // solo cuando algo cambió y, por las dudas, cada 2 minutos. Si no, pregunta cada vez (como refresh()).
    void poll();
    bool listening() const { return m_eventsUp; }     // ¿llegan los eventos de Docker?
    int requests() const { return m_requests; }        // pedidos de la lista hechos (para pruebas)
    Status status() const { return m_status; }
    QString statusText() const;          // explicación para la persona si no se pudo leer
    QList<Container> containers() const { return m_containers; }
    const Container *find(const QString &key) const;   // por nombre o por el comienzo del id
    // start, stop, restart. Termina con actionFinished.
    void act(const QString &id, const QString &verb);
    // Registro: últimas "tail" líneas, o desde un momento (segundos desde 1970) si since > 0
    void logs(const QString &id, int tail, qint64 since, std::function<void(const QList<LogLine> &, const QString &error)> done);
    // Para el modo terminal
    bool refreshAndWait(int timeoutMs = 5000);
    QString actAndWait(const QString &id, const QString &verb, int timeoutMs = 60000);
    void request(const QByteArray &method, const QString &path, Reply done, int timeoutMs = 8000);

Q_SIGNALS:
    void updated();
    void actionFinished(const QString &id, const QString &verb, bool ok, const QString &error);

private:
    void demoInit();
    void startEvents();
    void stopEvents();
    QString m_socket;
    bool m_demo = false;
    bool m_dockerRunning = true;
    bool m_inflight = false;
    Status m_status = Status::Unknown;
    QString m_error;
    QList<Container> m_containers;
    // Eventos: una conexión que queda abierta y Docker escribe cuando algo cambia
    QPointer<QLocalSocket> m_events;
    bool m_eventsUp = false;
    QByteArray m_eventsBuf;
    QTimer *m_debounce = nullptr;           // varios eventos seguidos = un solo pedido
    QElapsedTimer m_lastRefresh, m_lastTry;
    int m_requests = 0;
};
