// Traducciones al inglés. Clave: el texto en español tal como aparece en el código.
// La prueba "traducciones" (tests/test_core.cpp) falla si algún T("...") del código no está acá.
#include "i18n.h"
#include <QHash>
#include <QLocale>
#include <QSettings>

namespace {
QString g_setting;          // "auto", "es", "en"
QString g_lang;             // ya resuelto: "es" o "en"

const QHash<QString, QString> &english()
{
    static const QHash<QString, QString> dict = {
        {QStringLiteral("No hubo respuesta de systemd."), QStringLiteral("systemd did not respond.")},
        {QStringLiteral("No hay conexión con el bus del sistema (D-Bus)."), QStringLiteral("No connection to the system bus (D-Bus).")},
        {QStringLiteral("Este sistema no usa systemd."), QStringLiteral("This system doesn't use systemd.")},
        {QStringLiteral("No se autorizó la acción (contraseña cancelada o sin permiso)."), QStringLiteral("The action wasn't authorized (password canceled or not allowed).")},
        {QStringLiteral("El servicio no está instalado."), QStringLiteral("The service isn't installed.")},
        {QStringLiteral("systemd no respondió a tiempo."), QStringLiteral("systemd didn't respond in time.")},
        {QStringLiteral("Acción desconocida."), QStringLiteral("Unknown action.")},
        {QStringLiteral("Base de datos"), QStringLiteral("Database")},
        {QStringLiteral("Servidor web"), QStringLiteral("Web server")},
        {QStringLiteral("Intérprete PHP"), QStringLiteral("PHP interpreter")},
        {QStringLiteral("Servidor Java"), QStringLiteral("Java server")},
        {QStringLiteral("Base de datos en memoria"), QStringLiteral("In-memory database")},
        {QStringLiteral("Contenedores"), QStringLiteral("Containers")},
        {QStringLiteral("Agregado por ti"), QStringLiteral("Added by you")},
        {QStringLiteral("servicios de desarrollo de tu PC"), QStringLiteral("development services on your PC")},
        {QStringLiteral("Uso:"), QStringLiteral("Usage:")},
        {QStringLiteral("abre la ventana"), QStringLiteral("opens the window")},
        {QStringLiteral("arranca directo junto al reloj"), QStringLiteral("starts straight in the tray")},
        {QStringLiteral("servicios instalados y su estado"), QStringLiteral("installed services and their status")},
        {QStringLiteral("estado detallado"), QStringLiteral("detailed status")},
        {QStringLiteral("iniciar (o no) al encender la PC"), QStringLiteral("start (or not) when the PC boots")},
        {QStringLiteral("últimas líneas del registro"), QStringLiteral("latest log lines")},
        {QStringLiteral("grupos (ej. LAMP)"), QStringLiteral("groups (e.g. LAMP)")},
        {QStringLiteral("prepara los datos la primera vez"), QStringLiteral("sets up the data the first time")},
        {QStringLiteral("abre la consola de la base de datos"), QStringLiteral("opens the database console")},
        {QStringLiteral("muestra la regla «sin contraseña» (no instala nada)"), QStringLiteral("shows the “no password” rule (installs nothing)")},
        {QStringLiteral("SERVICIO es el nombre corto (mariadb, postgresql, apache, nginx, php-fpm, tomcat, redis,\nmongodb, docker) o el nombre de la unidad (mariadb.service)."), QStringLiteral("SERVICE is the short name (mariadb, postgresql, apache, nginx, php-fpm, tomcat, redis,\nmongodb, docker) or the unit name (mariadb.service).")},
        {QStringLiteral("FALLÓ"), QStringLiteral("FAILED")},
        {QStringLiteral("INICIANDO"), QStringLiteral("STARTING")},
        {QStringLiteral("DETENIENDO"), QStringLiteral("STOPPING")},
        {QStringLiteral("ACTIVO"), QStringLiteral("RUNNING")},
        {QStringLiteral("DETENIDO"), QStringLiteral("STOPPED")},
        {QStringLiteral("el puerto %1 ya lo usa otro programa"), QStringLiteral("port %1 is already used by another program")},
        {QStringLiteral("el puerto %1 ya lo usa «%2»"), QStringLiteral("port %1 is already used by “%2”")},
        {QStringLiteral("Detén el otro programa o cambia el puerto. Para iniciar igual: --forzar"), QStringLiteral("Stop the other program or change the port. To start anyway: --force")},
        {QStringLiteral("%1 no pudo iniciar (%2/%3). Revisa: servipanel logs %4"), QStringLiteral("%1 couldn't start (%2/%3). Check: servipanel logs %4")},
        {QStringLiteral("iniciado"), QStringLiteral("started")},
        {QStringLiteral("detenido"), QStringLiteral("stopped")},
        {QStringLiteral("reiniciado"), QStringLiteral("restarted")},
        {QStringLiteral("se iniciará al encender la PC"), QStringLiteral("will start when the PC boots")},
        {QStringLiteral("ya no se iniciará al encender la PC"), QStringLiteral("won't start when the PC boots anymore")},
        {QStringLiteral("No encontré servicios de desarrollo instalados."), QStringLiteral("No development services installed were found.")},
        {QStringLiteral("SERVICIO"), QStringLiteral("SERVICE")},
        {QStringLiteral("ESTADO"), QStringLiteral("STATUS")},
        {QStringLiteral("AL INICIAR"), QStringLiteral("ON BOOT")},
        {QStringLiteral("PUERTOS"), QStringLiteral("PORTS")},
        {QStringLiteral("UNIDAD"), QStringLiteral("UNIT")},
        {QStringLiteral("sí"), QStringLiteral("yes")},
        {QStringLiteral("no"), QStringLiteral("no")},
        {QStringLiteral("No instalados: %1"), QStringLiteral("Not installed: %1")},
        {QStringLiteral("No hay servicios instalados o tu nombre de usuario no es compatible."), QStringLiteral("No services installed, or your user name isn't supported.")},
        {QStringLiteral("No hay grupos. Créalos desde la ventana (＋ Crear grupo)."), QStringLiteral("No groups yet. Create them from the window (＋ Create group).")},
        {QStringLiteral("Uso: servipanel group list|start|stop GRUPO"), QStringLiteral("Usage: servipanel group list|start|stop GROUP")},
        {QStringLiteral("No existe el grupo «%1». Usa «servipanel group list»."), QStringLiteral("There's no group “%1”. Use “servipanel group list”.")},
        {QStringLiteral("ya estaba activo"), QStringLiteral("was already running")},
        {QStringLiteral("ya estaba detenido"), QStringLiteral("was already stopped")},
        {QStringLiteral("Falta el servicio. Ejemplo: servipanel %1 mariadb"), QStringLiteral("Missing the service. Example: servipanel %1 mariadb")},
        {QStringLiteral("No encontré el servicio «%1» instalado. Usa «servipanel list» para ver los disponibles."), QStringLiteral("Couldn't find an installed service “%1”. Use “servipanel list” to see the available ones.")},
        {QStringLiteral("Estado:"), QStringLiteral("Status:")},
        {QStringLiteral("Al iniciar:"), QStringLiteral("On boot:")},
        {QStringLiteral("se inicia solo"), QStringLiteral("starts on its own")},
        {QStringLiteral("no se inicia solo"), QStringLiteral("doesn't start on its own")},
        {QStringLiteral("Puertos:"), QStringLiteral("Ports:")},
        {QStringLiteral("Memoria:"), QStringLiteral("Memory:")},
        {QStringLiteral("Encendido:"), QStringLiteral("Uptime:")},
        {QStringLiteral("hace %1"), QStringLiteral("%1 ago")},
        {QStringLiteral("Motivo:"), QStringLiteral("Reason:")},
        {QStringLiteral("revisa: servipanel logs %1"), QStringLiteral("check: servipanel logs %1")},
        {QStringLiteral("¿Primera vez? Prepara los datos con: servipanel prepare %1"), QStringLiteral("First time? Set up the data with: servipanel prepare %1")},
        {QStringLiteral("Solo para MariaDB y PostgreSQL."), QStringLiteral("Only for MariaDB and PostgreSQL.")},
        {QStringLiteral("Preparando %1 (te va a pedir la contraseña)…"), QStringLiteral("Setting up %1 (it will ask for your password)…")},
        {QStringLiteral("Listo. Ahora: servipanel start %1"), QStringLiteral("Done. Now: servipanel start %1")},
        {QStringLiteral("Ya estaba preparado; no se tocó nada."), QStringLiteral("It was already set up; nothing was touched.")},
        {QStringLiteral("No se pudo preparar (%1)."), QStringLiteral("Couldn't set it up (%1).")},
        {QStringLiteral("Registro de %1 — ServiPanel"), QStringLiteral("%1 log — ServiPanel")},
        {QStringLiteral("Registro de %1"), QStringLiteral("%1 log")},
        {QStringLiteral("Se actualiza solo cada 2 segundos."), QStringLiteral("Refreshes every 2 seconds.")},
        {QStringLiteral("Copiar"), QStringLiteral("Copy")},
        {QStringLiteral("Cerrar"), QStringLiteral("Close")},
        {QStringLiteral("Puede que falten líneas: tu usuario no puede leer todo el registro del sistema. Agrégalo al grupo systemd-journal (o wheel) y vuelve a iniciar sesión."), QStringLiteral("Some lines may be missing: your user can't read the whole system log. Add it to the systemd-journal (or wheel) group and log in again.")},
        {QStringLiteral("(Todavía no hay registros de %1)"), QStringLiteral("(No log entries for %1 yet)")},
        {QStringLiteral("No encontré journalctl."), QStringLiteral("journalctl wasn't found.")},
        {QStringLiteral("Opción desconocida: %1"), QStringLiteral("Unknown option: %1")},
        {QStringLiteral("Servicios de desarrollo de tu PC"), QStringLiteral("Development services on your PC")},
        {QStringLiteral("⚙ Ajustes"), QStringLiteral("⚙ Settings")},
        {QStringLiteral("Ajustes de ServiPanel"), QStringLiteral("ServiPanel settings")},
        {QStringLiteral("Ajustes — ServiPanel"), QStringLiteral("Settings — ServiPanel")},
        {QStringLiteral("＋ Agregar servicio"), QStringLiteral("＋ Add service")},
        {QStringLiteral("Agregar un servicio que no está en la lista"), QStringLiteral("Add a service that isn't on the list")},
        {QStringLiteral("Agregar cualquier servicio de systemd (por ejemplo, tu propia API)"), QStringLiteral("Add any systemd service (for example, your own API)")},
        {QStringLiteral("Iniciar y detener sin pedir contraseña"), QStringLiteral("Start and stop without asking for a password")},
        {QStringLiteral("Actualizar"), QStringLiteral("Update")},
        {QStringLiteral("Actualizar la lista de servicios que no piden contraseña"), QStringLiteral("Update the list of services that don't ask for a password")},
        {QStringLiteral("Abrir ServiPanel junto al reloj al iniciar sesión"), QStringLiteral("Open ServiPanel in the tray when I log in")},
        {QStringLiteral("Al cerrar, seguir junto al reloj si hay servicios activos"), QStringLiteral("When closing, stay in the tray if services are running")},
        {QStringLiteral("Avisarme si un servicio se detiene solo"), QStringLiteral("Notify me if a service stops on its own")},
        {QStringLiteral("Ícono junto al reloj:"), QStringLiteral("Tray icon:")},
        {QStringLiteral("Monocromo (según el panel)"), QStringLiteral("Monochrome (matches the panel)")},
        {QStringLiteral("Monocromo claro (panel oscuro)"), QStringLiteral("Light monochrome (dark panel)")},
        {QStringLiteral("Monocromo oscuro (panel claro)"), QStringLiteral("Dark monochrome (light panel)")},
        {QStringLiteral("A color"), QStringLiteral("Color")},
        {QStringLiteral("Idioma:"), QStringLiteral("Language:")},
        {QStringLiteral("Según el sistema"), QStringLiteral("System default")},
        {QStringLiteral("El idioma se aplica al volver a abrir ServiPanel. ¿Reiniciarlo ahora?"), QStringLiteral("The language applies when ServiPanel is reopened. Restart it now?")},
        {QStringLiteral("No encontré servicios de desarrollo instalados.\nInstala alguno con tu gestor de paquetes (por ejemplo: sudo pacman -S mariadb) o agrega tu propio servicio con «＋ Agregar servicio»."), QStringLiteral("No development services installed were found.\nInstall one with your package manager (for example: sudo pacman -S mariadb) or add your own service with “＋ Add service”.")},
        {QStringLiteral("Grupos:"), QStringLiteral("Groups:")},
        {QStringLiteral("Grupo %1: iniciar o detener todos sus servicios"), QStringLiteral("Group %1: start or stop all its services")},
        {QStringLiteral("▶ Iniciar todos"), QStringLiteral("▶ Start all")},
        {QStringLiteral("■ Detener todos"), QStringLiteral("■ Stop all")},
        {QStringLiteral("Editar…"), QStringLiteral("Edit…")},
        {QStringLiteral("Borrar"), QStringLiteral("Delete")},
        {QStringLiteral("＋ Crear grupo (ej. LAMP)"), QStringLiteral("＋ Create group (e.g. LAMP)")},
        {QStringLiteral("＋ Grupo"), QStringLiteral("＋ Group")},
        {QStringLiteral("Crear un grupo de servicios para iniciarlos juntos"), QStringLiteral("Create a group of services to start them together")},
        {QStringLiteral("Iniciar o detener %1"), QStringLiteral("Start or stop %1")},
        {QStringLiteral("Puertos"), QStringLiteral("Ports")},
        {QStringLiteral("Puerto"), QStringLiteral("Port")},
        {QStringLiteral("Leído de %1"), QStringLiteral("Read from %1")},
        {QStringLiteral("Memoria"), QStringLiteral("Memory")},
        {QStringLiteral("CPU"), QStringLiteral("CPU")},
        {QStringLiteral("Encendido"), QStringLiteral("Uptime")},
        {QStringLiteral("¿Es la primera vez que la usas? Puede que falte preparar los datos."), QStringLiteral("First time using it? The data may need to be set up first.")},
        {QStringLiteral("Preparar"), QStringLiteral("Set up")},
        {QStringLiteral("Preparar los datos de %1 por primera vez"), QStringLiteral("Set up %1's data for the first time")},
        {QStringLiteral("Reiniciar"), QStringLiteral("Restart")},
        {QStringLiteral("Reiniciar %1"), QStringLiteral("Restart %1")},
        {QStringLiteral("Registro"), QStringLiteral("Log")},
        {QStringLiteral("Ver el registro de %1"), QStringLiteral("View %1's log")},
        {QStringLiteral("Navegador"), QStringLiteral("Browser")},
        {QStringLiteral("Abrir %1 en el navegador"), QStringLiteral("Open %1 in the browser")},
        {QStringLiteral("Más"), QStringLiteral("More")},
        {QStringLiteral("Más opciones de %1"), QStringLiteral("More options for %1")},
        {QStringLiteral("Abrir consola (%1)"), QStringLiteral("Open console (%1)")},
        {QStringLiteral("No encontré una terminal. Ejecuta a mano: %1"), QStringLiteral("No terminal found. Run it manually: %1")},
        {QStringLiteral("Abrir %1"), QStringLiteral("Open %1")},
        {QStringLiteral("Preparar los datos (primera vez)…"), QStringLiteral("Set up the data (first time)…")},
        {QStringLiteral("Abrir carpeta de configuración (%1)"), QStringLiteral("Open configuration folder (%1)")},
        {QStringLiteral("Copiar el nombre de la unidad (%1)"), QStringLiteral("Copy the unit name (%1)")},
        {QStringLiteral("Quitar de la lista (no desinstala nada)"), QStringLiteral("Remove from the list (uninstalls nothing)")},
        {QStringLiteral("Iniciar al encender la PC"), QStringLiteral("Start when the PC boots")},
        {QStringLiteral("Iniciar %1 al encender la PC"), QStringLiteral("Start %1 when the PC boots")},
        {QStringLiteral("Falló"), QStringLiteral("Failed")},
        {QStringLiteral("Iniciando…"), QStringLiteral("Starting…")},
        {QStringLiteral("Deteniendo…"), QStringLiteral("Stopping…")},
        {QStringLiteral("Activo"), QStringLiteral("Running")},
        {QStringLiteral("Detenido"), QStringLiteral("Stopped")},
        {QStringLiteral(" (%1) — mira el registro"), QStringLiteral(" (%1) — check the log")},
        {QStringLiteral("✓ = está recibiendo conexiones"), QStringLiteral("✓ = accepting connections")},
        {QStringLiteral("Ningún puerto responde todavía"), QStringLiteral("No port is responding yet")},
        {QStringLiteral("%1 no pudo iniciar"), QStringLiteral("%1 couldn't start")},
        {QStringLiteral("Revisa el registro para ver el error."), QStringLiteral("Check the log to see the error.")},
        {QStringLiteral("%1 se detuvo"), QStringLiteral("%1 stopped")},
        {QStringLiteral("Falló: revisa el registro."), QStringLiteral("Failed: check the log.")},
        {QStringLiteral("• %1: el puerto %2 ya lo usa otro programa"), QStringLiteral("• %1: port %2 is already used by another program")},
        {QStringLiteral("• %1: el puerto %2 ya lo usa «%3»"), QStringLiteral("• %1: port %2 is already used by “%3”")},
        {QStringLiteral("Puertos ocupados:\n%1\n\nSi lo inicias así, probablemente falle. Detén el otro programa o cambia el puerto. ¿Iniciar igual?"), QStringLiteral("Ports in use:\n%1\n\nIf you start it like this, it will probably fail. Stop the other program or change the port. Start anyway?")},
        {QStringLiteral("No se pudo iniciar %1: %2"), QStringLiteral("Couldn't start %1: %2")},
        {QStringLiteral("No se pudo detener %1: %2"), QStringLiteral("Couldn't stop %1: %2")},
        {QStringLiteral("No se pudo reiniciar %1: %2"), QStringLiteral("Couldn't restart %1: %2")},
        {QStringLiteral("No se pudo cambiar el inicio automático de %1: %2"), QStringLiteral("Couldn't change autostart for %1: %2")},
        {QStringLiteral("Agregar servicio"), QStringLiteral("Add service")},
        {QStringLiteral("Nombre del servicio de systemd (por ejemplo: mi-api o mi-api.service):"), QStringLiteral("systemd service name (for example: my-api or my-api.service):")},
        {QStringLiteral("«%1» no es un nombre de servicio válido."), QStringLiteral("“%1” isn't a valid service name.")},
        {QStringLiteral("No encontré el servicio %1 en el sistema. Comprueba el nombre con:\nsystemctl list-unit-files --type=service"), QStringLiteral("Couldn't find the service %1 on this system. Check the name with:\nsystemctl list-unit-files --type=service")},
        {QStringLiteral("Puertos que usa %1, separados por coma (opcional, para saber si responde):"), QStringLiteral("Ports used by %1, comma-separated (optional, to know whether it responds):")},
        {QStringLiteral("Nuevo grupo"), QStringLiteral("New group")},
        {QStringLiteral("Editar grupo"), QStringLiteral("Edit group")},
        {QStringLiteral("Nombre del grupo:"), QStringLiteral("Group name:")},
        {QStringLiteral("Servicios que se inician y detienen juntos:"), QStringLiteral("Services that start and stop together:")},
        {QStringLiteral("Guardar"), QStringLiteral("Save")},
        {QStringLiteral("Cancelar"), QStringLiteral("Cancel")},
        {QStringLiteral("El grupo necesita un nombre y al menos un servicio."), QStringLiteral("The group needs a name and at least one service.")},
        {QStringLiteral("Esto crea las bases de datos internas de MariaDB (mariadb-install-db), como pide la guía de Arch.\nSi ya estaban creadas, no se toca nada.\n\nTe va a pedir la contraseña. ¿Continuar?"), QStringLiteral("This creates MariaDB's internal databases (mariadb-install-db), as the Arch guide says.\nIf they already exist, nothing is touched.\n\nIt will ask for your password. Continue?")},
        {QStringLiteral("Esto crea la carpeta de datos de PostgreSQL (initdb), como pide la guía de Arch.\nSi ya estaba creada, no se toca nada.\n\nTe va a pedir la contraseña. ¿Continuar?"), QStringLiteral("This creates PostgreSQL's data folder (initdb), as the Arch guide says.\nIf it already exists, nothing is touched.\n\nIt will ask for your password. Continue?")},
        {QStringLiteral("Preparar %1"), QStringLiteral("Set up %1")},
        {QStringLiteral("Listo: %1 quedó preparado. ¿Iniciarlo ahora?"), QStringLiteral("Done: %1 is set up. Start it now?")},
        {QStringLiteral("Los datos de %1 ya estaban preparados, así que no se tocó nada. El problema es otro: revisa el registro."), QStringLiteral("%1's data was already set up, so nothing was touched. The problem is something else: check the log.")},
        {QStringLiteral("En esta distribución el paquete ya prepara PostgreSQL solo. El problema es otro: revisa el registro."), QStringLiteral("On this distribution the package already sets PostgreSQL up. The problem is something else: check the log.")},
        {QStringLiteral("Se canceló: no se ingresó la contraseña."), QStringLiteral("Canceled: no password was entered.")},
        {QStringLiteral("No se pudo preparar %1:\n\n%2"), QStringLiteral("Couldn't set up %1:\n\n%2")},
        {QStringLiteral("No disponible: este sistema no tiene polkit con reglas (pkexec y /etc/polkit-1/rules.d)."), QStringLiteral("Not available: this system doesn't have polkit with rules (pkexec and /etc/polkit-1/rules.d).")},
        {QStringLiteral("La lista de servicios cambió: actualiza la regla para incluir los nuevos."), QStringLiteral("The service list changed: update the rule to include the new ones.")},
        {QStringLiteral("Activo para %1 servicio(s), solo en tu sesión. Activar el inicio al encender la PC sigue pidiendo contraseña."), QStringLiteral("Active for %1 service(s), only in your session. Enabling start on boot still asks for a password.")},
        {QStringLiteral("Te pide la contraseña una vez para instalar una regla de polkit limitada a tu usuario y a estos servicios."), QStringLiteral("Asks for your password once to install a polkit rule limited to your user and these services.")},
        {QStringLiteral("No hay servicios para incluir en la regla."), QStringLiteral("There are no services to include in the rule.")},
        {QStringLiteral("Tu nombre de usuario no es compatible con la regla de polkit."), QStringLiteral("Your user name isn't supported by the polkit rule.")},
        {QStringLiteral("No pude preparar la regla."), QStringLiteral("Couldn't prepare the rule.")},
        {QStringLiteral("No pude ejecutar pkexec."), QStringLiteral("Couldn't run pkexec.")},
        {QStringLiteral("Listo: ya puedes iniciar y detener estos servicios sin contraseña."), QStringLiteral("Done: you can now start and stop these services without a password.")},
        {QStringLiteral("Listo: se quitó la regla; vuelve a pedir contraseña."), QStringLiteral("Done: the rule was removed; it asks for a password again.")},
        {QStringLiteral("No se pudo cambiar la regla de polkit (código %1)."), QStringLiteral("Couldn't change the polkit rule (code %1).")},
        {QStringLiteral("ServiPanel ya no se abrirá al iniciar sesión."), QStringLiteral("ServiPanel won't open when you log in anymore.")},
        {QStringLiteral("No pude crear %1."), QStringLiteral("Couldn't create %1.")},
        {QStringLiteral("Listo: ServiPanel se abrirá junto al reloj al iniciar sesión."), QStringLiteral("Done: ServiPanel will open in the tray when you log in.")},
        {QStringLiteral("Servicios"), QStringLiteral("Services")},
        {QStringLiteral("(sin servicios)"), QStringLiteral("(no services)")},
        {QStringLiteral("Grupos"), QStringLiteral("Groups")},
        {QStringLiteral("▶ Iniciar %1"), QStringLiteral("▶ Start %1")},
        {QStringLiteral("■ Detener %1"), QStringLiteral("■ Stop %1")},
        {QStringLiteral("Abrir ServiPanel"), QStringLiteral("Open ServiPanel")},
        {QStringLiteral("Salir"), QStringLiteral("Quit")},
        {QStringLiteral("ServiPanel sigue junto al reloj"), QStringLiteral("ServiPanel is still in the tray")},
        {QStringLiteral("Desde ahí puedes iniciar y detener los servicios."), QStringLiteral("From there you can start and stop the services.")}
    };
    return dict;
}

void resolve()
{
    if (!g_lang.isEmpty())
        return;
    QString s = qEnvironmentVariable("SERVIPANEL_LANG");
    if (s.isEmpty())
        s = QSettings(QStringLiteral("servipanel"), QStringLiteral("servipanel")).value(QStringLiteral("language"), QStringLiteral("auto")).toString();
    I18n::setLanguage(s);
}
} // namespace

namespace I18n {

void setLanguage(const QString &lang)
{
    g_setting = (lang == QLatin1String("es") || lang == QLatin1String("en")) ? lang : QStringLiteral("auto");
    if (g_setting == QLatin1String("auto"))
        g_lang = QLocale::system().language() == QLocale::Spanish ? QStringLiteral("es") : QStringLiteral("en");
    else
        g_lang = g_setting;
}

QString language()
{
    resolve();
    return g_lang;
}

QString setting()
{
    resolve();
    return g_setting;
}

QStringList keys()
{
    return english().keys();
}

} // namespace I18n

QString T(const char *spanish)
{
    const QString es = QString::fromUtf8(spanish);
    if (I18n::language() != QLatin1String("en"))
        return es;
    return english().value(es, es);
}
