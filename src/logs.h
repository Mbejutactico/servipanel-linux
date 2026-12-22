// Líneas de registro (del registro del sistema o de un contenedor), filtros y búsqueda.
#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

struct LogLine {
    qint64 usec = 0;          // momento (µs desde 1970, UTC); 0 = desconocido
    int priority = 6;         // 0 emergencia … 3 error, 4 aviso, 5 nota, 6 info, 7 depuración
    QString source;           // "mariadbd[1234]"
    QString text;
    bool fromSystemd = false; // mensajes de systemd sobre el servicio ("Starting…", "Failed…")
    bool starting = false;    // systemd empezó a iniciar el servicio (separa un intento del anterior)
};

namespace Logs {
enum class Range { Last, Hour, Today, Boot };      // últimas líneas, última hora, hoy, desde que encendiste la PC
enum class Level { All, Warnings, Errors };

// Salida de "journalctl -o json" (un objeto por línea)
QList<LogLine> parseJournal(const QByteArray &json);
// Programa journalctl (SERVIPANEL_JOURNALCTL lo reemplaza en las pruebas)
QString journalctl();
// Argumentos de journalctl para un servicio
QStringList journalArgs(const QString &unit, Range range, Level level, int lines = 400);
// "2026-12-22 11:30:05  mariadbd[1234]: texto" (hora local)
QString format(const LogLine &l);
// ¿La línea contiene el texto? (sin distinguir mayúsculas ni acentos: "nandu" encuentra "ñandú")
bool matches(const LogLine &l, const QString &needle);
QString fold(const QString &s);
// Por qué falló el último intento: el último error del propio servicio (no los mensajes de systemd)
QString failureReason(const QList<LogLine> &lines);
}
