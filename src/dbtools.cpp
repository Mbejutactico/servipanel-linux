#include "dbtools.h"
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace DbTools {

bool isDatabase(const QString &id)
{
    return id == QLatin1String("mariadb") || id == QLatin1String("postgresql");
}

QString prepareScript(const QString &id)
{
    if (id == QLatin1String("mariadb"))
        return QStringLiteral(
            "set -e\n"
            "d=/var/lib/mysql\n"
            "if [ -d \"$d/mysql\" ]; then echo YA; exit 0; fi\n"
            "if command -v mariadb-install-db >/dev/null; then t=mariadb-install-db; else t=mysql_install_db; fi\n"
            "\"$t\" --user=mysql --basedir=/usr --datadir=\"$d\"\n"
            "echo LISTO\n");
    if (id == QLatin1String("postgresql"))
        return QStringLiteral(
            "set -e\n"
            "if [ -d /etc/postgresql ]; then echo DEBIAN; exit 0; fi\n"       // Debian/Ubuntu: el paquete ya lo prepara
            "if [ -d /var/lib/pgsql ]; then d=/var/lib/pgsql/data; else d=/var/lib/postgres/data; fi\n"
            "if [ -f \"$d/PG_VERSION\" ]; then echo YA; exit 0; fi\n"
            "if command -v postgresql-setup >/dev/null; then postgresql-setup --initdb; echo LISTO; exit 0; fi\n"  // Fedora
            "install -d -o postgres -g postgres -m 700 \"$d\"\n"
            "runuser -u postgres -- initdb --locale=C.UTF-8 --encoding=UTF8 -D \"$d\"\n"
            "echo LISTO\n");
    return {};
}

QString runPrepare(const QString &id, QString *output)
{
    const QString script = prepareScript(id);
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (script.isEmpty() || pkexec.isEmpty())
        return QStringLiteral("ERROR: pkexec");
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(pkexec, {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script});
    if (!p.waitForFinished(10 * 60 * 1000))
        return QStringLiteral("ERROR: timeout");
    const QString out = QString::fromLocal8Bit(p.readAll()).trimmed();
    if (output)
        *output = out;
    if (p.exitStatus() != QProcess::NormalExit)
        return QStringLiteral("ERROR: crash");
    if (p.exitCode() == 126 || p.exitCode() == 127)
        return QStringLiteral("CANCELADO");
    if (p.exitCode() != 0)
        return QStringLiteral("ERROR: %1").arg(p.exitCode());
    for (const char *word : {"LISTO", "YA", "DEBIAN"})
        if (out.endsWith(QLatin1String(word)))
            return QLatin1String(word);
    return QStringLiteral("LISTO");
}

QString consoleCommand(const QString &id)
{
    if (id == QLatin1String("mariadb"))
        return QStringLiteral("sudo mariadb");
    if (id == QLatin1String("postgresql"))
        return QStringLiteral("sudo -u postgres psql");
    return {};
}

QString openTerminal(const QString &command, const QString &title)
{
    // Deja la terminal abierta al salir de la consola, para leer cualquier error
    const QString wrapped = QStringLiteral("%1; echo; read -r -p '[Enter] para cerrar' _").arg(command);
    struct Term { const char *bin; QStringList args; };
    const QList<Term> terms = {
        {"konsole", {"-p", "tabtitle=" + title, "-e", "bash", "-c", wrapped}},
        {"gnome-terminal", {"--title", title, "--", "bash", "-c", wrapped}},
        {"kgx", {"--", "bash", "-c", wrapped}},
        {"ptyxis", {"--", "bash", "-c", wrapped}},
        {"xfce4-terminal", {"--title", title, "-x", "bash", "-c", wrapped}},
        {"alacritty", {"--title", title, "-e", "bash", "-c", wrapped}},
        {"kitty", {"--title", title, "bash", "-c", wrapped}},
        {"wezterm", {"start", "--", "bash", "-c", wrapped}},
        {"foot", {"--title", title, "bash", "-c", wrapped}},
        {"xterm", {"-T", title, "-e", "bash", "-c", wrapped}},
    };
    QStringList order;
    const QString pref = qEnvironmentVariable("TERMINAL");
    if (!pref.isEmpty())
        order << QFileInfo(pref).fileName();
    for (const Term &t : terms)
        order << QLatin1String(t.bin);
    for (const QString &name : order) {
        for (const Term &t : terms) {
            if (name != QLatin1String(t.bin))
                continue;
            const QString exe = QStandardPaths::findExecutable(name);
            if (!exe.isEmpty() && QProcess::startDetached(exe, t.args))
                return name;
        }
    }
    return {};
}

QList<QPair<QString, QString>> webTools(const QString &id)
{
    QList<QPair<QString, QString>> out;
    if (id == QLatin1String("mariadb"))
        for (const char *d : {"/usr/share/webapps/phpMyAdmin", "/usr/share/phpmyadmin", "/usr/share/phpMyAdmin"})
            if (QFileInfo(QLatin1String(d)).isDir()) {
                out << qMakePair(QStringLiteral("phpMyAdmin"), QStringLiteral("http://localhost/phpmyadmin"));
                break;
            }
    if (isDatabase(id))
        for (const char *d : {"/usr/share/webapps/adminer", "/usr/share/adminer"})
            if (QFileInfo(QLatin1String(d)).isDir()) {
                out << qMakePair(QStringLiteral("Adminer"), QStringLiteral("http://localhost/adminer"));
                break;
            }
    return out;
}

} // namespace DbTools
