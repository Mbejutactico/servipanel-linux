// Tareas de administrador (data/servipanel-root.sh, dentro del programa). Se copia a tu carpeta temporal
// privada y se ejecuta con pkexec cada vez: no queda nada instalado con permisos de root.
#pragma once
#include <QString>
#include <QStringList>

namespace RootHelper {
// Ruta de la copia ($XDG_RUNTIME_DIR/servipanel/servipanel-root); vacío si no se pudo crear
QString path();
// Programa y argumentos: pkexec … (para las pruebas: bash directo con SERVIPANEL_NO_PKEXEC=1, o
// sudo -n con SERVIPANEL_ELEVATE=sudo)
QStringList command(const QStringList &args);
}
