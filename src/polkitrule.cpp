#include "polkitrule.h"
#include "catalog.h"
#include <QRegularExpression>

namespace PolkitRule {

bool validUser(const QString &user)
{
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    return re.match(user).hasMatch();
}

QString generate(const QString &user, QStringList units)
{
    if (!validUser(user) || units.isEmpty())
        return {};
    units.removeDuplicates();
    units.sort();
    QStringList quoted;
    for (const QString &u : units) {
        if (!Catalog::validUnitName(u))
            return {};
        quoted << QLatin1Char('"') + u + QLatin1Char('"');
    }
    return QStringLiteral(
        "// ServiPanel: permite a \"%1\" iniciar, detener y reiniciar estos servicios sin contraseña,\n"
        "// solo desde su sesión local activa. Activar el inicio con la PC sigue pidiendo contraseña.\n"
        "// Se quita desactivando la opción en ServiPanel o con uninstall.sh.\n"
        "polkit.addRule(function (action, subject) {\n"
        "    if (action.id !== \"org.freedesktop.systemd1.manage-units\") return polkit.Result.NOT_HANDLED;\n"
        "    if (subject.user !== \"%1\" || !subject.local || !subject.active) return polkit.Result.NOT_HANDLED;\n"
        "    var units = [%2];\n"
        "    var verbs = [\"start\", \"stop\", \"restart\"];\n"
        "    if (units.indexOf(action.lookup(\"unit\")) >= 0 && verbs.indexOf(action.lookup(\"verb\")) >= 0)\n"
        "        return polkit.Result.YES;\n"
        "    return polkit.Result.NOT_HANDLED;\n"
        "});\n").arg(user, quoted.join(QStringLiteral(", ")));
}

QStringList unitsIn(const QString &ruleText)
{
    static const QRegularExpression line(QStringLiteral("var units = \\[([^\\]]*)\\]"));
    static const QRegularExpression item(QStringLiteral("\"([^\"]+)\""));
    QStringList out;
    const auto m = line.match(ruleText);
    if (!m.hasMatch())
        return out;
    auto it = item.globalMatch(m.captured(1));
    while (it.hasNext())
        out << it.next().captured(1);
    return out;
}

} // namespace PolkitRule
