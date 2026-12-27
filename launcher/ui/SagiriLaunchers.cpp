// SPDX-License-Identifier: GPL-3.0-only
#include "SagiriLaunchers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVersionNumber>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "SagiriCore.h"
#include "icons/IconList.h"
#include "settings/SettingsObject.h"

namespace Sagiri {

namespace {

QString roamingDir()
{
#ifdef Q_OS_WIN
    const QString a = qEnvironmentVariable("APPDATA");
    if (!a.isEmpty())
        return QDir::fromNativeSeparators(a);
#endif
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

QString ownInstanceDir()
{
    QString base = APPLICATION->settings()->get("InstanceDir").toString();
    if (QDir::isRelativePath(base))
        base = QDir(APPLICATION->dataRoot()).absoluteFilePath(base);
    return base;
}

QString slugOfName(const QString& name)
{
    QString s = name.normalized(QString::NormalizationForm_D);
    s.remove(QRegularExpression("[^A-Za-z0-9._ -]"));
    s = s.trimmed();
    s.replace(' ', '-');
    return s.isEmpty() ? QString("instancia") : s.left(40);
}

int countPrismInstances(const QString& dir)
{
    int n = 0;
    const QFileInfoList subs = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : subs) {
        if (QFileInfo::exists(QDir(fi.absoluteFilePath()).filePath("instance.cfg")))
            ++n;
    }
    return n;
}

QString canon(const QString& p)
{
    const QString c = QDir(p).canonicalPath();
    return c.isEmpty() ? QDir::cleanPath(p) : c;
}

bool makeDirLink(const QString& link, const QString& target, QString* err)
{
#ifdef Q_OS_WIN
    // Un "junction" no necesita permisos de administrador.
    QProcess p;
    p.setProgram("cmd.exe");
    p.setNativeArguments(QString("/c mklink /J \"%1\" \"%2\"").arg(QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)));
    p.start();
    if (!p.waitForFinished(20000) || p.exitCode() != 0) {
        if (err)
            *err = QString::fromLocal8Bit(p.readAllStandardError() + p.readAllStandardOutput()).trimmed();
        return false;
    }
    return true;
#else
    if (!QFile::link(target, link)) {
        if (err)
            *err = QObject::tr("no se pudo crear el enlace simbolico");
        return false;
    }
    return true;
#endif
}

QList<ExternalInstance> readModrinthProfiles(const QString& appDir, QString* error)
{
    QList<ExternalInstance> out;
    const QString dbPath = QDir(appDir).filePath("app.db");
    if (!QFileInfo::exists(dbPath)) {
        if (error)
            *error = QObject::tr("No encontre app.db en %1").arg(QDir::toNativeSeparators(appDir));
        return out;
    }
    QTemporaryDir tmp;  // copia de la base de datos: asi no se bloquea ni se toca mientras Modrinth esta abierta
    if (!tmp.isValid()) {
        if (error)
            *error = QObject::tr("No pude crear una carpeta temporal.");
        return out;
    }
    for (const QString& suffix : { QString(), QString("-wal"), QString("-shm") }) {
        if (QFileInfo::exists(dbPath + suffix))
            QFile::copy(dbPath + suffix, tmp.filePath("app.db" + suffix));
    }
    const QString conn = "sagiri_modrinth_" + QString::number(quintptr(&tmp));
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(tmp.filePath("app.db"));
        if (!db.open()) {
            if (error)
                *error = QObject::tr("No pude abrir la base de datos de Modrinth: %1").arg(db.lastError().text());
        } else {
            QSqlQuery q(db);
            if (q.exec("SELECT * FROM profiles")) {
                const QSqlRecord rec = q.record();
                auto col = [&rec](std::initializer_list<const char*> names) {
                    for (const char* n : names) {
                        const int i = rec.indexOf(QString::fromLatin1(n));
                        if (i >= 0)
                            return i;
                    }
                    return -1;
                };
                const int cPath = col({ "path" }), cName = col({ "name" }), cIcon = col({ "icon_path" }), cMc = col({ "game_version" });
                const int cLoader = col({ "mod_loader", "loader" }), cLv = col({ "mod_loader_version", "loader_version" });
                while (q.next()) {
                    ExternalInstance e;
                    const QString folder = cPath >= 0 ? q.value(cPath).toString() : QString();
                    e.path = QFileInfo(folder).isAbsolute() ? folder : QDir(appDir).filePath("profiles/" + folder);
                    e.name = cName >= 0 ? q.value(cName).toString() : folder;
                    e.iconPath = cIcon >= 0 ? q.value(cIcon).toString() : QString();
                    e.mc = cMc >= 0 ? q.value(cMc).toString() : QString();
                    e.loader = cLoader >= 0 ? q.value(cLoader).toString().toLower() : QString();
                    e.loaderVersion = cLv >= 0 ? q.value(cLv).toString() : QString();
                    if (e.name.isEmpty())
                        e.name = QFileInfo(e.path).fileName();
                    if (QFileInfo(e.path).isDir())
                        out << e;
                }
            } else if (error) {
                *error = QObject::tr("No pude leer los perfiles de Modrinth: %1").arg(q.lastError().text());
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return out;
}

void guessFromLog(ExternalInstance& e);

// Plan B: se listan las carpetas de profiles aunque no se pueda leer app.db.
QList<ExternalInstance> readModrinthFolders(const QString& appDir)
{
    QList<ExternalInstance> out;
    const QFileInfoList subs = QDir(QDir(appDir).filePath("profiles")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : subs) {
        ExternalInstance e;
        e.path = fi.absoluteFilePath();
        e.name = fi.fileName();
        guessFromLog(e);
        out << e;
    }
    return out;
}

// Si no se puede leer la base de datos de Modrinth, se deduce la version y el cargador del registro de la ultima partida.
void guessFromLog(ExternalInstance& e)
{
    QFile f(QDir(e.path).filePath("logs/latest.log"));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QString text = QString::fromUtf8(f.read(400000));
    QRegularExpressionMatch m = QRegularExpression("Loading Minecraft (\\S+) with Fabric Loader (\\S+)").match(text);
    if (m.hasMatch()) {
        e.mc = m.captured(1);
        e.loader = "fabric";
        e.loaderVersion = m.captured(2);
        return;
    }
    m = QRegularExpression("Loading Minecraft (\\S+) with Quilt Loader (\\S+)").match(text);
    if (m.hasMatch()) {
        e.mc = m.captured(1);
        e.loader = "quilt";
        e.loaderVersion = m.captured(2);
        return;
    }
    const QRegularExpressionMatch mc = QRegularExpression("--fml\\.mcVersion,\\s*([^,\\]\\s]+)").match(text);
    m = QRegularExpression("--fml\\.neoForgeVersion,\\s*([^,\\]\\s]+)").match(text);
    if (m.hasMatch() && mc.hasMatch()) {
        e.mc = mc.captured(1);
        e.loader = "neoforge";
        e.loaderVersion = m.captured(1);
        return;
    }
    m = QRegularExpression("--fml\\.forgeVersion,\\s*([^,\\]\\s]+)").match(text);
    if (m.hasMatch() && mc.hasMatch()) {
        e.mc = mc.captured(1);
        e.loader = "forge";
        e.loaderVersion = m.captured(1);
    }
}

QString readFirstLine(const QString& file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(f.readLine()).trimmed();
}

}  // namespace

int ExternalScan::pending() const
{
    int n = 0;
    for (const auto& d : prismDirs)
        n += d.added ? 0 : d.count;
    for (const auto& m : modrinth)
        n += m.linked ? 0 : 1;
    return n;
}

// Arregla instancias vinculadas creadas antes: se quita el componente "intermediary" escrito a mano para Minecraft 26 o mas nuevo
// (no existe y la instancia no cargaba). Prism lo agrega solo cuando el cargador lo necesita.
static void fixLinkedPacks()
{
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        const QString root = list->at(i)->instanceRoot();
        if (!QFileInfo::exists(QDir(root).filePath("sagiri-link.txt")))
            continue;
        QFile f(QDir(root).filePath("mmc-pack.json"));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        const QJsonArray comps = obj.value("components").toArray();
        QString mc;
        for (const QJsonValue& v : comps) {
            if (v.toObject().value("uid").toString() == "net.minecraft")
                mc = v.toObject().value("version").toString();
        }
        if (QVersionNumber::fromString(mc).majorVersion() < 26)
            continue;
        QJsonArray keep;
        bool changed = false;
        for (const QJsonValue& v : comps) {
            if (v.toObject().value("uid").toString() == "net.fabricmc.intermediary") {
                changed = true;
                continue;
            }
            keep.append(v);
        }
        if (!changed)
            continue;
        obj["components"] = keep;
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(obj).toJson());
            f.close();
        }
    }
}

