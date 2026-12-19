// Regla de polkit para iniciar, detener y reiniciar ciertos servicios sin contraseña.
#pragma once
#include <QString>
#include <QStringList>

namespace PolkitRule {
// Ruta donde se instala
inline const char *path() { return "/etc/polkit-1/rules.d/50-servipanel.rules"; }
// ¿Nombre de usuario seguro para escribirlo en la regla?
bool validUser(const QString &user);
// Texto de la regla. Vacío si el usuario o alguna unidad no son válidos.
// Solo permite start/stop/restart de esas unidades, para ese usuario, en una sesión local y activa.
// Activar o desactivar el inicio con la PC sigue pidiendo contraseña.
QString generate(const QString &user, QStringList units);
// Unidades que permite una regla ya instalada (lee la línea "var units = [...]")
QStringList unitsIn(const QString &ruleText);
}
