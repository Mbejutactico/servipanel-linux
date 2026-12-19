# ServiPanel

[![CI](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml/badge.svg)](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml) [![Release](https://img.shields.io/github/v/release/Mbejutactico/servipanel-linux)](https://github.com/Mbejutactico/servipanel-linux/releases/latest)

**[Español](#español) · [English](#english)**

<p align="center"><img src="screenshots/ventana.png" alt="Ventana de ServiPanel" width="520"></p>

---

## Español

Un panel para **iniciar, detener y vigilar los servicios de desarrollo** de tu PC (bases de datos, servidores web, PHP, Tomcat…), como el panel de XAMPP pero para lo que ya instalaste con tu distro. Está hecho en **C++ y Qt 6** y habla con **systemd** directamente: es liviano (unos 45 MB de memoria) y arranca al instante.

### Funciones

- Encuentra solos los servicios instalados: **MariaDB/MySQL, PostgreSQL, Apache, Nginx, PHP-FPM, Tomcat, Redis/Valkey, MongoDB y Docker**, con los nombres de unidad de Arch, Debian/Ubuntu, Fedora y openSUSE
- Un **interruptor** por servicio para iniciarlo o detenerlo, más **Reiniciar**
- **Datos en vivo:** estado, puertos que responden (✓), memoria y CPU del servicio completo (todos sus procesos) y tiempo encendido
- **Iniciar al encender la PC**, por servicio
- **Registro** de cada servicio, que se actualiza solo
- Abrir en el navegador (servidores web y Tomcat) y abrir la carpeta de configuración
- **Sin contraseña (opcional):** una regla de polkit limitada a tu usuario, a tu sesión local y a esos servicios. No instala ningún programa propio con permisos de root.
- **Junto al reloj:** menú con un interruptor por servicio; avisa si un servicio se detiene solo
- **Agrega tus propios servicios** (tu API, un bot…), con sus puertos
- **Modo terminal:** `servipanel list`, `start`, `stop`, `status`…
- **Accesible:** todos los controles tienen nombre para lectores de pantalla y se usan con el teclado (Tab y Espacio)

### Instalación

```bash
git clone https://github.com/Mbejutactico/servipanel-linux.git
cd servipanel-linux
bash install.sh
```

El instalador compila la app (tarda menos de un minuto) y la instala para tu usuario en `~/.local/bin`. Si falta algo para compilar (C++, CMake, Qt 6), lo instala con `pacman`, `apt`, `dnf` o `zypper`.

Requisitos: Linux con **systemd** y **Qt 6.4 o más nuevo** (Arch/CachyOS, Ubuntu 24.04+, Debian 12+, Fedora 39+, openSUSE Tumbleweed).

> Si tu terminal usa **fish**, ejecuta igual `bash install.sh`.

También puedes descargar `servipanel-….tar.gz` de [Releases](https://github.com/Mbejutactico/servipanel-linux/releases/latest). Cada release lo arma GitHub Actions desde `master`, con **SHA-256** y **atestación firmada**:

```bash
sha256sum -c SHA256SUMS
gh attestation verify servipanel-*.tar.gz --repo Mbejutactico/servipanel-linux
```

### Uso

Busca **ServiPanel** en el menú de aplicaciones. Desde la terminal:

```bash
servipanel list                    # servicios instalados, estado y puertos
servipanel start mariadb           # también: stop, restart
servipanel status postgresql
servipanel enable nginx            # iniciar al encender la PC (disable para quitarlo)
servipanel logs tomcat
servipanel polkit-rule             # muestra la regla «sin contraseña», sin instalar nada
```

### Sin contraseña: qué hace exactamente

Iniciar o detener un servicio del sistema es una acción de administrador, así que normalmente se pide la contraseña. Si activas **«Iniciar y detener sin pedir contraseña»**, ServiPanel instala (pidiéndote la contraseña una vez) el archivo `/etc/polkit-1/rules.d/50-servipanel.rules`, que permite **solo**:

- a **tu usuario**,
- desde **tu sesión local activa** (no por SSH),
- **iniciar, detener y reiniciar**
- **los servicios de tu lista**.

Activar o desactivar el inicio al encender la PC sigue pidiendo contraseña. Puedes ver la regla antes con `servipanel polkit-rule`. Se quita apagando la opción o con `uninstall.sh`.

### Problemas frecuentes

| Problema | Solución |
|---|---|
| Un servicio no aparece | Puede que tu distro use otro nombre. Agrégalo con **＋ Agregar servicio** (ver nombres: `systemctl list-unit-files --type=service`) y abre un issue para sumarlo al catálogo. |
| Un servicio no inicia | Es su propia configuración: mira **Registro** (o `servipanel logs SERVICIO`). En MariaDB y PostgreSQL recién instalados, primero hay que inicializar los datos (`mariadb-install-db`, `initdb`). |
| El registro muestra pocas líneas | Tu usuario no puede leer todo el registro del sistema: `sudo usermod -aG systemd-journal $USER` y vuelve a iniciar sesión. |
| Sigue pidiendo contraseña | Si agregaste servicios después de activar la opción, toca **Actualizar** debajo de ella. |
| CPU muestra «—» | systemd no está midiendo la CPU de ese servicio (`CPUAccounting`). La memoria sí se muestra. |
| `servipanel: command not found` | Agrega `~/.local/bin` al PATH (bash/zsh: `export PATH="$HOME/.local/bin:$PATH"` · fish: `fish_add_path ~/.local/bin`). |

### Desinstalación

```bash
bash uninstall.sh
```

Quita la app, sus ajustes y la regla de polkit si la activaste. **Nunca toca tus servicios ni sus datos.**

---

## English

A panel to **start, stop and monitor the development services** on your PC (databases, web servers, PHP, Tomcat…), like the XAMPP control panel but for what you installed with your distro. Written in **C++ and Qt 6**, talking to **systemd** directly over D-Bus: lightweight (~45 MB of memory) and instant to start.

- Auto-detects **MariaDB/MySQL, PostgreSQL, Apache, Nginx, PHP-FPM, Tomcat, Redis/Valkey, MongoDB and Docker** (Arch, Debian/Ubuntu, Fedora and openSUSE unit names)
- A **switch** per service, plus restart, start-on-boot, live status, listening ports, memory/CPU of the whole service and uptime
- Auto-refreshing **logs**, open in browser, open config folder
- **Optional passwordless mode:** a polkit rule limited to your user, your local active session, start/stop/restart and the listed services — no root helper of its own
- **Tray menu** with a switch per service and a notice when a service stops on its own
- Add your **own services**; **command line** (`servipanel list|start|stop|status|logs`)
- **Accessible:** screen-reader names on every control, full keyboard use

```bash
git clone https://github.com/Mbejutactico/servipanel-linux.git
cd servipanel-linux
bash install.sh        # builds and installs to ~/.local/bin (needs systemd and Qt 6.4+)
bash uninstall.sh      # removes the app, its settings and the polkit rule; never touches your services
```

> The interface is in Spanish.

---

## Más información / More

- [Compilar y pruebas](docs/BUILDING.md) · [Compatibilidad](docs/COMPATIBILITY.md) · [Rendimiento](docs/VALIDATION.md) · [Publicar versiones](docs/RELEASING.md) · [Avisos de terceros](docs/THIRD-PARTY-NOTICES.md)
- [Reportar un problema](https://github.com/Mbejutactico/servipanel-linux/issues/new/choose)

## Licencia / License

[MIT](LICENSE)
