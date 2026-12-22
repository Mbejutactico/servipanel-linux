#include "services.h"
#include "portconfig.h"
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>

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
                Service svc{spec, u, QString()};
                // En la simulación no se lee la configuración real de la PC (pruebas reproducibles)
                if (!spec.id.startsWith(QLatin1String("custom:")) && b->name() != QLatin1String("demo")) {
                    const PortConfig::Result r = PortConfig::detect(spec.id, spec.ports);
                    svc.spec.ports = r.ports;
                    svc.portSource = r.source;
                }
                out << svc;
                seen.insert(u);
                return true;
            }
        }
        return false;
    };
    for (const ServiceSpec &spec : Catalog::known())
        if (!take(spec) && notInstalled && spec.id != QLatin1String("sitios"))   // ese lo crea ServiPanel
            *notInstalled << spec.name;
    const QList<ServiceSpec> extra = extraFromSettings();
    for (const ServiceSpec &spec : extra)
        if (!take(spec) && notInstalled)
            *notInstalled << spec.name;
    return out;
}

QString cleanGroupName(const QString &name)
{
    QString n = name.simplified();
    n.remove(QLatin1Char('|'));
    return n.left(40);
}

QList<Group> groups()
{
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    QList<Group> out;
    const QStringList lines = st.value(QStringLiteral("groups")).toStringList();
    for (const QString &line : lines) {
        Group g{cleanGroupName(line.section(QLatin1Char('|'), 0, 0)), {}};
        // separadas por espacios (QSettings toma ";" como comentario y "," como lista)
        const QStringList us = line.section(QLatin1Char('|'), 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString &u : us)
            if (Catalog::validUnitName(u) && !g.units.contains(u))
                g.units << u;
        if (!g.name.isEmpty() && !g.units.isEmpty())
            out << g;
    }
    return out;
}

void saveGroups(const QList<Group> &gs)
{
    QStringList lines;
    for (const Group &g : gs)
        if (!cleanGroupName(g.name).isEmpty() && !g.units.isEmpty())
            lines << cleanGroupName(g.name) + QLatin1Char('|') + g.units.join(QLatin1Char(' '));
    QSettings st(QStringLiteral("servipanel"), QStringLiteral("servipanel"));
    st.setValue(QStringLiteral("groups"), lines);
}

QList<Service> ordered(const QList<Service> &all, const QStringList &units, bool forStop)
{
    QList<Service> out;
    for (const Service &s : all)            // "all" ya está en orden del catálogo
        if (units.contains(s.unit))
            out << s;
    if (forStop)
        std::reverse(out.begin(), out.end());
    return out;
}

QList<int> busyPorts(const Service &s, const QSet<int> &listening)
{
    QList<int> out;
    for (int p : s.spec.ports)
        if (listening.contains(p))
            out << p;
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
