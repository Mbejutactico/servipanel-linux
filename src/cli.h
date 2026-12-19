#pragma once
#include <QStringList>
// Modo terminal. Devuelve el código de salida.
int runCli(const QStringList &args);
// ¿Los argumentos piden el modo terminal?
bool isCliCommand(const QStringList &args);
void printHelp();
