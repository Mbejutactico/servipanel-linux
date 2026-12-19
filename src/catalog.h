// Catálogo de servicios de desarrollo que ServiPanel sabe reconocer.
#pragma once
#include <QList>
#include <QString>
#include <QStringList>

struct ServiceSpec {
    QString id;            // identificador corto y estable: "mariadb", "postgresql"...
    QString name;          // nombre visible
    QString kind;          // "Base de datos", "Servidor web"...
    QStringList units;     // nombres posibles de la unidad de systemd, en orden de preferencia
    QList<int> ports;      // puertos por defecto (para saber si responde)
    QString webScheme;     // "http" si tiene sentido abrirlo en el navegador
    QStringList configDirs;// carpetas de configuración habituales
};

namespace Catalog {
// Servicios conocidos
const QList<ServiceSpec> &known();
// Servicio a partir de una unidad agregada a mano por la persona ("mi-api.service")
ServiceSpec custom(const QString &unit, const QList<int> &ports = {});
// ¿Es un nombre de unidad de servicio válido y seguro? (sin rutas, espacios ni comillas)
bool validUnitName(const QString &unit);
// Normaliza "mi-api" -> "mi-api.service"; devuelve vacío si no es válido
QString normalizeUnit(const QString &unit);
}
