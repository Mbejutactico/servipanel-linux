#include "sysinfo.h"
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QStringList>
#include <QThread>
#include <unistd.h>

namespace SysInfo {

QSet<int> parseListeningPorts(const QString &text)
{
    QSet<int> ports;
    const auto lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        // "  0: 00000000:0CEA 00000000:0000 0A ..." -> dirección local, remota, estado
        const QStringList f = line.simplified().split(QLatin1Char(' '));
        if (f.size() < 4 || !f[0].endsWith(QLatin1Char(':')))
            continue;
        if (f[3] != QLatin1String("0A"))          // 0A = LISTEN
            continue;
        const int colon = f[1].lastIndexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        bool ok = false;
        const int port = f[1].mid(colon + 1).toInt(&ok, 16);
        if (ok && port > 0 && port < 65536)
            ports.insert(port);
    }
    return ports;
}

QSet<int> listeningPorts()
{
    QSet<int> all;
    for (const char *path : {"/proc/net/tcp", "/proc/net/tcp6"}) {
        QFile f(QString::fromLatin1(path));
        if (f.open(QIODevice::ReadOnly))
            all.unite(parseListeningPorts(QString::fromLatin1(f.readAll())));
    }
    return all;
}

double cpuPercent(quint64 nsecBefore, quint64 nsecNow, double seconds, int ncpu)
{
    if (seconds <= 0 || nsecNow < nsecBefore)
        return 0.0;
    const double pct = double(nsecNow - nsecBefore) / 1e9 / seconds * 100.0 / qMax(1, ncpu);
    return qBound(0.0, pct, 100.0);
}

QString humanBytes(quint64 bytes)
{
    const QLocale es(QLocale::Spanish);
    if (bytes < 1024ULL * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024);
    if (bytes < 1024ULL * 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024 * 1024));
    return QStringLiteral("%1 GB").arg(es.toString(double(bytes) / (1024.0 * 1024 * 1024), 'f', 1));
}

QString humanDuration(qint64 s)
{
    if (s < 0)
        s = 0;
    if (s < 60)
        return QStringLiteral("%1 s").arg(s);
    const qint64 m = s / 60, h = s / 3600, d = s / 86400;
    if (d)
        return QStringLiteral("%1 d %2 h").arg(d).arg(h % 24);
    if (h)
        return QStringLiteral("%1 h %2 min").arg(h).arg(m % 60);
    return QStringLiteral("%1 min").arg(m);
}

quint64 parseListenInode(const QString &text, int port)
{
    const auto lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QStringList f = line.simplified().split(QLatin1Char(' '));
        if (f.size() < 10 || !f[0].endsWith(QLatin1Char(':')) || f[3] != QLatin1String("0A"))
            continue;
        bool ok = false;
        if (f[1].mid(f[1].lastIndexOf(QLatin1Char(':')) + 1).toInt(&ok, 16) == port && ok)
            return f[9].toULongLong();
    }
    return 0;
}

QString portOwner(int port)
{
    quint64 inode = 0;
    for (const char *path : {"/proc/net/tcp", "/proc/net/tcp6"}) {
        QFile f(QString::fromLatin1(path));
        if (f.open(QIODevice::ReadOnly) && (inode = parseListenInode(QString::fromLatin1(f.readAll()), port)))
            break;
    }
    if (!inode)
        return {};
    const QString target = QStringLiteral("socket:[%1]").arg(inode);
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pid : pids) {
        if (!pid.at(0).isDigit())
            continue;
        QDir fds(QStringLiteral("/proc/%1/fd").arg(pid));
        const QStringList entries = fds.entryList(QDir::System | QDir::NoDotAndDotDot);   // sin permiso: vacío
        for (const QString &fd : entries) {
            char buf[64] = {};
            const QByteArray link = QFile::encodeName(fds.filePath(fd));
            const ssize_t n = ::readlink(link.constData(), buf, sizeof(buf) - 1);
            if (n > 0 && QString::fromLatin1(buf, int(n)) == target) {
                QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
                if (comm.open(QIODevice::ReadOnly))
                    return QString::fromLocal8Bit(comm.readAll()).trimmed();
            }
        }
    }
    return {};
}

quint64 processRss(uint pid)
{
    if (!pid)
        return 0;
    QFile f(QStringLiteral("/proc/%1/status").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const auto lines = QString::fromLatin1(f.readAll()).split(QLatin1Char('\n'));
    for (const QString &line : lines)
        if (line.startsWith(QLatin1String("VmRSS:")))
            return line.simplified().split(QLatin1Char(' ')).value(1).toULongLong() * 1024;
    return 0;
}

} // namespace SysInfo
