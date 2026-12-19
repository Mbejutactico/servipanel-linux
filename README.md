# ServiPanel

[![CI](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml/badge.svg)](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml) [![Release](https://img.shields.io/github/v/release/Mbejutactico/servipanel-linux)](https://github.com/Mbejutactico/servipanel-linux/releases/latest)

**[Español](#español) · [English](#english)**

<p align="center"><img src="screenshots/ventana.png" alt="Ventana de ServiPanel" width="520"></p>

---

## Español

Un panel para **iniciar, detener y vigilar los servicios de desarrollo** de tu PC (bases de datos, servidores web, PHP, Tomcat…), como el panel de XAMPP pero para lo que ya instalaste con tu distro. Está hecho en **C++ y Qt 6** y habla con **systemd** directamente: es liviano (unos 45 MB de memoria) y arranca al instante.

### Funciones

- Encuentra solos los servicios instalados: **MariaDB/MySQL, PostgreSQL, Apache, Nginx, PHP-FPM, Tomcat, Redis/Valkey, MongoDB y Docker**, con los nombres de unidad de Arch, Debian/Ubuntu, Fedora y openSUSE
- Un **interruptor** por servicio para iniciarlo o detenerlo, más **Reiniciar** e **Iniciar al encender la PC**
- **Grupos con «Iniciar todos»:** por ejemplo LAMP = Apache + MariaDB + PHP-FPM, con un clic (también desde el reloj y la terminal)
- **Datos en vivo:** estado, memoria y CPU del servicio completo (todos sus procesos) y tiempo encendido
- **Puertos reales**, leídos de la configuración de cada servicio, con ✓ si responden
- **Aviso de puerto ocupado** antes de iniciar, diciendo qué programa lo usa si se puede saber
- **Bases de datos:**
  - **preparar los datos la primera vez** (el error más común en Arch);
  - abrir la consola;
  - abrir phpMyAdmin o Adminer.
- **Registro** de cada servicio, que se actualiza solo; abrir en el navegador y abrir la carpeta de configuración
- **Sin contraseña (opcional):** una regla de polkit limitada a tu usuario, a tu sesión local y a esos servicios. No instala ningún programa propio con permisos de root.
- **Junto al reloj:** se puede abrir al iniciar sesión; menú con interruptores por servicio y por grupo; avisa si un servicio se detiene solo
- **No se congela** aunque systemd tarde en responder
- **Agrega tus propios servicios** (tu API, un bot…), con sus puertos
- **Modo terminal** e interfaz en **español o inglés**
- **Accesible:** todos los controles tienen nombre para lectores de pantalla y se usan con el teclado (Tab y Espacio)

### Instalación

**Desde un release** (recomendado: trae el programa ya compilado y firmado). Descarga `servipanel-…-x86_64.tar.gz` de [Releases](https://github.com/Mbejutactico/servipanel-linux/releases/latest):

```bash
tar xzf servipanel-*-x86_64.tar.gz
cd servipanel-*/
bash install.sh
```

**Desde el código:**

```bash
git clone https://github.com/Mbejutactico/servipanel-linux.git
cd servipanel-linux
bash install.sh
```

Si no hay programa ya compilado, o no funciona en tu distro, `install.sh` lo compila (menos de un minuto) e instala lo necesario con `pacman`, `apt`, `dnf` o `zypper`. Todo queda para tu usuario en `~/.local/bin`.

Requisitos: Linux con **systemd** y **Qt 6.4 o más nuevo** (Arch/CachyOS, Ubuntu 24.04+, Debian 12+, Fedora 39+, openSUSE Tumbleweed). El programa ya compilado funciona en Arch/CachyOS, Fedora 40+ y Ubuntu 24.04+.

> Si tu terminal usa **fish**, ejecuta igual `bash install.sh`.

Cada release lo arma GitHub Actions desde `master`, con **SHA-256** y **atestación firmada**:

```bash
sha256sum -c SHA256SUMS --ignore-missing
gh attestation verify servipanel-*-x86_64.tar.gz --repo Mbejutactico/servipanel-linux
```

### Uso

Busca **ServiPanel** en el menú de aplicaciones. Desde la terminal:

```bash
servipanel list                    # servicios instalados, estado y puertos
servipanel start mariadb           # también: stop, restart (--forzar si el puerto está ocupado)
servipanel status postgresql
servipanel enable nginx            # iniciar al encender la PC (disable para quitarlo)
servipanel logs tomcat
servipanel group start LAMP        # grupos creados en la ventana
servipanel prepare mariadb         # preparar los datos la primera vez
servipanel console postgresql      # abrir la consola de la base de datos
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
| MariaDB o PostgreSQL recién instalados no inician | Falta preparar los datos: en su tarjeta aparece **Preparar** (o `servipanel prepare mariadb`). |
| Un servicio no inicia | Es su propia configuración: mira **Registro** (o `servipanel logs SERVICIO`). Si avisa de un **puerto ocupado**, detén el otro programa o cambia el puerto. |
| El registro muestra pocas líneas | Tu usuario no puede leer todo el registro del sistema: `sudo usermod -aG systemd-journal $USER` y vuelve a iniciar sesión. |
| Sigue pidiendo contraseña | Si agregaste servicios después de activar la opción, toca **Actualizar** debajo de ella. |
| El puerto que muestra no es el que uso | Pasa el mouse sobre el puerto: dice de qué archivo lo leyó. Si tu configuración está en otro archivo, agrega el servicio a mano con su puerto. |
| CPU muestra «—» | systemd no está midiendo la CPU de ese servicio (`CPUAccounting`). La memoria sí se muestra. |
| `servipanel: command not found` | Agrega `~/.local/bin` al PATH (bash/zsh: `export PATH="$HOME/.local/bin:$PATH"` · fish: `fish_add_path ~/.local/bin`). |

### Desinstalación

```bash
bash uninstall.sh
```

Quita la app, sus ajustes y la regla de polkit si la activaste. **Nunca toca tus servicios ni sus datos.**

---

## English

A panel to **start, stop and monitor the development services** on your PC (databases, web servers, PHP, Tomcat…), like the XAMPP control panel but for what you installed with your distro. Written in **C++ and Qt 6**, talking to **systemd** directly over D-Bus: lightweight (~45 MB of memory), instant to start, and it never freezes even if systemd is slow.

- Auto-detects **MariaDB/MySQL, PostgreSQL, Apache, Nginx, PHP-FPM, Tomcat, Redis/Valkey, MongoDB and Docker**
- Per-service switch, restart, start on boot, live status, whole-service memory/CPU and uptime
- **Real ports** read from each service's configuration, plus a **port-in-use warning** before starting
- **Groups** ("Start all", e.g. LAMP), from the window, the tray and the command line
- **Databases:** first-time data setup (`mariadb-install-db` / `initdb`), console, phpMyAdmin/Adminer
- Optional **passwordless** mode via a polkit rule limited to your user, local active session, start/stop/restart and the listed services — no root helper of its own
- **Open on login** in the tray, notifications when a service stops on its own
- Your **own services**, **command line**, **Spanish and English** UI, **accessible** (screen-reader names, full keyboard use)

```bash
tar xzf servipanel-*-x86_64.tar.gz && cd servipanel-*/ && bash install.sh   # prebuilt binary from Releases
# or: git clone https://github.com/Mbejutactico/servipanel-linux.git && cd servipanel-linux && bash install.sh
bash uninstall.sh      # removes the app, its settings and the polkit rule; never touches your services
```


---

## Más información / More

- [Compilar y pruebas](docs/BUILDING.md) · [Compatibilidad](docs/COMPATIBILITY.md) · [Rendimiento](docs/VALIDATION.md) · [Publicar versiones](docs/RELEASING.md) · [Avisos de terceros](docs/THIRD-PARTY-NOTICES.md)
- [Reportar un problema](https://github.com/Mbejutactico/servipanel-linux/issues/new/choose)

## Licencia / License

[MIT](LICENSE)
