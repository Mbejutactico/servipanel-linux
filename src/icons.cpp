#include "icons.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QSettings>
#include <QStandardPaths>

namespace Icons {

static QString iniValue(const QString &path, const QString &group, const QString &key)
{
    if (!QFile::exists(path))
        return {};
    QSettings ini(path, QSettings::IniFormat);
    return ini.value(group + QLatin1Char('/') + key).toString();
}

bool panelIsDark()
{
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
    if (desktop.contains(QLatin1String("gnome")) || desktop.contains(QLatin1String("unity")))
        return true;                                   // la barra superior de GNOME es siempre oscura
    if (desktop.contains(QLatin1String("kde"))) {
        QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
        if (cfg.isEmpty())
            cfg = QDir::homePath() + QStringLiteral("/.config");
        const QString theme = iniValue(cfg + QStringLiteral("/plasmarc"), QStringLiteral("Theme"), QStringLiteral("name")).toLower();
        if (theme.contains(QLatin1String("dark")))
            return true;
        if (theme.contains(QLatin1String("light")))
            return false;
        // QSettings lee "32,35,38" como lista
        QSettings kg(cfg + QStringLiteral("/kdeglobals"), QSettings::IniFormat);
        const QStringList rgb = kg.value(QStringLiteral("Colors:Window/BackgroundNormal")).toStringList();
        if (rgb.size() >= 3)
            return 0.299 * rgb[0].toInt() + 0.587 * rgb[1].toInt() + 0.114 * rgb[2].toInt() < 128;
    }
    return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

// Dos unidades de rack apiladas, cada una con una luz y dos ranuras
static QPainterPath serverShape(double k, QPainterPath *leds)
{
    QPainterPath body, holes;
    for (int i = 0; i < 2; ++i) {
        const double y = (3.5 + i * 9) * k;
        body.addRoundedRect(QRectF(2.5 * k, y, 19 * k, 7.5 * k), 2 * k, 2 * k);
        holes.addEllipse(QPointF(6.5 * k, y + 3.75 * k), 1.4 * k, 1.4 * k);
        holes.addRect(QRectF(10 * k, y + 2.4 * k, 8.5 * k, 1.1 * k));
        holes.addRect(QRectF(10 * k, y + 4.2 * k, 8.5 * k, 1.1 * k));
        if (leds)
            leds->addEllipse(QPointF(6.5 * k, y + 3.75 * k), 1.4 * k, 1.4 * k);
    }
    return body.subtracted(holes);
}

QIcon tray(const QString &kind)
{
    if (kind == QLatin1String("color"))
        return app();
    const bool light = kind == QLatin1String("mono-light") || (kind != QLatin1String("mono-dark") && panelIsDark());
    const QColor c = light ? QColor(0xf2, 0xf2, 0xf2) : QColor(0x23, 0x26, 0x29);
    QIcon icon;
    for (int size : {16, 22, 24, 32, 48, 64}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillPath(serverShape(size / 24.0, nullptr), c);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon app()
{
    QIcon icon;
    for (int size : {16, 22, 24, 32, 48, 64, 128, 256}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const double k = size / 24.0;
        QLinearGradient g(0, 0, 0, size);
        g.setColorAt(0, QColor(0x4f, 0x9c, 0xff));
        g.setColorAt(1, QColor(0x25, 0x63, 0xeb));
        QPainterPath leds;
        p.fillPath(serverShape(k, &leds), g);
        p.fillPath(leds, QColor(0x34, 0xd3, 0x79));
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QPixmap dot(const QColor &c, int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(QRectF(0.5, 0.5, size - 1, size - 1));
    return pm;
}

} // namespace Icons
