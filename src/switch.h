// Interruptor encendido/apagado accesible (lección de Tomcat Control, issue #3).
#pragma once
#include <QAbstractButton>

class Switch : public QAbstractButton {
    Q_OBJECT
public:
    explicit Switch(const QString &accessibleName, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {46, 26}; }
    // Cambio hecho por la app (no emite changed)
    void setOn(bool on);
    void setBusy(bool busy);
    bool isBusy() const { return m_busy; }
Q_SIGNALS:
    // La persona lo cambió: mouse, teclado o la acción «Toggle» de un lector de pantalla
    void changed(bool on);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    bool m_quiet = false;
    bool m_busy = false;
};
