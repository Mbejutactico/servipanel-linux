// Herramientas para bases de datos: prepararlas la primera vez, abrir su consola, phpMyAdmin/Adminer.
#pragma once
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace DbTools {
// ¿Este servicio (id del catálogo) tiene "preparar datos" y consola?
bool isDatabase(const QString &serviceId);
// Guion que prepara los datos la primera vez (se ejecuta como root con pkexec). Es fijo: no lleva
// nada escrito por la persona. Si los datos ya existen, no toca nada y termina con "YA".
QString prepareScript(const QString &serviceId);
// Ejecuta el guion con pkexec y espera. Devuelve "LISTO", "YA", "DEBIAN" o un error legible.
QString runPrepare(const QString &serviceId, QString *output = nullptr);
// Comando de la consola del servicio ("sudo mariadb", "sudo -u postgres psql")
QString consoleCommand(const QString &serviceId);
// Abre una terminal con un comando. Devuelve el nombre de la terminal usada, o vacío si no encontró ninguna.
QString openTerminal(const QString &command, const QString &title);
// phpMyAdmin / Adminer instalados: (nombre, URL)
QList<QPair<QString, QString>> webTools(const QString &serviceId);
}
