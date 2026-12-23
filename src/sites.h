// Sitios locales con HTTPS: https://miproyecto.test con un certificado de desarrollo propio.
//
// - Certificados: una autoridad (CA) propia creada con openssl en tu carpeta de datos. Solo puede firmar
//   nombres .test (restricción de nombres), así que aunque alguien la robara no serviría para otros sitios.
// - Caddy los sirve como un servicio del sistema (servipanel-sitios) que corre con TU usuario, con permiso
//   solo para usar el puerto 443. Cada sitio apunta a un puerto (tu app, Apache, Tomcat, un contenedor…)
//   o a una carpeta (con PHP si está php-fpm, que también corre con tu usuario: servipanel-php).
// - Los nombres se agregan a /etc/hosts.
// Lo que necesita administrador lo hace data/servipanel-root.sh con pkexec, validando todo de nuevo.
#pragma once
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

struct Site {
    QString name;     // "miproyecto.test"
    QString kind;     // "puerto", "carpeta" o "php"
    QString target;   // "3000" o la carpeta
    QString url() const { return QStringLiteral("https://") + name; }
    bool operator==(const Site &o) const { return name == o.name && kind == o.kind && target == o.target; }
};

namespace Sites {
// "MiProyecto" -> "miproyecto.test". Vacío si no es un nombre válido.
QString normalizeName(const QString &input);
bool validName(const QString &name);
// Carpeta aceptable para Caddy (ruta absoluta, sin comillas, llaves ni barras invertidas)
bool validFolder(const QString &path);
// Guardados en los ajustes ("nombre|tipo|destino" por línea)
QList<Site> load();
void save(const QList<Site> &sites);
// Argumentos para el ayudante: "nombre=tipo:destino"
QStringList helperArgs(const QList<Site> &sites);
// Todo lo que va antes del ayudante: certificados (con tu usuario) y la orden completa
// ("sitios [--confiar CA] CARPETA nombre=…"). Vacío y el motivo en error si falta algo.
QStringList prepareApply(const QList<Site> &sites, bool *trustNow, QString *error);
// Descripción para la persona: "→ puerto 3000", "→ /home/ana/web (PHP)"
QString describe(const Site &s);
// ¿El sitio apunta a un puerto donde no hay nada escuchando? (listening: puertos en uso de tu PC)
bool serverDown(const Site &s, const QSet<int> &listening);
// Lo mismo que describe(), y avisa si el servidor está apagado: "→ puerto 3000 · nada responde ahí"
QString describe(const Site &s, const QSet<int> &listening);
// El aviso al agregarlo o cambiarlo; vacío si no hace falta
QString downNotice(const Site &s, const QSet<int> &listening);

// Carpeta de datos: ~/.local/share/servipanel/sitios (certificados y datos de Caddy)
QString dataDir();
QString caCert();
QString caKey();
QString certFile(const QString &name);
QString keyFile(const QString &name);
QString openssl();
// Crea la autoridad si no existe. Devuelve false y el motivo si no se pudo.
bool ensureCA(QString *error);
// Crea (o renueva si falta poco para que venza o la firmó otra autoridad) el certificado de un sitio
bool issueCert(const QString &name, QString *error);
// ¿Está la autoridad en el almacén de certificados del sistema? (SERVIPANEL_ROOT lo cambia en las pruebas)
bool caTrustedBySystem();
QString anchorName();               // "servipanel-USUARIO.crt"
// Bases de certificados de los navegadores (Firefox, Chrome/Chromium) y agregar la autoridad ahí
QStringList browserDatabases();
// Cuántas confían en la autoridad al terminar; -1 si falta certutil. A las que ya confiaban no las toca:
// *added dice a cuántas hubo que agregársela.
int addToBrowsers(QString *error, int *added = nullptr);

// Programas
QString caddy();     // vacío si no está instalado
QString phpFpm();    // vacío si no está instalado
QString userName();
}
