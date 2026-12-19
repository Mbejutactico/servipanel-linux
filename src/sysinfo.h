// Datos del sistema que no dependen de systemd: puertos que escuchan, CPU, textos.
#pragma once
#include <QSet>
#include <QString>

namespace SysInfo {
// Puertos TCP en estado LISTEN, a partir del texto de /proc/net/tcp o /proc/net/tcp6
QSet<int> parseListeningPorts(const QString &procNetTcp);
// Lee /proc/net/tcp y /proc/net/tcp6
QSet<int> listeningPorts();
// % del procesador completo (como el monitor del sistema): siempre entre 0 y 100
double cpuPercent(quint64 nsecBefore, quint64 nsecNow, double seconds, int ncpu);
// Memoria en texto legible: "512 KB", "84 MB", "1,2 GB"
QString humanBytes(quint64 bytes);
// Tiempo en texto: "5 s", "3 min", "2 h 5 min", "1 d 3 h"
QString humanDuration(qint64 seconds);
// Programa que escucha en un puerto, si se puede saber (solo se ven los procesos propios). Vacío si no.
QString portOwner(int port);
// Inodo del socket que escucha en un puerto, a partir del texto de /proc/net/tcp (0 si no hay)
quint64 parseListenInode(const QString &procNetTcp, int port);
// Memoria residente de un proceso (bytes) a partir de /proc/PID/status; 0 si no se puede
quint64 processRss(uint pid);
}
