#include "portconfig.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <algorithm>

namespace PortConfig {

static void addPort(QList<int> &out, const QString &text)
{
    bool ok = false;
    const int p = text.toInt(&ok);
    if (ok && p > 0 && p < 65536 && !out.contains(p))
        out << p;
}

static QString stripHash(const QString &line)
{
    const int i = line.indexOf(QLatin1Char('#'));
    return (i >= 0 ? line.left(i) : line).trimmed();
}

QList<int> parseMyCnf(const QString &text)
{
    static const QRegularExpression sec(QStringLiteral("^\\[\\s*([^\\]]+?)\\s*\\]"));
    static const QRegularExpression kv(QStringLiteral("^port\\s*=\\s*(\\d+)$"));
    QList<int> out;
    bool server = false;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.startsWith(QLatin1Char(';')))
            continue;
        line = stripHash(line);
        const auto ms = sec.match(line);
        if (ms.hasMatch()) {
            const QString s = ms.captured(1).toLower();
            server = s == QLatin1String("mysqld") || s == QLatin1String("mariadb") || s == QLatin1String("mariadbd")
                  || s == QLatin1String("server") || s.startsWith(QLatin1String("mysqld-")) || s.startsWith(QLatin1String("mariadb-"));
            continue;
        }
        const auto mk = kv.match(line);
        if (server && mk.hasMatch()) {
            out.clear();                   // la última definición es la que vale
            addPort(out, mk.captured(1));
        }
    }
    return out;
}

QList<int> parsePostgres(const QString &text)
{
    static const QRegularExpression kv(QStringLiteral("^port\\s*=?\\s*'?(\\d+)'?$"));
    QList<int> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const auto m = kv.match(stripHash(raw));
        if (m.hasMatch()) {
            out.clear();
            addPort(out, m.captured(1));
        }
    }
    return out;
}

// "80", "127.0.0.1:8080", "[::]:443", "*:80", "localhost:8000" -> puerto
static QString portOfAddress(const QString &addr)
{
    const int colon = addr.lastIndexOf(QLatin1Char(':'));
    if (addr.startsWith(QLatin1String("unix:")))
        return {};
    return colon >= 0 ? addr.mid(colon + 1) : addr;
}

QList<int> parseApache(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^Listen\\s+(\\S+)"), QRegularExpression::CaseInsensitiveOption);
    QList<int> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const auto m = re.match(stripHash(raw));
        if (m.hasMatch())
            addPort(out, portOfAddress(m.captured(1)));
    }
    return out;
}

QList<int> parseNginx(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("(?:^|[;{\\s])listen\\s+([^;\\s]+)"));
    QList<int> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        auto it = re.globalMatch(stripHash(raw));
        while (it.hasNext())
            addPort(out, portOfAddress(it.next().captured(1)));
    }
    return out;
}

