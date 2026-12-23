#include "sites.h"
#include "i18n.h"
#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <algorithm>
#include <pwd.h>
#include <unistd.h>

namespace Sites {

bool validName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral(
        "^([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\.)+test$"));
    return name.size() <= 200 && re.match(name).hasMatch();
}

QString normalizeName(const QString &input)
{
    QString n = input.trimmed().toLower();
    for (const char *prefix : {"https://", "http://"})
        if (n.startsWith(QLatin1String(prefix)))
            n.remove(0, int(qstrlen(prefix)));
    while (n.endsWith(QLatin1Char('/')) || n.endsWith(QLatin1Char('.')))
        n.chop(1);
    if (!n.endsWith(QLatin1String(".test")))
        n += QLatin1String(".test");
    return validName(n) ? n : QString();
}

bool validFolder(const QString &path)
{
    if (!path.startsWith(QLatin1Char('/')) || path.size() > 500)
        return false;
    static const QRegularExpression bad(QStringLiteral("[\"\\\\{}|\\n\\r\\t%`$]"));
    if (bad.match(path).hasMatch() || path.contains(QLatin1String("/../")) || path.endsWith(QLatin1String("/..")))
        return false;
    return QFileInfo(path).isDir();
}

QList<Site> load()
{
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    QList<Site> out;
    const QStringList lines = st.value(QStringLiteral("sites")).toStringList();
    for (const QString &line : lines) {
        const QStringList f = line.split(QLatin1Char('|'));
        if (f.size() != 3 || !validName(f.at(0)))
            continue;
        Site s{f.at(0), f.at(1), f.at(2)};
        bool ok = false;
        const int port = s.target.toInt(&ok);
        if (s.kind == QLatin1String("puerto") ? !(ok && port > 0 && port < 65536)
            : (s.kind != QLatin1String("carpeta") && s.kind != QLatin1String("php")) || !s.target.startsWith(QLatin1Char('/')))
            continue;
        bool dup = false;
        for (const Site &o : std::as_const(out))
            dup |= o.name == s.name;
        if (!dup)
            out << s;
    }
    return out;
}

void save(const QList<Site> &sites)
{
    QStringList lines;
    for (const Site &s : sites)
        lines << QStringLiteral("%1|%2|%3").arg(s.name, s.kind, s.target);
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    st.setValue(QStringLiteral("sites"), lines);
}

QStringList helperArgs(const QList<Site> &sites)
{
    QStringList a;
    for (const Site &s : sites)
        a << QStringLiteral("%1=%2:%3").arg(s.name, s.kind, s.target);
    return a;
}

QStringList prepareApply(const QList<Site> &sites, bool *trustNow, QString *error)
{
    *trustNow = false;
    for (const Site &s : sites) {
        if (!validName(s.name)) {
            *error = T("«%1» no es un nombre válido.").arg(s.name);
            return {};
        }
        if (s.kind == QLatin1String("php") && phpFpm().isEmpty()) {
            *error = T("Para usar PHP en %1 falta php-fpm.").arg(s.name);
            return {};
        }
    }
    if (!sites.isEmpty() && caddy().isEmpty()) {
        *error = T("Falta Caddy, el servidor que atiende los sitios: instálalo primero con «Instalar Caddy…».");
        return {};
    }
    QStringList args{QStringLiteral("sitios")};
    if (!sites.isEmpty()) {
        // Los certificados los crea tu usuario: la clave de la autoridad nunca pasa por root
        for (const Site &s : sites) {
            QString err;
            if (!issueCert(s.name, &err)) {
                *error = T("No se pudo crear el certificado de %1: %2").arg(s.name, err);
                return {};
            }
        }
        if (!caTrustedBySystem()) {
            args << QStringLiteral("--confiar") << caCert();
            *trustNow = true;
        }
    }
    return args << dataDir() << helperArgs(sites);
}

QString describe(const Site &s)
{
    if (s.kind == QLatin1String("puerto"))
        return T("→ puerto %1").arg(s.target);
    if (s.kind == QLatin1String("php"))
        return T("→ carpeta %1 (con PHP)").arg(s.target);
    return T("→ carpeta %1").arg(s.target);
}

bool serverDown(const Site &s, const QSet<int> &listening)
{
    return s.kind == QLatin1String("puerto") && !listening.contains(s.target.toInt());
}

QString describe(const Site &s, const QSet<int> &listening)
{
    return serverDown(s, listening) ? T("%1 · nada responde ahí").arg(describe(s)) : describe(s);
}

