# Compilar y pruebas · Building

ServiPanel está escrito en **C++17 con Qt 6** (Core, Gui, Widgets, DBus, Network). Habla con systemd por D-Bus, sin ejecutar `systemctl`, y con Docker por su socket. Para los sitios `.test` usa `openssl`, Caddy y, si hay sitios con PHP, php-fpm.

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
| `src/docker.*` | Contenedores: la API de Docker (o Podman) por su socket, sin el comando `docker` |
| `src/logs.*` | Líneas del registro (journal en JSON y Docker), búsqueda sin acentos y el motivo de un fallo |
| `src/sites.*` | Sitios `.test`: certificados con `openssl` (autoridad limitada a `.test`), lista de sitios, Caddy y php-fpm |
| `src/roothelper.*`, `data/servipanel-root.sh` | Tareas de administrador de los sitios (pkexec): Caddyfile, servicios, `/etc/hosts`, certificados del sistema |
| `src/mainwindow.*`, `switch.*`, `logdialog.*`, `sitesdialog.*`, `icons.*` | Interfaz |
| `src/dbtools.*` | Preparar bases de datos, consola, phpMyAdmin/Adminer |
| `src/cli.*` | Modo terminal |

## Pruebas

```bash
cd build && QT_QPA_PLATFORM=offscreen ctest --output-on-failure   # núcleo + ventana con servicios simulados
SERVIPANEL_DEMO=1 ./build/servipanel polkit-rule | node tests/check-polkit-rule.js "$USER" mariadb.service
tests/fallos.sh build/servipanel                                   # systemd falso: falla, permiso denegado, colgado, desaparece (pip install dbus-next)
sudo tests/integration.sh build/servipanel                         # systemd de verdad: crea dos servicios de prueba y los borra al final
bash tests/root-helper.sh                                          # el ayudante de administrador, en una carpeta que hace de / (también va en ctest)
tests/e2e.sh build/servipanel                                      # SOLO en CI: Docker, sitios .test, Caddy y PHP de verdad (cambia /etc/hosts)
shellcheck -S warning install.sh uninstall.sh tests/*.sh
```

Variables útiles:
- `SERVIPANEL_DEMO=1`: usa servicios simulados (no toca systemd).
- `SERVIPANEL_SNAPSHOT=archivo.png`: guarda la ventana como imagen y sale.
- `SERVIPANEL_LANG=es|en`: idioma, sin importar el ajuste.
- `SERVIPANEL_DOCKER_SOCKET=/ruta/docker.sock`: otro socket de Docker o Podman.
- `SERVIPANEL_JOURNALCTL=programa`: otro journalctl (las pruebas usan `tests/fake-journalctl`).
- `SERVIPANEL_ROOT=/carpeta` y `SERVIPANEL_NO_PKEXEC=1`: el ayudante trabaja dentro de esa carpeta, sin root (pruebas).

GitHub Actions ejecuta todo esto en cada cambio (`.github/workflows/ci.yml`): Ubuntu 24.04 (Qt 6.4, la mínima, con systemd, Docker, Caddy y PHP de verdad) y Arch Linux (Qt y GCC recientes, y el paquete de AUR armado con `makepkg`, instalado, abierto y desinstalado), con las advertencias tratadas como errores.

Publicar una versión: ver [RELEASING.md](RELEASING.md).