ExternalScan scanExternal()
{
    fixLinkedPacks();
    ExternalScan sc;
    const QString roam = roamingDir();
    const QString ours = canon(ownInstanceDir());
    QStringList added;
    for (const QString& d : APPLICATION->settings()->get("AdditionalInstanceDirs").toStringList())
        added << canon(d);

    struct Cand {
        QString source, base, cfg;
    };
    QList<Cand> cands = { { "Prism Launcher", roam + "/PrismLauncher", "prismlauncher.cfg" }, { "PolyMC", roam + "/PolyMC", "polymc.cfg" } };
    for (const QString& e : Config::get().value("extra_prism_dirs").toStringList())
        cands << Cand{ QObject::tr("Carpeta elegida"), e, QString() };

    QSet<QString> seen;
    for (const Cand& c : cands) {
        QString instDir = c.base + "/instances";
        if (!c.cfg.isEmpty() && QFileInfo::exists(c.base + "/" + c.cfg)) {
            QSettings s(c.base + "/" + c.cfg, QSettings::IniFormat);
            const QString v = s.value("General/InstanceDir").toString();
            if (!v.isEmpty())
                instDir = QDir::isRelativePath(v) ? c.base + "/" + v : v;
        } else if (c.cfg.isEmpty()) {
            instDir = c.base;
            if (countPrismInstances(instDir) == 0 && QDir(c.base + "/instances").exists())
                instDir = c.base + "/instances";
        }
        if (!QDir(instDir).exists())
            continue;
        const QString cd = canon(instDir);
        if (cd == ours || seen.contains(cd))
            continue;
        seen.insert(cd);
        const int n = countPrismInstances(cd);
        if (n == 0)
            continue;
        ExternalPrismDir d;
        d.source = c.source;
        d.dir = cd;
        d.count = n;
        d.added = added.contains(cd);
        sc.prismDirs << d;
    }

    // Modrinth App
    QString mdir = Config::get().value("modrinth_dir").toString();
    if (mdir.isEmpty() || (!QFileInfo::exists(mdir + "/app.db") && !QDir(mdir + "/profiles").exists()))
        mdir = roam + "/ModrinthApp";
    if (QFileInfo::exists(mdir + "/app.db") || QDir(mdir + "/profiles").exists()) {
        sc.modrinthDir = mdir;
        sc.modrinth = readModrinthProfiles(mdir, &sc.modrinthError);
        if (sc.modrinth.isEmpty()) {  // plan B: las carpetas de profiles
            sc.modrinth = readModrinthFolders(mdir);
            if (!sc.modrinth.isEmpty() && !sc.modrinthError.isEmpty())
                sc.modrinthError += QObject::tr(" (se muestran las carpetas de profiles; la version se deduce del registro de la ultima partida)");
        }
        QSet<QString> linkedPaths;
        auto* list = APPLICATION->instances();
        for (int i = 0; i < list->count(); ++i) {
            const QString l = readFirstLine(QDir(list->at(i)->instanceRoot()).filePath("sagiri-link.txt"));
            if (!l.isEmpty())
                linkedPaths.insert(canon(l));
        }
        for (auto& m : sc.modrinth)
            m.linked = linkedPaths.contains(canon(m.path));
    }
    return sc;
}

