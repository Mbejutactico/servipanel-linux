#include "logs.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Logs {

// Texto de un campo del registro: normalmente texto; si no era UTF-8 válido, journalctl lo da como bytes
static QString field(const QJsonObject &o, const char *name)
{
    const QJsonValue v = o.value(QLatin1String(name));
    if (v.isString())
        return v.toString();
    if (v.isArray()) {
        QByteArray bytes;
        const QJsonArray a = v.toArray();
        for (const QJsonValue &b : a)
            bytes.append(char(b.toInt()));
        return QString::fromUtf8(bytes);
    }
    return {};
}

QList<LogLine> parseJournal(const QByteArray &json)
{
    // Mensaje de systemd "Starting <servicio>…": marca el comienzo de cada intento de inicio
    static const QString kStarting = QStringLiteral("7d4958e842da4a758f6c1cdc7b36dcc5");
    QList<LogLine> out;
    const QList<QByteArray> rows = json.split('\n');
    for (const QByteArray &row : rows) {
        if (row.trimmed().isEmpty())
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(row);
        if (!doc.isObject())
            continue;
        const QJsonObject o = doc.object();
        LogLine l;
        l.usec = field(o, "__REALTIME_TIMESTAMP").toLongLong();
        bool ok = false;
        const int p = field(o, "PRIORITY").toInt(&ok);
        l.priority = ok ? qBound(0, p, 7) : 6;
        QString ident = field(o, "SYSLOG_IDENTIFIER");
        if (ident.isEmpty())
            ident = field(o, "_COMM");
        const QString pid = field(o, "_PID");
        l.source = pid.isEmpty() ? ident : QStringLiteral("%1[%2]").arg(ident, pid);
        l.text = field(o, "MESSAGE");
        if (l.text.endsWith(QLatin1Char('\n')))
            l.text.chop(1);
        l.fromSystemd = pid == QLatin1String("1") || ident == QLatin1String("systemd");
        l.starting = l.fromSystemd && field(o, "MESSAGE_ID") == kStarting;
        out << l;
    }
    return out;
}

QString journalctl()
{
    const QString fake = qEnvironmentVariable("SERVIPANEL_JOURNALCTL");
    return fake.isEmpty() ? QStringLiteral("journalctl") : fake;
}

QStringList journalArgs(const QString &unit, Range range, Level level, int lines)
{
    QStringList a{QStringLiteral("-u"), unit, QStringLiteral("--no-pager"), QStringLiteral("-o"), QStringLiteral("json")};
    switch (range) {
    case Range::Last: break;
    case Range::Hour: a << QStringLiteral("--since") << QStringLiteral("-1h"); break;
    case Range::Today: a << QStringLiteral("--since") << QStringLiteral("today"); break;
    case Range::Boot: a << QStringLiteral("-b"); break;
    }
    if (level == Level::Warnings)
        a << QStringLiteral("-p") << QStringLiteral("warning");
    else if (level == Level::Errors)
        a << QStringLiteral("-p") << QStringLiteral("err");
    a << QStringLiteral("-n") << QString::number(lines);
    return a;
}

QString format(const LogLine &l)
{
    QString when = QStringLiteral("—                  ");
    if (l.usec > 0)
        when = QDateTime::fromMSecsSinceEpoch(l.usec / 1000).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    return l.source.isEmpty() ? QStringLiteral("%1  %2").arg(when, l.text)
                              : QStringLiteral("%1  %2: %3").arg(when, l.source, l.text);
}

// Sin acentos y en minúsculas, con el mismo largo (así las posiciones sirven para resaltar)
QString fold(const QString &s)
{
    QString out = s;
    for (QChar &c : out) {
        if (c.isSurrogate())
            continue;
        if (c.decompositionTag() == QChar::Canonical) {
            const QString d = c.decomposition();
            if (!d.isEmpty() && !d.at(0).isSurrogate())
                c = d.at(0);
        }
        c = c.toLower();
    }
    return out;
}

bool matches(const LogLine &l, const QString &needle)
{
    if (needle.isEmpty())
        return true;
    return fold(format(l)).contains(fold(needle));
}

QString failureReason(const QList<LogLine> &all)
{
    // Solo el último intento: lo que vino después del último "Starting…" de systemd
    qsizetype from = 0;
    for (qsizetype i = all.size() - 1; i >= 0; --i)
        if (all.at(i).starting) {
            from = i + 1;
            break;
        }
    const LogLine *error = nullptr, *warning = nullptr, *last = nullptr;
    for (qsizetype i = from; i < all.size(); ++i) {
        const LogLine &l = all.at(i);
        if (l.fromSystemd || l.text.trimmed().isEmpty())
            continue;
        last = &l;
        if (l.priority <= 3)
            error = &l;
        else if (l.priority == 4)
            warning = &l;
    }
    const LogLine *pick = error ? error : warning ? warning : last;
    return pick ? pick->text.simplified() : QString();
}

} // namespace Logs