QList<int> parseTomcat(const QString &input)
{
    QString text = input;
    static const QRegularExpression comments(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression conn(QStringLiteral("<Connector\\b[^>]*>"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression port(QStringLiteral("\\bport\\s*=\\s*\"(\\d+)\""));
    static const QRegularExpression proto(QStringLiteral("\\bprotocol\\s*=\\s*\"([^\"]*)\""));
    text.remove(comments);
    QList<int> out;
    auto it = conn.globalMatch(text);
    while (it.hasNext()) {
        const QString tag = it.next().captured(0);
        const QString pr = proto.match(tag).captured(1);
        if (pr.contains(QLatin1String("AJP"), Qt::CaseInsensitive))
            continue;
        addPort(out, port.match(tag).captured(1));
    }
    return out;
}

QList<int> parseRedis(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^port\\s+(\\d+)$"));
    QList<int> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const auto m = re.match(stripHash(raw));
        if (m.hasMatch()) {
            out.clear();
            addPort(out, m.captured(1));   // "port 0" = sin TCP -> lista vacía
        }
    }
    return out;
}

QList<int> parseMongo(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^\\s+port:\\s*(\\d+)"));
    QList<int> out;
    bool inNet = false;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.section(QLatin1Char('#'), 0, 0);
        if (line.trimmed().isEmpty())
            continue;
        if (!line.at(0).isSpace()) {
            inNet = line.trimmed() == QLatin1String("net:");
            continue;
        }
        const auto m = re.match(line);
        if (inNet && m.hasMatch()) {
            out.clear();
            addPort(out, m.captured(1));
        }
    }
    return out;
}

// --------------------------------------------------------------------- lectura de archivos

static QStringList expand(const QString &root, const QStringList &patterns)
{
    QStringList files;
    for (const QString &p : patterns) {
        const QString full = root + p;
        if (!full.contains(QLatin1Char('*'))) {
            files << full;
            continue;
        }
        const QFileInfo fi(full);
        QDir dir(fi.path());
        const QString mask = fi.fileName();
        // un comodín también en la carpeta: /etc/postgresql/*/main/postgresql.conf
        if (fi.path().contains(QLatin1Char('*'))) {
            const QString before = fi.path().section(QLatin1Char('*'), 0, 0);
            const QString after = fi.path().section(QLatin1Char('*'), 1);
            QDir base(before);
            const QStringList subs = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const QString &s : subs)
                files << before + s + after + QLatin1Char('/') + mask;
            continue;
        }
        const QStringList names = dir.entryList({mask}, QDir::Files, QDir::Name);
        for (const QString &n : names)
            files << dir.filePath(n);
    }
    return files;
}

Result detect(const QString &id, const QList<int> &defaults, const QString &root)
{
    struct Rule {
        QStringList files;
        QList<int> (*parse)(const QString &);
        bool unite;           // true: se suman los puertos de todos los archivos; false: el último gana
    };
    static const QHash<QString, Rule> rules = {
        {"mariadb", {{"/etc/my.cnf", "/etc/my.cnf.d/*.cnf", "/etc/mysql/my.cnf", "/etc/mysql/mariadb.cnf",
                      "/etc/mysql/conf.d/*.cnf", "/etc/mysql/mariadb.conf.d/*.cnf"}, parseMyCnf, false}},
        {"postgresql", {{"/var/lib/postgres/data/postgresql.conf", "/var/lib/pgsql/data/postgresql.conf",
                         "/etc/postgresql/*/main/postgresql.conf"}, parsePostgres, false}},
        {"apache", {{"/etc/httpd/conf/httpd.conf", "/etc/httpd/conf.d/*.conf", "/etc/apache2/ports.conf"}, parseApache, true}},
        {"nginx", {{"/etc/nginx/nginx.conf", "/etc/nginx/conf.d/*.conf", "/etc/nginx/sites-enabled/*",
                    "/etc/nginx/http.d/*.conf"}, parseNginx, true}},
        {"tomcat", {{"/etc/tomcat11/server.xml", "/etc/tomcat10/server.xml", "/etc/tomcat9/server.xml",
                     "/etc/tomcat/server.xml"}, parseTomcat, false}},
        {"redis", {{"/etc/valkey/valkey.conf", "/etc/redis/redis.conf", "/etc/redis.conf"}, parseRedis, false}},
        {"mongodb", {{"/etc/mongodb.conf", "/etc/mongod.conf"}, parseMongo, false}},
    };
    if (!rules.contains(id))
        return {defaults, {}};
    const Rule &r = rules.value(id);
    Result res;
    QStringList sources;
    for (const QString &path : expand(root, r.files)) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;                       // no existe o no se puede leer (p. ej. datos de PostgreSQL)
        const QList<int> found = r.parse(QString::fromUtf8(f.readAll()));
        if (found.isEmpty())
            continue;
        if (r.unite) {
            for (int p : found)
                if (!res.ports.contains(p))
                    res.ports << p;
        } else {
            res.ports = found;
            sources.clear();
        }
        sources << QString(path).remove(0, root.size());
    }
    if (res.ports.isEmpty())
        return {defaults, {}};
    std::sort(res.ports.begin(), res.ports.end());
    res.source = sources.join(QStringLiteral(", "));
    return res;
}

} // namespace PortConfig
