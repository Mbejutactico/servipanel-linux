// Servicios que hay en esta PC: los del catálogo que están instalados más los que agregó la persona.
#pragma once
#include "backend.h"
#include "catalog.h"

struct Service {
    ServiceSpec spec;  // spec.ports ya trae los puertos leídos de la configuración, si se pudo
    QString unit;      // unidad real encontrada (ej. "mariadb.service")
    QString portSource;// archivo de donde salieron los puertos (vacío = puertos por defecto)
};

// Grupo de servicios que se inician y detienen juntos ("LAMP": Apache + MariaDB + PHP-FPM)
struct Group {
    QString name;
    QStringList units;
};

namespace Services {
// Unidades agregadas a mano: "mi-api.service|3000,3001" por línea, guardadas en los ajustes
QList<ServiceSpec> extraFromSettings();
void saveExtra(const QList<ServiceSpec> &extra);
// Instalados (orden del catálogo, después los agregados). notInstalled recibe los nombres de los que faltan.
QList<Service> resolve(Backend *b, QStringList *notInstalled = nullptr);
// Grupos guardados en los ajustes ("Nombre|a.service b.service" por línea)
QList<Group> groups();
void saveGroups(const QList<Group> &groups);
// Nombre de grupo válido: no vacío, hasta 40 caracteres, sin | ni saltos de línea
QString cleanGroupName(const QString &name);
// Orden para iniciar un grupo: bases de datos primero (orden del catálogo); para detener, al revés
QList<Service> ordered(const QList<Service> &all, const QStringList &units, bool forStop);
// Puertos de un servicio que ya están ocupados (por otro programa, si el servicio no está activo)
QList<int> busyPorts(const Service &s, const QSet<int> &listening);
// Busca por id ("mariadb"), por unidad ("mariadb.service") o por unidad sin ".service"
const Service *find(const QList<Service> &list, const QString &key);
}
