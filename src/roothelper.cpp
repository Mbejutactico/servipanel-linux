#include "roothelper.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <memory>
#include <unistd.h>

namespace RootHelper {

// Carpeta solo tuya: la copia se ejecuta como root, así que nadie más tiene que poder cambiarla
static bool privateDir(const QString &dir)
{
    const QFileInfo fi(dir);
    return fi.isDir() && !fi.isSymLink() && fi.ownerId() == getuid()
        && (fi.permissions() & (QFileDevice::WriteGroup | QFileDevice::WriteOther)) == 0;
}

static QString helperDir()
{
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!run.isEmpty() && privateDir(run)) {
        const QString dir = run + QStringLiteral("/servipanel");
        QDir().mkpath(dir);
        QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        if (privateDir(dir))
            return dir;
    }
    // Sin carpeta privada de la sesión: una temporal con nombre al azar (0700), mientras ServiPanel esté abierto
    static std::unique_ptr<QTemporaryDir> tmp;
    if (!tmp)
        tmp = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/servipanel-ayudante-XXXXXX"));
    return tmp->isValid() && privateDir(tmp->path()) ? tmp->path() : QString();
}

QString path()
{
    const QString dir = helperDir();
    if (dir.isEmpty())
        return {};
    const QString p = dir + QStringLiteral("/servipanel-root");
    QFile::remove(p);
    if (!QFile::copy(QStringLiteral(":/servipanel-root.sh"), p))
        return {};
    QFile::setPermissions(p, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return p;
}

QStringList command(const QStringList &args)
{
    const QString helper = path();
    if (helper.isEmpty())
        return {};
    if (qEnvironmentVariableIntValue("SERVIPANEL_NO_PKEXEC") == 1)
        return QStringList{QStringLiteral("/bin/bash"), helper} + args;
    // Para el CI: "sudo -n" en vez de la ventanita (el ayudante sabe quién es por SUDO_UID)
    if (qEnvironmentVariable("SERVIPANEL_ELEVATE") == QLatin1String("sudo"))
        return QStringList{QStringLiteral("sudo"), QStringLiteral("-n"), QStringLiteral("/bin/bash"), helper} + args;
    QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty())
        pkexec = QStringLiteral("pkexec");
    return QStringList{pkexec, QStringLiteral("/usr/bin/env"), QStringLiteral("SERVIPANEL_VERSION=" SERVIPANEL_VERSION),
                       QStringLiteral("/bin/bash"), helper} + args;
}

} // namespace RootHelper
