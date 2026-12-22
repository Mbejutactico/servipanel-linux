#include "catalog.h"
#include "i18n.h"
#include <QRegularExpression>

namespace Catalog {

const QList<ServiceSpec> &known()
{
    static const QList<ServiceSpec> list = {
        {"mariadb", "MariaDB / MySQL", T("Base de datos"),
         {"mariadb.service", "mysqld.service", "mysql.service"}, {3306}, "", {"/etc/my.cnf.d", "/etc/mysql"}},
        {"postgresql", "PostgreSQL", T("Base de datos"),
         {"postgresql.service"}, {5432}, "", {"/var/lib/postgres/data", "/etc/postgresql"}},
        {"apache", "Apache", T("Servidor web"),
         {"httpd.service", "apache2.service"}, {80, 443}, "http", {"/etc/httpd", "/etc/apache2"}},
        {"nginx", "Nginx", T("Servidor web"),
         {"nginx.service"}, {80, 443}, "http", {"/etc/nginx"}},
        {"caddy", "Caddy", T("Servidor web"),
         {"caddy.service"}, {80, 443}, "http", {"/etc/caddy"}},
        {"php-fpm", "PHP-FPM", T("Intérprete PHP"),
         {"php-fpm.service", "php8.4-fpm.service", "php8.3-fpm.service", "php8.2-fpm.service",
          "php8.1-fpm.service", "php-fpm8.service"}, {}, "", {"/etc/php"}},
        {"tomcat", "Apache Tomcat", T("Servidor Java"),
         {"tomcat11.service", "tomcat10.service", "tomcat9.service", "tomcat.service"}, {8080}, "http",
         {"/etc/tomcat11", "/etc/tomcat10", "/etc/tomcat9", "/etc/tomcat"}},
        {"redis", "Redis / Valkey", T("Base de datos en memoria"),
         {"valkey.service", "redis.service", "redis-server.service"}, {6379}, "", {"/etc/valkey", "/etc/redis"}},
        {"mongodb", "MongoDB", T("Base de datos"),
         {"mongodb.service", "mongod.service"}, {27017}, "", {"/etc"}},
        {"docker", "Docker", T("Contenedores"),
         {"docker.service"}, {}, "", {"/etc/docker"}},
        // Lo crea ServiPanel al agregar sitios .test (Caddy con tu usuario, en el puerto 443)
        {"sitios", T("Sitios locales (HTTPS)"), T("Sitios .test"),
         {"servipanel-sitios.service"}, {443}, "", {"/etc/servipanel/sitios"}},
    };
    return list;
}

bool validUnitName(const QString &unit)
{
    // Lo que systemd acepta para un servicio, sin caracteres que puedan romper la regla de polkit
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9:_.@-]{0,200}\\.service$"));
    return re.match(unit).hasMatch() && !unit.contains(QLatin1String(".."));
}

QString normalizeUnit(const QString &unit)
{
    QString u = unit.trimmed();
    if (!u.endsWith(QLatin1String(".service")))
        u += QLatin1String(".service");
    return validUnitName(u) ? u : QString();
}

ServiceSpec custom(const QString &unit, const QList<int> &ports)
{
    QString base = unit;
    base.chop(int(qstrlen(".service")));
    return {QStringLiteral("custom:") + unit, base, T("Agregado por ti"), {unit}, ports, "", {}};
}

} // namespace Catalog
