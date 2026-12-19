# Compilar y pruebas · Building

ServiPanel está escrito en **C++17 con Qt 6** (Core, Gui, Widgets, DBus, Network). Habla con systemd por D-Bus, sin ejecutar `systemctl`.

| Distro | Paquetes para compilar |
|---|---|
| Arch, CachyOS, Manjaro | `sudo pacman -S base-devel cmake qt6-base` |
| Ubuntu 24.04+, Debian 12+ | `sudo apt install build-essential cmake qt6-base-dev` |
| Fedora | `sudo dnf install gcc-c++ cmake qt6-qtbase-devel` |
| openSUSE | `sudo zypper install gcc-c++ cmake qt6-base-devel` |

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/servipanel --version
```

## Estructura

| Carpeta / archivo | Qué hace |
|---|---|
| `src/catalog.*` | Servicios conocidos: nombres de unidad por distro, puertos, carpetas de configuración |
| `src/backend.*` | systemd por D-Bus (estado, iniciar/detener, inicio al encender) y una simulación para pruebas |
| `src/services.*` | Qué servicios hay en esta PC (catálogo + agregados a mano) |
| `src/sysinfo.*` | Puertos que escuchan (`/proc/net/tcp`), qué programa usa un puerto, CPU, textos |
| `src/portconfig.*` | Puertos reales leídos de la configuración de cada servicio |
| `src/i18n.*` | Traducción al inglés: los textos se escriben en español con `T("…")` y la prueba `traducciones` verifica que todos tengan traducción |
| `src/polkitrule.*` | Regla «sin contraseña» y su validación |
| `src/mainwindow.*`, `switch.*`, `logdialog.*`, `icons.*` | Interfaz |
| `src/dbtools.*` | Preparar bases de datos, consola, phpMyAdmin/Adminer |
| `src/cli.*` | Modo terminal |

## Pruebas

```bash
cd build && QT_QPA_PLATFORM=offscreen ctest --output-on-failure   # núcleo + ventana con servicios simulados
SERVIPANEL_DEMO=1 ./build/servipanel polkit-rule | node tests/check-polkit-rule.js "$USER" mariadb.service
tests/fallos.sh build/servipanel                                   # systemd falso: falla, permiso denegado, colgado, desaparece (pip install dbus-next)
sudo tests/integration.sh build/servipanel                         # systemd de verdad: crea dos servicios de prueba y los borra al final
shellcheck -S warning install.sh uninstall.sh tests/*.sh
```

Variables útiles:
- `SERVIPANEL_DEMO=1`: usa servicios simulados (no toca systemd).
- `SERVIPANEL_SNAPSHOT=archivo.png`: guarda la ventana como imagen y sale.
- `SERVIPANEL_LANG=es|en`: idioma, sin importar el ajuste.

GitHub Actions ejecuta todo esto en cada cambio (`.github/workflows/ci.yml`): Ubuntu 24.04 (Qt 6.4, la mínima, con systemd real) y Arch Linux (Qt y GCC recientes), con las advertencias tratadas como errores.

Publicar una versión: ver [RELEASING.md](RELEASING.md).
