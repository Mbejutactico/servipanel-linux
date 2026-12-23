# ServiPanel

[![CI](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml/badge.svg)](https://github.com/Mbejutactico/servipanel-linux/actions/workflows/ci.yml) [![Release](https://img.shields.io/github/v/release/Mbejutactico/servipanel-linux)](https://github.com/Mbejutactico/servipanel-linux/releases/latest)

**[Español](#español) · [English](#english)**

<p align="center"><img src="screenshots/ventana.png" alt="Ventana de ServiPanel" width="520"></p>

<p align="center">
<img src="screenshots/contenedores.png" alt="Contenedores de Docker junto a los servicios y el motivo de un fallo en la tarjeta" width="430">
<img src="screenshots/sitios.png" alt="Sitios locales con HTTPS" width="430">
</p>
<p align="center"><img src="screenshots/registro.png" alt="Registro con búsqueda y filtros" width="700"></p>

---

## Español

Un panel para **iniciar, detener y vigilar los servicios de desarrollo** de tu PC (bases de datos, servidores web, PHP, Tomcat…) **y tus contenedores de Docker**, y para abrir tus proyectos como **https://miproyecto.test** con candado. Es como el panel de XAMPP, pero para lo que ya instalaste con tu distro. Está hecho en **C++ y Qt 6** y habla con **systemd** directamente: es liviano (unos 45 MB de memoria) y arranca al instante.

### Funciones

- Encuentra solos los servicios instalados: **MariaDB/MySQL, PostgreSQL, Apache, Nginx, Caddy, PHP-FPM, Tomcat, Redis/Valkey, MongoDB y Docker**, con los nombres de unidad de Arch, Debian/Ubuntu, Fedora y openSUSE
- **Contenedores de Docker junto a los servicios** (también Docker Desktop y Podman: usa el mismo Docker que el comando `docker`): iniciar, detener y reiniciar, sus puertos, el proyecto de Docker Compose, su registro, abrirlos en el navegador y una terminal dentro. Si Docker está detenido no lo enciende por su cuenta
- **Sitios locales con HTTPS:** `https://miproyecto.test` con candado y sin avisos del navegador, apuntando a un puerto (tu app, Apache, Tomcat, un contenedor…) o a una carpeta, con PHP si quieres. Ver [qué hace exactamente](#sitios-test-qué-hace-exactamente)
- Un **interruptor** por servicio para iniciarlo o detenerlo, más **Reiniciar** e **Iniciar al encender la PC**
- **Grupos con «Iniciar todos»:** por ejemplo LAMP = Apache + MariaDB + PHP-FPM, con un clic (también desde el reloj y la terminal)
- **Datos en vivo:** estado, memoria y CPU del servicio completo (todos sus procesos) y tiempo encendido
- **Puertos reales**, leídos de la configuración de cada servicio, con ✓ si responden
- **Aviso de puerto ocupado** antes de iniciar, diciendo qué programa lo usa si se puede saber
- **Bases de datos:**
  - **preparar los datos la primera vez** (el error más común en Arch);
  - abrir la consola;
  - abrir phpMyAdmin o Adminer.
- **Por qué falló, en la tarjeta:** si un servicio o un contenedor falla, muestra su último error sin tener que abrir el registro
- **Registro** que se actualiza solo, **con búsqueda** (sin importar acentos ni mayúsculas: «nandu» encuentra «ñandú»), **solo las líneas que coinciden**, **solo errores o avisos**, desde cuándo (última hora, hoy, desde que encendiste la PC) y colores por gravedad
- Abrir en el navegador y abrir la carpeta de configuración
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

**En Arch, CachyOS o Manjaro**, cada release trae su `PKGBUILD` (y cuando esté en AUR: `yay -S servipanel`):

```bash
mkdir servipanel-pkg && cd servipanel-pkg
gh release download --repo Mbejutactico/servipanel-linux --pattern PKGBUILD --pattern servipanel.install
makepkg -si
```

Si antes lo instalaste con `install.sh`, desinstala esa copia primero (`bash uninstall.sh`): si no, quedan dos y se abre la de tu carpeta personal.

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
servipanel logs tomcat --errores    # también: --avisos, --buscar TEXTO, --desde hora|hoy|arranque
servipanel containers              # contenedores de Docker
servipanel container stop mi-app   # también: start, restart, logs
servipanel sites add tienda 8080           # https://tienda.test → tu app en el puerto 8080
servipanel sites add blog ~/web/blog --php # https://blog.test → una carpeta, con PHP
servipanel sites                   # los sitios y su estado (remove NOMBRE para quitar uno)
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

### Sitios .test: qué hace exactamente

Abre **🔒 Sitios .test**, toca **＋ Agregar sitio…**, elige el nombre y a dónde apunta. La primera vez te pide la contraseña para dejar todo listo:

- **Certificado de desarrollo:** ServiPanel crea con tu usuario una autoridad propia (en `~/.local/share/servipanel/sitios`). **Solo puede firmar nombres `.test`** (restricción de nombres), así que aunque alguien la copiara no le serviría para hacerse pasar por otros sitios. Se agrega a los certificados del sistema y, si está `certutil`, a Firefox y Chrome.
- **Caddy** atiende los sitios como un servicio del sistema (`servipanel-sitios`) que **corre con tu usuario**, con permiso solo para usar el puerto 443. Si el sitio es una carpeta con PHP, `servipanel-php` (php-fpm) también corre con tu usuario: lee tus proyectos sin tocar permisos.
- Los nombres se agregan a **`/etc/hosts`**, dentro de un bloque marcado.
- No ocupa el puerto 80: no choca con Apache ni Nginx. El 443 sí lo necesita: si otro programa lo usa, te avisa.

Las tareas de administrador las hace `data/servipanel-root.sh` (va dentro del programa), con la ventanita de contraseña del sistema. Vuelve a validar todo (nombres, puertos, carpetas, que los certificados sean tuyos) y no queda instalado. Al quitar el último sitio se quita todo; `uninstall.sh` y el paquete de AUR también lo quitan al desinstalar.

### Problemas frecuentes

| Problema | Solución |
|---|---|
| Un servicio no aparece | Puede que tu distro use otro nombre. Agrégalo con **＋ Agregar servicio** (ver nombres: `systemctl list-unit-files --type=service`) y abre un issue para sumarlo al catálogo. |
| MariaDB o PostgreSQL recién instalados no inician | Falta preparar los datos: en su tarjeta aparece **Preparar** (o `servipanel prepare mariadb`). |
| Un servicio no inicia | Es su propia configuración: mira **Registro** (o `servipanel logs SERVICIO`). Si avisa de un **puerto ocupado**, detén el otro programa o cambia el puerto. |
| El registro muestra pocas líneas | Tu usuario no puede leer todo el registro del sistema: `sudo usermod -aG systemd-journal $USER` y vuelve a iniciar sesión. |
| Sigue pidiendo contraseña | Si agregaste servicios después de activar la opción, toca **Actualizar** debajo de ella. |
| El puerto que muestra no es el que uso | Pasa el mouse sobre el puerto: dice de qué archivo lo leyó. Si tu configuración está en otro archivo, agrega el servicio a mano con su puerto. |
| No aparecen mis contenedores | ServiPanel muestra los del mismo Docker que usa `docker ps` (el título dice cuál: Docker, Docker Desktop, Podman). Con **Docker Desktop**, tiene que estar abierto. Con el Docker del sistema, tu usuario tiene que poder usarlo: `sudo usermod -aG docker $USER` y vuelve a iniciar sesión (ese grupo equivale a ser administrador). Con Docker sin root o Podman, ServiPanel usa su socket solo. |
| Docker está detenido y no lo enciende | Es a propósito: si Docker está apagado, ServiPanel no toca su socket (eso lo encendería solo). Enciéndelo con su interruptor. |
| El navegador avisa que el sitio .test no es seguro | Ciérralo y ábrelo (lee los certificados al abrir). Firefox y Chrome instalados como Flatpak o Snap usan los suyos: agrega a mano `~/.local/share/servipanel/sitios/ca.crt`. Si falta `certutil`, instala `nss` (Arch) o `libnss3-tools` (Ubuntu). |
| El sitio .test dice que tu servidor no responde (error 502) | El sitio está bien, pero no hay nada encendido en su puerto: enciende tu servidor y recarga. `servipanel sites` muestra cuáles no responden. |
| No veo el candado | Los navegadores nuevos lo cambiaron: Chrome y Brave muestran un ícono de dos controles, y Firefox un escudo con un tilde. Si no aparece «No es seguro», la conexión está bien. |
| Los sitios no inician | Probablemente otro programa usa el puerto 443 (Apache o Nginx con HTTPS, o el Caddy del paquete). Mira la tarjeta **Sitios locales**: dice el motivo. |
| CPU muestra «—» | systemd no está midiendo la CPU de ese servicio (`CPUAccounting`). La memoria sí se muestra. |
| `servipanel: command not found` | Agrega `~/.local/bin` al PATH (bash/zsh: `export PATH="$HOME/.local/bin:$PATH"` · fish: `fish_add_path ~/.local/bin`). |

### Desinstalación

```bash
bash uninstall.sh
```

Quita la app, sus ajustes, la regla de polkit si la activaste y los sitios locales si los usaste (su servicio, sus nombres de `/etc/hosts` y la autoridad del sistema). **Nunca toca tus servicios, tus proyectos ni sus datos.** Con el paquete de AUR: `sudo pacman -R servipanel` hace lo mismo.

---

## English

A panel to **start, stop and monitor the development services** on your PC (databases, web servers, PHP, Tomcat…) **and your Docker containers**, and to open your projects as **https://myproject.test** with the padlock. Like the XAMPP control panel, but for what you installed with your distro. Written in **C++ and Qt 6**, talking to **systemd** directly over D-Bus: lightweight (~45 MB of memory), instant to start, and it never freezes even if systemd is slow.

- Auto-detects **MariaDB/MySQL, PostgreSQL, Apache, Nginx, Caddy, PHP-FPM, Tomcat, Redis/Valkey, MongoDB and Docker**
- **Docker containers next to the services** (Podman too): start/stop/restart, ports, Compose project, logs, open in the browser, a terminal inside. It never wakes a stopped Docker up
- **Local HTTPS sites:** `https://myproject.test`, trusted by your browser, pointing to a port or a folder (with PHP). Its own development CA can only sign `.test` names; Caddy and php-fpm run as **your user** with only the right to bind port 443; names go to `/etc/hosts`
- **Why it failed, on the card:** the last error line of a failed service or container
- **Logs with search** (accent- and case-insensitive), "only matching lines", errors/warnings only, time range and colors by severity
- Per-service switch, restart, start on boot, live status, whole-service memory/CPU and uptime
- **AUR `PKGBUILD`** attached to every release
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
