# Compatibilidad · Compatibility

## Sistemas

Necesita **systemd** y **Qt 6.4 o más nuevo**. Probado en el CI con Ubuntu 24.04 (Qt 6.4) y Arch Linux (Qt actual), y en CachyOS con KDE Plasma. Funciona en Wayland y X11.

El **programa ya compilado** del release se arma en Ubuntu 24.04 (glibc 2.39, Qt 6.4): funciona en Arch/CachyOS, Fedora 40+, Ubuntu 24.04+ y Debian 13+. En sistemas más viejos, `install.sh` lo compila solo.

## Servicios del catálogo

Para cada servicio se usa el primer nombre de unidad que exista:

| Servicio | Unidades que busca | Puertos |
|---|---|---|
| MariaDB / MySQL | `mariadb`, `mysqld`, `mysql` | 3306 |
| PostgreSQL | `postgresql` | 5432 |
| Apache | `httpd` (Arch, Fedora), `apache2` (Debian/Ubuntu) | 80, 443 |
| Nginx | `nginx` | 80, 443 |
| PHP-FPM | `php-fpm`, `php8.4-fpm` … `php8.1-fpm` | (socket) |
| Apache Tomcat | `tomcat11`, `tomcat10`, `tomcat9`, `tomcat` | 8080 |
| Redis / Valkey | `valkey`, `redis`, `redis-server` | 6379 |
| MongoDB | `mongodb`, `mongod` | 27017 |
| Docker | `docker` | — |
| Caddy | `caddy` | 80, 443 |
| Sitios locales (HTTPS) | `servipanel-sitios` (lo crea ServiPanel) | 443 |

Si tu servicio usa otro nombre u otro puerto, agrégalo con **＋ Agregar servicio** y abre un issue para sumarlo al catálogo.

