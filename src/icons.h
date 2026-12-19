#pragma once
#include <QColor>
#include <QIcon>
#include <QPixmap>

namespace Icons {
// ¿El panel/bandeja del escritorio es oscuro? (Plasma: plasmarc y kdeglobals; GNOME: siempre oscuro)
bool panelIsDark();
// "mono" (según el panel), "mono-light", "mono-dark" o "color"
QIcon tray(const QString &kind);
QIcon app();
QPixmap dot(const QColor &c, int size = 10);
}
