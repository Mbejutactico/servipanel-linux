// Idioma de la interfaz: español (base) o inglés. Los textos se escriben en español y T() los traduce.
#pragma once
#include <QString>
#include <QStringList>

namespace I18n {
// "auto" (según el sistema), "es" o "en". Por defecto se lee del ajuste "language" o de SERVIPANEL_LANG.
void setLanguage(const QString &lang);
QString language();          // "es" o "en", ya resuelto
QString setting();           // "auto", "es" o "en"
// Todos los textos en español que tienen traducción (para la prueba que verifica que no falte ninguna)
QStringList keys();
}
// Traduce un texto escrito en español
QString T(const char *spanish);