void addPrismDir(const QString& dir)
{
    QStringList l = APPLICATION->settings()->get("AdditionalInstanceDirs").toStringList();
    const QString c = canon(dir);
    for (const QString& x : l) {
        if (canon(x) == c)
            return;
    }
    l << c;
    APPLICATION->settings()->set("AdditionalInstanceDirs", l);
}

void removePrismDir(const QString& dir)
{
    QStringList l = APPLICATION->settings()->get("AdditionalInstanceDirs").toStringList();
    const QString c = canon(dir);
    QStringList keep;
    for (const QString& x : l) {
        if (canon(x) != c)
            keep << x;
    }
    APPLICATION->settings()->set("AdditionalInstanceDirs", keep);
}

void unlinkIfLink(const QString& path)
{
    const QFileInfo fi(path);
    if (!fi.isDir())
        return;
    const QString real = fi.canonicalFilePath();
    const bool same = real.compare(QDir::cleanPath(fi.absoluteFilePath()), Qt::CaseInsensitive) == 0;
    if (same && !fi.isSymLink())
        return;  // es una carpeta normal: no se toca
    QDir().rmdir(path);  // en Windows quita el junction sin tocar los archivos originales
    if (fi.isSymLink())
        QFile::remove(path);
}

QString linkModrinthProfile(const ExternalInstance& e)
{
    if (e.mc.isEmpty())
        return QObject::tr("No se conoce la version de Minecraft de este perfil: abrelo una vez en Modrinth y pulsa Buscar de nuevo.");
    if (!e.loader.isEmpty() && e.loader != "vanilla" && e.loaderVersion.isEmpty())
        return QObject::tr("No se conoce la version del cargador (%1) de este perfil.").arg(e.loader);
    const QString base = ownInstanceDir();
    const QString folder = slugOfName(e.name);
    QString full = QDir(base).filePath(folder);
    int n = 2;
    while (QFileInfo::exists(full))
        full = QDir(base).filePath(folder + "-" + QString::number(n++));
    if (!QDir().mkpath(full))
        return QObject::tr("No pude crear la carpeta de la instancia.");
    QString err;
    if (!makeDirLink(QDir(full).filePath("minecraft"), e.path, &err)) {
        QDir(full).removeRecursively();  // aun no hay enlace dentro: no se toca nada mas
        return QObject::tr("No pude enlazar la carpeta del perfil: %1").arg(err);
    }
    // componentes (Minecraft + cargador)
    QJsonArray comps;
    QJsonObject mcc;
    mcc["important"] = true;
    mcc["uid"] = "net.minecraft";
    mcc["version"] = e.mc;
    comps.append(mcc);
    QString uid;
    if (e.loader == "fabric")
        uid = "net.fabricmc.fabric-loader";
    else if (e.loader == "quilt")
        uid = "org.quiltmc.quilt-loader";
    else if (e.loader == "forge")
        uid = "net.minecraftforge";
    else if (e.loader == "neoforge")
        uid = "net.neoforged";
    if (!uid.isEmpty() && !e.loaderVersion.isEmpty()) {
        // (el componente intermediary lo agrega Prism solo si hace falta: para Minecraft 26 en adelante no existe)
        QJsonObject lc;
        lc["uid"] = uid;
        lc["version"] = e.loaderVersion;
        comps.append(lc);
    }
    QJsonObject root;
    root["components"] = comps;
    root["formatVersion"] = 1;
    QFile pack(QDir(full).filePath("mmc-pack.json"));
    if (pack.open(QIODevice::WriteOnly)) {
        pack.write(QJsonDocument(root).toJson());
        pack.close();
    }
    // icono del perfil
    QString iconKey = "default";
    if (!e.iconPath.isEmpty() && QFileInfo::exists(e.iconPath)) {
        const QImage img(e.iconPath);
        if (!img.isNull()) {
            const QString key = "modrinth-" + QFileInfo(full).fileName();
            QTemporaryDir tmp;
            const QString f = tmp.filePath(key + ".png");
            if (tmp.isValid() && img.save(f, "PNG")) {
                APPLICATION->icons()->installIcon(f, key + ".png");
                iconKey = key;
            }
        }
    }
    QFile cfg(QDir(full).filePath("instance.cfg"));
    if (cfg.open(QIODevice::WriteOnly | QIODevice::Text)) {
        cfg.write(QString("[General]\nInstanceType=OneSix\niconKey=%1\nname=%2\n").arg(iconKey, e.name).toUtf8());
        cfg.close();
    }
    QFile mark(QDir(full).filePath("sagiri-link.txt"));  // para saber que esta vinculada y no borrar los archivos originales
    if (mark.open(QIODevice::WriteOnly | QIODevice::Text)) {
        mark.write(QDir::toNativeSeparators(e.path).toUtf8() + "\n");
        mark.close();
    }
    APPLICATION->instances()->loadList();
    return QString();
}