**Tomcat descargado de tomcat.apache.org** (no instalado con la distro) no tiene unidad de systemd: para ese caso está [Tomcat Control](https://github.com/Mbejutactico/tomcat-gui-linux).

## Puertos reales

ServiPanel lee el puerto de la configuración de cada servicio. Si no puede leerla, usa el de fábrica. Pasando el mouse sobre el puerto, dice de qué archivo salió.

| Servicio | Archivos que lee |
|---|---|
| MariaDB / MySQL | `/etc/my.cnf`, `/etc/my.cnf.d/*.cnf`, `/etc/mysql/my.cnf`, `/etc/mysql/mariadb.cnf`, `/etc/mysql/conf.d/*.cnf`, `/etc/mysql/mariadb.conf.d/*.cnf` (`port=` en `[mysqld]`, `[mariadb]`, `[server]`…; vale el último) |
| PostgreSQL | `/var/lib/postgres/data/postgresql.conf` (Arch; normalmente solo lo puede leer el usuario `postgres`), `/var/lib/pgsql/data/…`, `/etc/postgresql/*/main/postgresql.conf` |
| Apache | `/etc/httpd/conf/httpd.conf`, `/etc/httpd/conf.d/*.conf`, `/etc/apache2/ports.conf` (`Listen`) |
| Nginx | `/etc/nginx/nginx.conf`, `conf.d/*.conf`, `sites-enabled/*`, `http.d/*.conf` (`listen`) |
| Tomcat | `/etc/tomcat{11,10,9,}/server.xml` (conector HTTP, sin AJP ni comentarios) |
| Redis / Valkey | `/etc/valkey/valkey.conf`, `/etc/redis/redis.conf`, `/etc/redis.conf` |
| MongoDB | `/etc/mongodb.conf`, `/etc/mongod.conf` (`net: port:`) |

## Contenedores

ServiPanel habla con la **API de Docker** por su socket (no usa el comando `docker`), y elige **el mismo Docker que el comando `docker`**. Lo busca en este orden: `SERVIPANEL_DOCKER_SOCKET`, `DOCKER_HOST` (`unix://…`), el **contexto actual** (`DOCKER_CONTEXT` o `currentContext` de `~/.docker/config.json`, por ejemplo `desktop-linux` de **Docker Desktop**), `/var/run/docker.sock`, Docker sin root (`$XDG_RUNTIME_DIR/docker.sock`) y **Podman** (`$XDG_RUNTIME_DIR/podman/podman.sock` o `/run/podman/podman.sock`, que entiende la misma API). Probado con Docker 29 (en el CI y a mano).

- Para el Docker del sistema, tu usuario tiene que estar en el grupo `docker`.
- Los cambios llegan por los **eventos de Docker** (`/events`): no se pregunta la lista cada vuelta, solo cuando algo cambia (y cada 2 minutos por las dudas).
- Si `docker.service` está detenido, ServiPanel **no toca el socket**: con `docker.socket` activo, conectarse lo encendería solo.
- Un contenedor detenido con `docker stop` termina con el código 137 o 143: eso cuenta como «detenido», no como fallo.

## Sitios .test

- **Caddy 2.6 o más nuevo** (Ubuntu 24.04 trae 2.6; Arch, la versión actual). Probado en el CI con Caddy, systemd y PHP de verdad.
- **php-fpm** solo para los sitios con PHP. Se usa el de la distro (`php-fpm` en Arch, `php-fpm8.3` en Ubuntu…), con un grupo propio que corre con tu usuario.
- **Certificados del sistema:** Arch (`/etc/ca-certificates/trust-source/anchors` + `update-ca-trust`), Fedora (`/etc/pki/ca-trust/source/anchors`), Debian/Ubuntu (`/usr/local/share/ca-certificates` + `update-ca-certificates`) y openSUSE (`/usr/share/pki/trust/anchors`). En Arch y Fedora, Firefox y Chromium usan esos certificados.
- **Navegadores:** si está `certutil` (paquete `nss` o `libnss3-tools`), la autoridad también se agrega a Chrome/Chromium (`~/.pki/nssdb`, o `~/.local/share/pki/nssdb` desde la versión 146) y a cada perfil de Firefox (`~/.mozilla/firefox`, o `~/.config/mozilla/firefox` desde la 147), también el de Snap y el de Flatpak. Se revisa cada vez que cambias los sitios, así que sirve para un navegador instalado después. Chrome en Flatpak usa sus propios certificados.
- **Nombres:** van a `/etc/hosts`, que respetan todos los navegadores y programas.
- El puerto **443** tiene que estar libre. Apache o Nginx con HTTPS, o el Caddy del paquete encendido, lo ocupan: ServiPanel avisa al guardar un sitio y la tarjeta muestra el motivo si no inicia.

## Preparar bases de datos

En Arch/CachyOS, MariaDB y PostgreSQL recién instalados no inician hasta que se crean sus datos. **Preparar** (o `servipanel prepare`) ejecuta con `pkexec` lo que indica la guía de Arch. Antes comprueba si ya existen; si existen, no toca nada.

- MariaDB: `mariadb-install-db --user=mysql --basedir=/usr --datadir=/var/lib/mysql` (si no existe `/var/lib/mysql/mysql`).
- PostgreSQL: `initdb` en `/var/lib/postgres/data` como usuario `postgres` (si no existe `PG_VERSION`). En Fedora usa `postgresql-setup --initdb`. En Debian/Ubuntu el paquete ya lo hace, así que no se toca.

## Notas
- **Memoria y CPU** son del servicio completo (todos sus procesos, por cgroup), no solo del proceso principal. Si systemd no mide la CPU de ese servicio (`CPUAccounting`), se muestra «—».
- **Registro:** para ver el registro completo de servicios del sistema, tu usuario debe estar en `systemd-journal` (o `wheel`/`adm`, según la distro). Se lee con `journalctl -o json`, así que se ven los niveles (error, aviso) aunque el servicio no los escriba en el texto.
- **Sin contraseña:** necesita polkit con reglas JavaScript (`/etc/polkit-1/rules.d`), que está en todas las distros actuales.
