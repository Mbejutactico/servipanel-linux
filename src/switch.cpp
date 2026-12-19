#include "switch.h"
#include <QPainter>
#include <QPainterPath>

Switch::Switch(const QString &name, QWidget *parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(name);
    setToolTip(name);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_quiet)
            Q_EMIT changed(on);
    });
}

void Switch::setOn(bool on)
{
    m_quiet = true;
    setChecked(on);
    m_quiet = false;
}

void Switch::setBusy(bool busy)
{
    if (busy != m_busy) {
        m_busy = busy;
        update();
    }
}

void Switch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool on = isChecked();
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    QColor track = m_busy ? QColor(0xf0, 0xb4, 0x29)
                 : on     ? QColor(0x2f, 0xa8, 0x65)
                          : (dark ? QColor(0x5a, 0x60, 0x69) : QColor(0xc5, 0xcc, 0xd6));
    if (!isEnabled())
        track.setAlpha(110);
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(QRectF(0, 0, 46, 26), 13, 13);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(on ? 33 : 13, 13), 10, 10);
    if (hasFocus()) {                       // se ve cuál está seleccionado al usar el teclado
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawRoundedRect(QRectF(1, 1, 44, 24), 12, 12);
    }
}