// ------------------------------------------------------------ CurseForge App, ATLauncher y GDLauncher
namespace {
QSet<QString> linkedPathSet()
{
    QSet<QString> s;
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        const QString l = readFirstLine(QDir(list->at(i)->instanceRoot()).filePath("sagiri-link.txt"));
        if (!l.isEmpty())
            s.insert(canon(l));
    }
    return s;
}

// "fabric-0.15.7-1.20.1" -> cargador fabric, version 0.15.7
void splitLoader(const QString& raw, const QString& mc, QString* loader, QString* version)
{
    const int dash = raw.indexOf('-');
    if (dash < 0)
        return;
    *loader = raw.left(dash).toLower();
    QString v = raw.mid(dash + 1);
    if (!mc.isEmpty() && v.endsWith("-" + mc))
        v.chop(mc.size() + 1);
    if (!mc.isEmpty() && v.startsWith(mc + "-"))
        v = v.mid(mc.size() + 1);
    *version = v;
}
}  // namespace

QList<ExternalInstance> scanCurseForge()
{
    QList<ExternalInstance> out;
    QStringList roots;
    const QString custom = Config::get().value("curseforge_dir").toString();
    if (!custom.isEmpty())
        roots << custom;
    roots << QDir::homePath() + "/curseforge/minecraft/Instances";
    const QSet<QString> linked = linkedPathSet();
    QSet<QString> seen;
    for (const QString& root : roots) {
        const QFileInfoList dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : dirs) {
            QFile f(QDir(fi.absoluteFilePath()).filePath("minecraftinstance.json"));
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            ExternalInstance e;
            e.path = fi.absoluteFilePath();
            if (seen.contains(canon(e.path)))
                continue;
            seen.insert(canon(e.path));
            e.name = o.value("name").toString(fi.fileName());
            const QJsonObject ml = o.value("baseModLoader").toObject();
            e.mc = o.value("gameVersion").toString(ml.value("minecraftVersion").toString());
            if (!ml.isEmpty())
                splitLoader(ml.value("name").toString(), e.mc, &e.loader, &e.loaderVersion);
            e.linked = linked.contains(canon(e.path));
            out << e;
        }
    }
    return out;
}

