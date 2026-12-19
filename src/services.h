// Servicios que hay en esta PC: los del catálogo que están instalados más los que agregó la persona.
#pragma once
#include "backend.h"
#include "catalog.h"

struct Service {
    ServiceSpec spec;
    QString unit;      // unidad real encontrada (ej. "mariadb.service")
};

namespace Services {
// Unidades agregadas a mano: "mi-api.service|3000,3001" por línea, guardadas en los ajustes
QList<ServiceSpec> extraFromSettings();
void saveExtra(const QList<ServiceSpec> &extra);
// Instalados (orden del catálogo, después los agregados). notInstalled recibe los nombres de los que faltan.
QList<Service> resolve(Backend *b, QStringList *notInstalled = nullptr);
// Busca por id ("mariadb"), por unidad ("mariadb.service") o por unidad sin ".service"
const Service *find(const QList<Service> &list, const QString &key);
}
