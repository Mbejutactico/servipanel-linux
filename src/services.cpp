#include "services.h"
#include <QSettings>

namespace Services {

QList<ServiceSpec> extraFromSettings()
{
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    QList<ServiceSpec> out;
    const QStringList lines = st.value(QStringLiteral("extra")).toStringList();
    for (const QString &line : lines) {
        const QString unit = Catalog::normalizeUnit(line.section(QLatin1Char('|'), 0, 0));
        if (unit.isEmpty())
            continue;
        QList<int> ports;
        const QStringList ps = line.section(QLatin1Char('|'), 1).split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &p : ps) {
            bool ok = false;
            const int n = p.trimmed().toInt(&ok);
            if (ok && n > 0 && n < 65536)
                ports << n;
        }
        out << Catalog::custom(unit, ports);
    }
    return out;
}

void saveExtra(const QList<ServiceSpec> &extra)
{
    QStringList lines;
    for (const ServiceSpec &s : extra) {
        QStringList ps;
        for (int p : s.ports)
            ps << QString::number(p);
        lines << s.units.value(0) + QLatin1Char('|') + ps.join(QLatin1Char(','));
    }
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    st.setValue(QStringLiteral("extra"), lines);
}

QList<Service> resolve(Backend *b, QStringList *notInstalled)
{
    QList<Service> out;
    QSet<QString> seen;
    auto take = [&](const ServiceSpec &spec) {
        for (const QString &u : spec.units) {
            if (seen.contains(u))
                continue;
            if (b->query(u).exists) {
                out << Service{spec, u};
                seen.insert(u);
                return true;
            }
        }
        return false;
    };
    for (const ServiceSpec &spec : Catalog::known())
        if (!take(spec) && notInstalled)
            *notInstalled << spec.name;
    const QList<ServiceSpec> extra = extraFromSettings();
    for (const ServiceSpec &spec : extra)
        if (!take(spec) && notInstalled)
            *notInstalled << spec.name;
    return out;
}

const Service *find(const QList<Service> &list, const QString &key)
{
    const QString unit = Catalog::normalizeUnit(key);
    for (const Service &s : list)
        if (s.spec.id == key || s.unit == key || (!unit.isEmpty() && s.unit == unit))
            return &s;
    return nullptr;
}

} // namespace Services