QString downNotice(const Site &s, const QSet<int> &listening)
{
    return serverDown(s, listening)
        ? T("Nada responde en el puerto %1: enciende tu servidor para ver %2.").arg(s.target, s.url()) : QString();
}

// ------------------------------------------------------------------ certificados

QString dataDir()
{
    QString d = qEnvironmentVariable("XDG_DATA_HOME");
    if (d.isEmpty())
        d = QDir::homePath() + QStringLiteral("/.local/share");
    return d + QStringLiteral("/servipanel/sitios");
}
QString caCert() { return dataDir() + QStringLiteral("/ca.crt"); }
QString caKey() { return dataDir() + QStringLiteral("/ca.key"); }
QString certFile(const QString &name) { return dataDir() + QLatin1Char('/') + name + QStringLiteral(".crt"); }
QString keyFile(const QString &name) { return dataDir() + QLatin1Char('/') + name + QStringLiteral(".key"); }

QString openssl()
{
    const QString forced = qEnvironmentVariable("SERVIPANEL_OPENSSL");
    if (!forced.isEmpty())
        return forced;
    const QString found = QStandardPaths::findExecutable(QStringLiteral("openssl"));
    return found.isEmpty() ? QStringLiteral("openssl") : found;
}

QString userName()
{
    if (const passwd *pw = getpwuid(getuid()))
        return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER");
}

static bool run(const QString &program, const QStringList &args, QString *error, QString *output = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000)) {
        if (error)
            *error = T("No encontré %1.").arg(program);
        return false;
    }
    p.waitForFinished(30000);
    const QString out = QString::fromLocal8Bit(p.readAll()).trimmed();
    if (output)
        *output = out;
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (error)
            *error = out.right(600);
        return false;
    }
    return true;
}

static bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}