QList<ExternalInstance> scanATLauncher()
{
    QList<ExternalInstance> out;
    QStringList roots;
    const QString custom = Config::get().value("atlauncher_dir").toString();
    if (!custom.isEmpty())
        roots << custom + "/instances";
    roots << roamingDir() + "/ATLauncher/instances";
    const QSet<QString> linked = linkedPathSet();
    QSet<QString> seen;
    for (const QString& root : roots) {
        const QFileInfoList dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : dirs) {
            QFile f(QDir(fi.absoluteFilePath()).filePath("instance.json"));
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonObject launcher = o.value("launcher").toObject();
            ExternalInstance e;
            e.path = fi.absoluteFilePath();
            if (seen.contains(canon(e.path)))
                continue;
            seen.insert(canon(e.path));
            e.name = launcher.value("name").toString(fi.fileName());
            e.mc = o.value("id").toString(o.value("minecraftVersion").toString(launcher.value("minecraftVersion").toString()));
            const QJsonObject lv = launcher.value("loaderVersion").toObject();
            e.loader = lv.value("type").toString().toLower();
            e.loaderVersion = lv.value("version").toString();
            e.linked = linked.contains(canon(e.path));
            out << e;
        }
    }
    return out;
}

QList<ExternalInstance> scanGDLauncher()
{
    QList<ExternalInstance> out;
    const QString root = roamingDir() + "/gdlauncher_next/instances";
    const QSet<QString> linked = linkedPathSet();
    const QFileInfoList dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : dirs) {
        QFile f(QDir(fi.absoluteFilePath()).filePath("config.json"));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject loader = QJsonDocument::fromJson(f.readAll()).object().value("loader").toObject();
        ExternalInstance e;
        const QString inner = QDir(fi.absoluteFilePath()).filePath("instance");
        e.path = QFileInfo(inner).isDir() ? inner : fi.absoluteFilePath();
        e.name = fi.fileName();
        e.mc = loader.value("mcVersion").toString();
        e.loader = loader.value("loaderType").toString().toLower();
        e.loaderVersion = loader.value("loaderVersion").toString();
        if (!e.mc.isEmpty() && e.loaderVersion.startsWith(e.mc + "-"))
            e.loaderVersion = e.loaderVersion.mid(e.mc.size() + 1);
        if (e.loader == "vanilla")
            e.loader.clear();
        e.linked = linked.contains(canon(e.path));
        out << e;
    }
    return out;
}

}  // namespace Sagiri
