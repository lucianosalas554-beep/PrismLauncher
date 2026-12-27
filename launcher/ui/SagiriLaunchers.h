// SPDX-License-Identifier: GPL-3.0-only
// Deteccion de instancias de otros launchers (Prism Launcher, PolyMC, Modrinth App) para usarlas en SagiriPrism sin copiar archivos.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace Sagiri {

// Perfil de la app de Modrinth
struct ExternalInstance {
    QString name, path, mc, loader, loaderVersion, iconPath;
    bool linked = false;
};

// Carpeta de instancias de Prism Launcher, PolyMC u otro launcher con el mismo formato
struct ExternalPrismDir {
    QString source, dir;
    int count = 0;
    bool added = false;
};

struct ExternalScan {
    QList<ExternalPrismDir> prismDirs;
    QList<ExternalInstance> modrinth;
    QString modrinthDir;
    QString modrinthError;
    int pending() const;
};

ExternalScan scanExternal();
// Prism y PolyMC: la carpeta se anade a la lista de carpetas de instancias de SagiriPrism (no se copia nada)
void addPrismDir(const QString& dir);
void removePrismDir(const QString& dir);
// Modrinth: crea una instancia que usa la carpeta del perfil original mediante un enlace. Devuelve "" si todo va bien.
QString linkModrinthProfile(const ExternalInstance& e);
// Si la ruta es un enlace (junction o symlink), lo quita sin tocar los archivos originales.
void unlinkIfLink(const QString& path);

// Otras apps con instancias en una carpeta propia. Se vinculan igual que las de Modrinth (con linkModrinthProfile).
QList<ExternalInstance> scanCurseForge();
QList<ExternalInstance> scanATLauncher();
QList<ExternalInstance> scanGDLauncher();

}  // namespace Sagiri
