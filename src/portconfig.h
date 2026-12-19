// Puertos reales de cada servicio, leídos de su configuración (si se pueden leer).
#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace PortConfig {
// Analizadores (puros, probados en tests/test_core.cpp)
QList<int> parseMyCnf(const QString &text);          // MariaDB/MySQL: port= en [mysqld], [mariadb], [server]…
QList<int> parsePostgres(const QString &text);       // port = 5433
QList<int> parseApache(const QString &text);         // Listen 80 / Listen 127.0.0.1:8080 / Listen [::]:443 https
QList<int> parseNginx(const QString &text);          // listen 80; listen [::]:80; listen 127.0.0.1:8080 ssl;
QList<int> parseTomcat(const QString &text);         // <Connector port="8080" protocol="HTTP/1.1"/> (sin AJP ni comentarios)
QList<int> parseRedis(const QString &text);          // port 6379 (0 = sin TCP)
QList<int> parseMongo(const QString &text);          // net:\n  port: 27017

struct Result {
    QList<int> ports;
    QString source;      // archivo del que salió; vacío = puertos por defecto
};
// Lee los archivos de configuración habituales del servicio (por id del catálogo). Si no encuentra
// nada legible, devuelve los puertos por defecto.
Result detect(const QString &serviceId, const QList<int> &defaults, const QString &root = QString());
}