static void privateFile(const QString &path)
{
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

bool ensureCA(QString *error)
{
    if (QFileInfo::exists(caCert()) && QFileInfo::exists(caKey()))
        return true;
    if (!QDir().mkpath(dataDir())) {
        *error = T("No pude crear %1.").arg(dataDir());
        return false;
    }
    QFile::setPermissions(dataDir(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QTemporaryDir tmp;
    QString who = userName() + QLatin1Char('@') + QSysInfo::machineHostName();
    who.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9@._-]")));
    // Solo puede firmar nombres .test (y ninguna dirección IP): aunque la robaran, no sirve para otros sitios
    const QString cfg = QStringLiteral(
        "[req]\ndistinguished_name = dn\nprompt = no\nx509_extensions = ca\n"
        "[dn]\nO = ServiPanel\nCN = ServiPanel CA (%1)\n"
        "[ca]\nbasicConstraints = critical, CA:TRUE, pathlen:0\nkeyUsage = critical, keyCertSign, cRLSign\n"
        "subjectKeyIdentifier = hash\n"
        "nameConstraints = critical, permitted;DNS:test, excluded;IP:0.0.0.0/0.0.0.0, "
        "excluded;IP:0:0:0:0:0:0:0:0/0:0:0:0:0:0:0:0\n").arg(who);
    if (!tmp.isValid() || !writeFile(tmp.filePath(QStringLiteral("ca.cnf")), cfg.toUtf8())) {
        *error = T("No pude preparar los archivos temporales.");
        return false;
    }
    const QString key = caKey() + QStringLiteral(".nuevo"), crt = caCert() + QStringLiteral(".nuevo");
    if (!run(openssl(), {QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-new"), QStringLiteral("-config"),
                         tmp.filePath(QStringLiteral("ca.cnf")), QStringLiteral("-newkey"), QStringLiteral("ec"),
                         QStringLiteral("-pkeyopt"), QStringLiteral("ec_paramgen_curve:prime256v1"), QStringLiteral("-nodes"),
                         QStringLiteral("-sha256"), QStringLiteral("-days"), QStringLiteral("3650"),
                         QStringLiteral("-keyout"), key, QStringLiteral("-out"), crt}, error)) {
        QFile::remove(key);
        QFile::remove(crt);
        return false;
    }
    privateFile(key);
    QFile::remove(caKey());
    QFile::remove(caCert());
    return QFile::rename(key, caKey()) && QFile::rename(crt, caCert());
}

bool issueCert(const QString &name, QString *error)
{
    if (!validName(name)) {
        *error = T("«%1» no es un nombre válido.").arg(name);
        return false;
    }
    if (!ensureCA(error))
        return false;
    const QString crt = certFile(name), key = keyFile(name);
    if (QFileInfo::exists(crt) && QFileInfo::exists(key)
        && run(openssl(), {QStringLiteral("verify"), QStringLiteral("-CAfile"), caCert(), crt}, nullptr)
        && run(openssl(), {QStringLiteral("x509"), QStringLiteral("-checkend"), QStringLiteral("2592000"), QStringLiteral("-noout"),
                           QStringLiteral("-in"), crt}, nullptr))
        return true;                      // sigue valiendo más de 30 días y es de esta autoridad
    QTemporaryDir tmp;
    const QString cfg = QStringLiteral(
        "[req]\ndistinguished_name = dn\nprompt = no\n[dn]\nO = ServiPanel\nCN = %1\n"
        "[sitio]\nbasicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature\n"
        "extendedKeyUsage = serverAuth\nsubjectAltName = DNS:%1\nauthorityKeyIdentifier = keyid\n").arg(name);
    const QString cnf = tmp.filePath(QStringLiteral("sitio.cnf")), csr = tmp.filePath(QStringLiteral("sitio.csr"));
    if (!tmp.isValid() || !writeFile(cnf, cfg.toUtf8())) {
        *error = T("No pude preparar los archivos temporales.");
        return false;
    }
    const QString newKey = key + QStringLiteral(".nuevo"), newCrt = crt + QStringLiteral(".nuevo");
    QByteArray serial(16, '\0');
    QRandomGenerator::system()->generate(serial.begin(), serial.end());
    serial[0] = char(uchar(serial[0]) & 0x7f);
    const bool ok =
        run(openssl(), {QStringLiteral("req"), QStringLiteral("-new"), QStringLiteral("-config"), cnf, QStringLiteral("-newkey"),
                        QStringLiteral("ec"), QStringLiteral("-pkeyopt"), QStringLiteral("ec_paramgen_curve:prime256v1"),
                        QStringLiteral("-nodes"), QStringLiteral("-keyout"), newKey, QStringLiteral("-out"), csr}, error)
        && run(openssl(), {QStringLiteral("x509"), QStringLiteral("-req"), QStringLiteral("-in"), csr, QStringLiteral("-CA"), caCert(),
                           QStringLiteral("-CAkey"), caKey(), QStringLiteral("-set_serial"),
                           QStringLiteral("0x") + QString::fromLatin1(serial.toHex()), QStringLiteral("-days"), QStringLiteral("825"),
                           QStringLiteral("-sha256"), QStringLiteral("-extfile"), cnf, QStringLiteral("-extensions"), QStringLiteral("sitio"),
                           QStringLiteral("-out"), newCrt}, error);
    if (!ok) {
        QFile::remove(newKey);
        QFile::remove(newCrt);
        return false;
    }
    privateFile(newKey);
    QFile::remove(key);
    QFile::remove(crt);
    return QFile::rename(newKey, key) && QFile::rename(newCrt, crt);
}

QString anchorName() { return QStringLiteral("servipanel-%1.crt").arg(userName()); }

bool caTrustedBySystem()
{
    QFile ca(caCert());
    if (!ca.open(QIODevice::ReadOnly))
        return false;
    const QByteArray mine = ca.readAll();
    const QString root = qEnvironmentVariable("SERVIPANEL_ROOT");
    for (const char *dir : {"/etc/ca-certificates/trust-source/anchors", "/etc/pki/ca-trust/source/anchors",
                            "/usr/local/share/ca-certificates", "/usr/share/pki/trust/anchors"}) {
        QFile f(root + QLatin1String(dir) + QLatin1Char('/') + anchorName());
        if (f.open(QIODevice::ReadOnly) && f.readAll() == mine)
            return true;
    }
    return false;
}

static QString xdgDir(const char *variable, const QString &fallback)
{
    const QString d = qEnvironmentVariable(variable);
    return d.startsWith(QLatin1Char('/')) ? d : QDir::homePath() + fallback;
}

QStringList browserDatabases()
{
    const QString home = QDir::homePath();
    QStringList dbs;
    auto addIf = [&](const QString &dir) {
        if (QFileInfo::exists(dir + QStringLiteral("/cert9.db")) && !dbs.contains(dir))
            dbs << dir;
    };
    // Chrome y Chromium: el lugar de siempre, y el que usan desde la versión 146 si ese no existe
    addIf(home + QStringLiteral("/.pki/nssdb"));
    addIf(xdgDir("XDG_DATA_HOME", QStringLiteral("/.local/share")) + QStringLiteral("/pki/nssdb"));
    addIf(home + QStringLiteral("/snap/chromium/current/.pki/nssdb"));
    // Firefox: el lugar de siempre, y el que usan las instalaciones nuevas desde la versión 147
    for (const QString &base : {home + QStringLiteral("/.mozilla/firefox"),
                                xdgDir("XDG_CONFIG_HOME", QStringLiteral("/.config")) + QStringLiteral("/mozilla/firefox"),
                                home + QStringLiteral("/snap/firefox/common/.mozilla/firefox"),
                                home + QStringLiteral("/.var/app/org.mozilla.firefox/.mozilla/firefox"),
                                home + QStringLiteral("/.var/app/org.mozilla.firefox/config/mozilla/firefox")}) {
        const QStringList profiles = QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &p : profiles)
            addIf(base + QLatin1Char('/') + p);
    }
    return dbs;
}

// Lo que hay entre BEGIN y END, sin saltos de línea: así se comparan dos certificados
static QByteArray pemBody(const QByteArray &pem)
{
    static const QByteArray begin("-----BEGIN CERTIFICATE-----"), end("-----END CERTIFICATE-----");
    const qsizetype a = pem.indexOf(begin), b = pem.indexOf(end, a < 0 ? 0 : a);
    if (a < 0 || b < 0)
        return {};
    QByteArray body = pem.mid(a + begin.size(), b - a - begin.size()).simplified();
    return body.replace(' ', "");
}

int addToBrowsers(QString *error, int *added)
{
    if (added)
        *added = 0;
    QString certutil = qEnvironmentVariable("SERVIPANEL_CERTUTIL");
    if (certutil.isEmpty())
        certutil = QStandardPaths::findExecutable(QStringLiteral("certutil"));
    if (certutil.isEmpty())
        return -1;
    QFile ca(caCert());
    const QByteArray mine = ca.open(QIODevice::ReadOnly) ? pemBody(ca.readAll()) : QByteArray();
    if (mine.isEmpty())
        return 0;
    const QString nick = QStringLiteral("ServiPanel CA (%1)").arg(userName());
    int done = 0;
    const QStringList dbs = browserDatabases();
    for (const QString &db : dbs) {
        const QString d = QStringLiteral("sql:") + db;
        QString current;
        if (run(certutil, {QStringLiteral("-d"), d, QStringLiteral("-L"), QStringLiteral("-n"), nick, QStringLiteral("-a")}, nullptr, &current)
            && pemBody(current.toLatin1()) == mine) {
            ++done;                                       // ya la tiene
            continue;
        }
        // Las anteriores, si había (de una autoridad que se volvió a crear)
        for (int i = 0; i < 5; ++i)
            if (!run(certutil, {QStringLiteral("-d"), d, QStringLiteral("-D"), QStringLiteral("-n"), nick}, nullptr))
                break;
        if (run(certutil, {QStringLiteral("-d"), d, QStringLiteral("-A"), QStringLiteral("-t"), QStringLiteral("C,,"),
                           QStringLiteral("-n"), nick, QStringLiteral("-i"), caCert()}, error)) {
            ++done;
            if (added)
                ++*added;
        }
    }
    return done;
}

// ------------------------------------------------------------------ programas

QString caddy()
{
    const QString forced = qEnvironmentVariable("SERVIPANEL_CADDY");
    if (!forced.isEmpty())
        return QFileInfo(forced).isExecutable() ? forced : QString();
    QString c = QStandardPaths::findExecutable(QStringLiteral("caddy"));
    if (c.isEmpty())
        c = QStandardPaths::findExecutable(QStringLiteral("caddy"), {QStringLiteral("/usr/bin"), QStringLiteral("/usr/local/bin")});
    return c;
}

QString phpFpm()
{
    const QString forced = qEnvironmentVariable("SERVIPANEL_PHP_FPM");
    if (!forced.isEmpty())
        return QFileInfo(forced).isExecutable() ? forced : QString();
    const QStringList dirs = {QStringLiteral("/usr/bin"), QStringLiteral("/usr/sbin"), QStringLiteral("/usr/local/sbin")};
    QString p = QStandardPaths::findExecutable(QStringLiteral("php-fpm"), dirs);
    if (!p.isEmpty())
        return p;
    // Debian/Ubuntu: php-fpm8.3; Fedora/openSUSE a veces php-fpm8 — el de versión más nueva
    QStringList found;
    for (const QString &d : dirs) {
        const QStringList names = QDir(d).entryList({QStringLiteral("php-fpm*")}, QDir::Files | QDir::Executable);
        for (const QString &n : names)
            found << d + QLatin1Char('/') + n;
    }
    QCollator col;
    col.setNumericMode(true);
    std::sort(found.begin(), found.end(), [&](const QString &a, const QString &b) { return col.compare(a, b) < 0; });
    return found.isEmpty() ? QString() : found.last();
}

} // namespace Sites
