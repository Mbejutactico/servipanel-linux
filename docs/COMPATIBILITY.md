# Compatibilidad · Compatibility

## Sistemas

Necesita **systemd** y **Qt 6.4 o más nuevo**. Probado en el CI con Ubuntu 24.04 (Qt 6.4) y Arch Linux (Qt actual). Funciona en Wayland y X11.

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

Si tu servicio usa otro nombre u otro puerto, agrégalo con **＋ Agregar servicio** y abre un issue para sumarlo al catálogo.

**Tomcat descargado de tomcat.apache.org** (no instalado con la distro) no tiene unidad de systemd: para ese caso está [Tomcat Control](https://github.com/Mbejutactico/tomcat-gui-linux).

## Notas

- **Puertos:** se muestran los puertos por defecto con ✓ si hay algo escuchando. Si cambiaste el puerto en la configuración del servicio, agrégalo como servicio propio con su puerto.
- **Memoria y CPU** son del servicio completo (todos sus procesos, por cgroup), no solo del proceso principal. Si systemd no mide la CPU de ese servicio (`CPUAccounting`), se muestra «—».
- **Registro:** para ver el registro completo de servicios del sistema, tu usuario debe estar en `systemd-journal` (o `wheel`/`adm`, según la distro).
- **Sin contraseña:** necesita polkit con reglas JavaScript (`/etc/polkit-1/rules.d`), que está en todas las distros actuales.
