// SPDX-License-Identifier: GPL-3.0-only
#include "SagiriPages.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QInputDialog>
#include <QJsonValue>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QSet>
#include <QStandardPaths>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>
#include <memory>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "SagiriCore.h"
#include "archive/ArchiveReader.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/skins/SkinRequests.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui/dialogs/skins/SkinManageDialog.h"
#include "ui/dialogs/skins/edit/SkinEditorDialog.h"

namespace {

QScrollArea* wrapScroll(QWidget* inner)
{
    auto* s = new QScrollArea();
    s->setWidgetResizable(true);
    s->setFrameShape(QFrame::NoFrame);
    auto* holder = new QWidget();
    auto* hl = new QVBoxLayout(holder);
    hl->setContentsMargins(0, 0, 12, 0);
    hl->addWidget(inner);
    hl->addStretch(0);
    s->setWidget(holder);
    Sagiri::installSmoothScroll(s);
    return s;
}

QString loaderOf(MinecraftInstance* inst, QString* mc = nullptr)
{
    QString loader;
    if (auto* pp = inst->getPackProfile()) {
        if (mc)
            *mc = pp->getComponentVersion("net.minecraft");
        if (!pp->getComponentVersion("net.neoforged").isEmpty())
            loader = "NeoForge";
        else if (!pp->getComponentVersion("net.minecraftforge").isEmpty())
            loader = "Forge";
        else if (!pp->getComponentVersion("net.fabricmc.fabric-loader").isEmpty())
            loader = "Fabric";
        else if (!pp->getComponentVersion("org.quiltmc.quilt-loader").isEmpty())
            loader = "Quilt";
    }
    return loader;
}

QString kindLabel(const QString& k)
{
    return k == "mod" ? QObject::tr("Mod") : (k == "res" ? QObject::tr("Resource pack") : QObject::tr("Shader"));
}

// Vista frontal del personaje a partir de la textura (cabeza, cuerpo, brazos, piernas y capa exterior).
QPixmap frontView(const QImage& tex, bool slim, int scale)
{
    QImage t = tex.convertToFormat(QImage::Format_ARGB32);
    if (t.size() != QSize(64, 64)) {
        QImage big(64, 64, QImage::Format_ARGB32);
        big.fill(Qt::transparent);
        QPainter bp(&big);
        bp.drawImage(0, 0, t);
        bp.end();
        t = big;
    }
    QImage out(16, 32, QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    QPainter p(&out);
    auto blit = [&](int sx, int sy, int w, int h, int dx, int dy) { p.drawImage(QPoint(dx, dy), t, QRect(sx, sy, w, h)); };
    const int a = slim ? 3 : 4;
    const int rarm[2][2] = { { 44, 20 }, { 44, 36 } }, larm[2][2] = { { 36, 52 }, { 52, 52 } };
    const int rleg[2][2] = { { 4, 20 }, { 4, 36 } }, lleg[2][2] = { { 20, 52 }, { 4, 52 } };
    for (int ov = 0; ov < 2; ++ov) {
        blit(ov ? 40 : 8, 8, 8, 8, 4, 0);
        blit(20, ov ? 36 : 20, 8, 12, 4, 8);
        blit(rarm[ov][0], rarm[ov][1], a, 12, 4 - a, 8);
        blit(larm[ov][0], larm[ov][1], a, 12, 12, 8);
        blit(rleg[ov][0], rleg[ov][1], 4, 12, 4, 20);
        blit(lleg[ov][0], lleg[ov][1], 4, 12, 8, 20);
    }
    p.end();
    return QPixmap::fromImage(out.scaled(16 * scale, 32 * scale, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

QString slugOf(const QString& name)
{
    QString s = name.normalized(QString::NormalizationForm_D);
    s.remove(QRegularExpression("[^A-Za-z0-9._ -]"));
    s = s.trimmed();
    s.replace(' ', '-');
    return s.isEmpty() ? QString("instancia") : s.left(40);
}

bool compatibleWith(const QJsonObject& v, const QString& mc)
{
    for (const auto& r : v.value("requires").toArray()) {
        const QJsonObject o = r.toObject();
        if (o.value("uid").toString() == "net.minecraft" && o.contains("equals") && o.value("equals").toString() != mc)
            return false;
    }
    return true;
}

}  // namespace

// ================================================================ InstancePage
InstancePage::InstancePage(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(Sagiri::makeButton(this, tr("Instancias"), false, [this]() { emit backRequested(); }, "chevl"), 0, Qt::AlignLeft);

    // cabecera
    auto* head = new QHBoxLayout();
    head->setSpacing(16);
    m_icon = new QLabel(this);
    m_icon->setFixedSize(84, 84);
    head->addWidget(m_icon);
    auto* col = new QVBoxLayout();
    m_name = new QLabel(this);
    m_meta = new QLabel(this);
    m_meta->setStyleSheet("color:#9aa7c7;");
    col->addWidget(m_name);
    col->addWidget(m_meta);
    head->addLayout(col, 1);
    auto* play = Sagiri::makeButton(this, tr("Jugar"), true, [this]() { emit playRequested(m_id); }, "play");
    play->setMinimumHeight(44);
    play->setMinimumWidth(130);
    head->addWidget(play);
    auto* gear = new Sagiri::SettingsButton(this);
    gear->setToolTip(tr("Ajustes avanzados de la instancia (versiones, Java, componentes)"));
    connect(gear, &QPushButton::clicked, this, [this]() { emit advancedRequested(m_id); });
    head->addWidget(gear);
    auto* more = new QPushButton(this);
    more->setIcon(Sagiri::icon("dots", Qt::white, 18));
    more->setCursor(Qt::PointingHandCursor);
    more->setMinimumHeight(44);
    connect(more, &QPushButton::clicked, this, [this, more]() {
        Sagiri::CardMenu menu(this);
        QAction* openDir = menu.addAction(Sagiri::icon("folder", Qt::white, 18), tr("Abrir carpeta"));
        QAction* icon = menu.addAction(Sagiri::icon("image", Qt::white, 18), tr("Cambiar icono"));
        menu.addSeparator();
        QAction* del = menu.addAction(Sagiri::icon("trash", Qt::white, 18), tr("Eliminar instancia"));
        menu.setDanger(del);
        menu.addSeparator();
        QAction* adv = menu.addAction(Sagiri::icon("gear", Qt::white, 18), tr("Ajustes avanzados..."));
        menu.setSpecial(adv);
        QAction* chosen = menu.exec(more->mapToGlobal(QPoint(0, more->height())));
        if (chosen == openDir) {
            if (auto* inst = APPLICATION->instances()->getInstanceById(m_id))
                QDesktopServices::openUrl(QUrl::fromLocalFile(inst->instanceRoot()));
        } else if (chosen == icon) {
            emit iconRequested(m_id);
        } else if (chosen == del) {
            emit deleteRequested(m_id);
        } else if (chosen == adv) {
            emit advancedRequested(m_id);
        }
    });
    head->addWidget(more);
    v->addLayout(head);

    // pestanas
    auto* tabs = new QHBoxLayout();
    auto* grp = new QButtonGroup(this);
    grp->setExclusive(true);
    m_stack = new QStackedWidget(this);
    const struct {
        const char* name;
        const char* icon;
    } names[5] = { { "Contenido", "box" }, { "Archivos", "folder" }, { "Mundos", "store" }, { "Registros", "news" }, { "Compartir", "user" } };
    for (int i = 0; i < 5; ++i) {
        auto* b = new QPushButton(tr(names[i].name), this);
        b->setCheckable(true);
        b->setProperty("seg", true);
        b->setIcon(Sagiri::icon(names[i].icon, Qt::white, 18));
        grp->addButton(b, i);
        tabs->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, i]() {
            m_stack->setCurrentIndex(i);
            if (i == 3)
                loadLog();
        });
    }
    grp->button(0)->setChecked(true);
    tabs->addStretch(1);
    v->addLayout(tabs);

    // ---- Contenido
    auto* cw = new QWidget();
    auto* cv = new QVBoxLayout(cw);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(10);
    auto* bar = new QHBoxLayout();
    m_search = new QLineEdit(cw);
    m_search->setPlaceholderText(tr("Buscar proyectos..."));
    m_search->addAction(Sagiri::icon("search", Qt::white, 18), QLineEdit::LeadingPosition);
    bar->addWidget(m_search, 1);
    bar->addWidget(Sagiri::makeButton(cw, tr("Cargar archivos"), false, [this]() {
        auto* inst = APPLICATION->instances()->getInstanceById(m_id);
        if (!inst)
            return;
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Elegir archivos"), QString(), tr("Mods y paquetes (*.jar *.zip)"));
        for (const QString& f : files) {
            const QString dir = f.endsWith(".jar", Qt::CaseInsensitive) ? inst->modsRoot() : inst->resourcePacksDir();
            QDir().mkpath(dir);
            QFile::copy(f, QDir(dir).filePath(QFileInfo(f).fileName()));
        }
        if (!files.isEmpty())
            reloadContent();
    }, "folder"));
    bar->addWidget(Sagiri::makeButton(cw, tr("Explorar contenido"), true, [this]() { emit exploreRequested(m_id); }, "store"));
    cv->addLayout(bar);

    auto* chipsRow = new QHBoxLayout();
    auto* chips = new QButtonGroup(cw);
    chips->setExclusive(true);
    const char* chipNames[4] = { "Todo", "Mods", "Resource Packs", "Shaders" };
    for (int i = 0; i < 4; ++i) {
        auto* b = new QPushButton(tr(chipNames[i]), cw);
        b->setCheckable(true);
        b->setProperty("seg", true);
        chips->addButton(b, i);
        chipsRow->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, i]() {
            m_filter = i;
            applyFilter();
        });
    }
    chips->button(0)->setChecked(true);
    chipsRow->addStretch(1);
    m_count = new QLabel(cw);
    m_count->setStyleSheet("color:#9aa7c7;");
    chipsRow->addWidget(m_count);
    cv->addLayout(chipsRow);

    m_rowsHost = new QWidget();
    m_rows = new QVBoxLayout(m_rowsHost);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(8);
    m_rows->addStretch(1);
    cv->addWidget(wrapScroll(m_rowsHost), 1);
    m_stack->addWidget(cw);
    connect(m_search, &QLineEdit::textChanged, this, [this]() { applyFilter(); });

    // ---- Archivos
    auto* fw = new QWidget();
    auto* fv = new QVBoxLayout(fw);
    fv->setAlignment(Qt::AlignTop);
    fv->addWidget(new QLabel(tr("<h3>Carpetas de la instancia</h3>")));
    const struct {
        const char* name;
        const char* sub;
    } folders[] = { { "Carpeta de la instancia", "" }, { "mods", "mods" }, { "resourcepacks", "resourcepacks" }, { "shaderpacks", "shaderpacks" },
                    { "saves (mundos)", "saves" }, { "config", "config" }, { "logs", "logs" } };
    for (const auto& f : folders) {
        const QString sub = QString::fromLatin1(f.sub);
        fv->addWidget(Sagiri::makeButton(fw, tr(f.name), false, [this, sub]() {
            if (auto* inst = APPLICATION->instances()->getInstanceById(m_id)) {
                const QString dir = sub.isEmpty() ? inst->instanceRoot() : QDir(inst->gameRoot()).filePath(sub);
                QDir().mkpath(dir);
                QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
            }
        }, "folder"));
    }
    m_stack->addWidget(fw);

    // ---- Mundos
    m_worlds = new QListWidget(this);
    m_stack->addWidget(m_worlds);

    // ---- Registros
    auto* lw = new QWidget();
    auto* lv = new QVBoxLayout(lw);
    lv->setContentsMargins(0, 0, 0, 0);
    auto* lbar = new QHBoxLayout();
    lbar->addWidget(Sagiri::makeButton(lw, tr("Actualizar"), false, [this]() { loadLog(); }, "check"));
    lbar->addStretch(1);
    lv->addLayout(lbar);
    m_log = new QPlainTextEdit(lw);
    m_log->setReadOnly(true);
    m_log->setLineWrapMode(QPlainTextEdit::NoWrap);
    lv->addWidget(m_log, 1);
    m_stack->addWidget(lw);

    // ---- Compartir
    auto* sw = new QWidget();
    auto* sv = new QVBoxLayout(sw);
    sv->setAlignment(Qt::AlignTop);
    sv->addWidget(new QLabel(tr("<h3>Compartir</h3><p>Para pasar esta instancia a otra computadora, copia su carpeta completa.</p>")));
    m_path = new QLabel(sw);
    m_path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sv->addWidget(m_path);
    sv->addWidget(Sagiri::makeButton(sw, tr("Abrir la carpeta"), true, [this]() {
        if (auto* inst = APPLICATION->instances()->getInstanceById(m_id))
            QDesktopServices::openUrl(QUrl::fromLocalFile(inst->instanceRoot()));
    }, "folder"));
    m_stack->addWidget(sw);

    v->addWidget(m_stack, 1);
}

void InstancePage::setInstance(const QString& id)
{
    m_id = id;
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    m_icon->setPixmap(Sagiri::roundedPixmap(APPLICATION->icons()->getIcon(inst->iconKey()).pixmap(84, 84), 84, 84, 18));
    m_name->setText(QString("<h1>%1</h1>").arg(inst->name().toHtmlEscaped()));
    QString mc;
    const QString loader = loaderOf(inst, &mc);
    QStringList meta;
    meta << ((loader.isEmpty() ? QString() : loader + " ") + mc).trimmed();
    const qint64 secs = qint64(inst->totalTimePlayed());
    meta << (secs >= 3600 ? tr("%1 h jugadas").arg(secs / 3600) : tr("%1 min jugados").arg(secs / 60));
    const qint64 last = inst->lastLaunch();
    if (last > 0) {
        const qint64 days = (QDateTime::currentMSecsSinceEpoch() - last) / 86400000;
        meta << (days <= 0 ? tr("Ultima vez jugado hoy") : tr("Ultima vez jugado hace %1 dias").arg(days));
    } else {
        meta << tr("Todavia no la has jugado");
    }
    m_meta->setText(meta.join("   -   "));
    m_path->setText(inst->instanceRoot());
    reloadContent();
    loadWorlds();
}

void InstancePage::addRow(const QString& path, const QString& kind)
{
    const QFileInfo fi(path);
    QString base = fi.fileName();
    base.remove(QRegularExpression("\\.(jar|zip)(\\.disabled)?$", QRegularExpression::CaseInsensitiveOption));
    auto* f = new QFrame(m_rowsHost);
    f->setObjectName("card");
    f->setProperty("path", path);
    f->setProperty("kind", kind);
    f->setProperty("name", base.toLower());
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(14);
    auto* ic = new QLabel(f);
    ic->setObjectName("rowIcon");
    ic->setFixedSize(48, 48);
    ic->setAlignment(Qt::AlignCenter);
    ic->setPixmap(Sagiri::icon(kind == "mod" ? "box" : (kind == "res" ? "image" : "palette"), QColor(255, 255, 255, 150), 30).pixmap(30, 30));
    ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
    h->addWidget(ic);
    auto* tv = new QVBoxLayout();
    auto* t = new QLabel(QString("<b>%1</b>").arg(base.toHtmlEscaped()), f);
    t->setObjectName("rowTitle");
    auto* s = new QLabel(kindLabel(kind), f);
    s->setObjectName("rowSub");
    s->setStyleSheet("color:#9aa7c7;");
    tv->addWidget(t);
    tv->addWidget(s);
    h->addLayout(tv, 1);
    auto* ver = new QLabel(QString("<span style='color:#9aa7c7'>%1</span>").arg(fi.fileName().toHtmlEscaped()), f);
    ver->setObjectName("rowVer");
    ver->setFixedWidth(300);
    h->addWidget(ver);
    if (kind == "mod") {
        auto* tg = new Sagiri::SwitchBox(f);
        tg->setToolTip(tr("Activar o desactivar el mod"));
        tg->setChecked(!path.endsWith(".disabled", Qt::CaseInsensitive));
        connect(tg, &QCheckBox::toggled, this, [this, f](bool on) { toggleMod(f, on); });
        h->addWidget(tg);
    }
    h->addWidget(Sagiri::makeButton(f, QString(), false, [this, f]() { removeRow(f); }, "trash"));
    m_rows->insertWidget(m_rows->count() - 1, f);
    m_frames.append(f);
}

void InstancePage::reloadContent()
{
    ++m_token;
    for (auto* f : m_frames) {
        f->hide();
        f->deleteLater();
    }
    m_frames.clear();
    auto* inst = APPLICATION->instances()->getInstanceById(m_id);
    if (!inst)
        return;
    struct Src {
        QString dir;
        QString kind;
    };
    const Src srcs[3] = { { inst->modsRoot(), "mod" }, { inst->resourcePacksDir(), "res" }, { inst->shaderPacksDir(), "shd" } };
    QList<QPair<QString, QString>> files;
    for (const auto& s : srcs) {
        const QDir d(s.dir);
        for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            if (s.kind == "mod" && (fi.isDir() || !(fi.fileName().endsWith(".jar", Qt::CaseInsensitive) || fi.fileName().endsWith(".jar.disabled", Qt::CaseInsensitive))))
                continue;
            files.append({ fi.absoluteFilePath(), s.kind });
        }
    }
    std::sort(files.begin(), files.end(), [](const QPair<QString, QString>& a, const QPair<QString, QString>& b) {
        return QFileInfo(a.first).fileName().toLower() < QFileInfo(b.first).fileName().toLower();
    });
    for (const auto& f : files)
        addRow(f.first, f.second);
    applyFilter();
    lookupHashes();
    loadEmbedded();
}

void InstancePage::applyFilter()
{
    static const char* kinds[4] = { "", "mod", "res", "shd" };
    const QString text = m_search->text().trimmed().toLower();
    int shown = 0;
    for (auto* f : m_frames) {
        const bool okKind = m_filter == 0 || f->property("kind").toString() == QString::fromLatin1(kinds[m_filter]);
        const QString title = f->findChild<QLabel*>("rowTitle") ? f->findChild<QLabel*>("rowTitle")->text().toLower() : QString();
        const bool okText = text.isEmpty() || f->property("name").toString().contains(text) || title.contains(text);
        f->setVisible(okKind && okText);
        if (okKind && okText)
            ++shown;
    }
    m_count->setText(tr("%1 proyectos").arg(shown));
}

namespace {
struct JarInfo {
    QByteArray icon;
    QString name, author;
};

// Lee el icono, el nombre y el autor que el propio mod trae dentro (Fabric, Quilt, Forge, NeoForge y Forge antiguo).
JarInfo readJarInfo(const QString& path)
{
    JarInfo info;
    MMCZip::ArchiveReader zip(path);
    auto read = [&zip](const QString& n) -> QByteArray {
        if (auto r = zip.readFile(n); r)
            return r.value();
        return QByteArray();
    };
    auto pickIcon = [](const QJsonValue& v) -> QString {
        if (v.isString())
            return v.toString();
        if (v.isObject()) {
            const QJsonObject o = v.toObject();
            int best = -1;
            QString out;
            for (auto it = o.begin(); it != o.end(); ++it) {
                const int sz = it.key().toInt();
                if (sz > best) {
                    best = sz;
                    out = it.value().toString();
                }
            }
            return out;
        }
        return QString();
    };
    QString iconPath;
    QByteArray raw = read("fabric.mod.json");
    if (!raw.isEmpty()) {
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        info.name = o.value("name").toString();
        iconPath = pickIcon(o.value("icon"));
        const QJsonArray au = o.value("authors").toArray();
        if (!au.isEmpty())
            info.author = au.first().isString() ? au.first().toString() : au.first().toObject().value("name").toString();
    }
    if (iconPath.isEmpty() && info.name.isEmpty()) {
        raw = read("quilt.mod.json");
        if (!raw.isEmpty()) {
            const QJsonObject md = QJsonDocument::fromJson(raw).object().value("quilt_loader").toObject().value("metadata").toObject();
            info.name = md.value("name").toString();
            iconPath = pickIcon(md.value("icon"));
            const QJsonObject contrib = md.value("contributors").toObject();
            if (!contrib.isEmpty())
                info.author = contrib.begin().key();
        }
    }
    if (iconPath.isEmpty() && info.name.isEmpty()) {
        raw = read("META-INF/neoforge.mods.toml");
        if (raw.isEmpty())
            raw = read("META-INF/mods.toml");
        if (!raw.isEmpty()) {
            const QString text = QString::fromUtf8(raw);
            auto grab = [&text](const QString& key) {
                const QRegularExpressionMatch m = QRegularExpression(key + "\\s*=\\s*[\"']([^\"'\\r\\n]+)[\"']").match(text);
                return m.hasMatch() ? m.captured(1).trimmed() : QString();
            };
            iconPath = grab("logoFile");
            info.name = grab("displayName");
            info.author = grab("authors");
        }
    }
    if (iconPath.isEmpty() && info.name.isEmpty()) {
        raw = read("mcmod.info");
        if (!raw.isEmpty()) {
            const QJsonDocument d = QJsonDocument::fromJson(raw);
            QJsonObject o = d.isArray() ? d.array().first().toObject() : d.object().value("modList").toArray().first().toObject();
            info.name = o.value("name").toString();
            iconPath = o.value("logoFile").toString();
            const QJsonArray au = o.value("authorList").toArray();
            if (!au.isEmpty())
                info.author = au.first().toString();
        }
    }
    QByteArray png;
    if (!iconPath.isEmpty()) {
        while (iconPath.startsWith('/'))
            iconPath.remove(0, 1);
        png = read(iconPath);
    }
    if (png.isEmpty())
        png = read("pack.png");
    if (png.isEmpty())
        png = read("logo.png");
    info.icon = png;
    return info;
}
}  // namespace

void InstancePage::loadEmbedded()
{
    QStringList paths;
    for (auto* f : m_frames) {
        const QString p = f->property("path").toString();
        if (QFileInfo(p).isFile())
            paths << p;
    }
    if (paths.isEmpty())
        return;
    const int token = m_token;
    auto* watcher = new QFutureWatcher<QMap<QString, JarInfo>>(this);
    connect(watcher, &QFutureWatcher<QMap<QString, JarInfo>>::finished, this, [this, watcher, token]() {
        const QMap<QString, JarInfo> infos = watcher->result();
        watcher->deleteLater();
        if (token != m_token)
            return;
        for (auto* f : m_frames) {
            const QString p = f->property("path").toString();
            if (!infos.contains(p) || f->property("fromModrinth").toBool())
                continue;
            const JarInfo& ji = infos.value(p);
            QPixmap pm;
            if (!ji.icon.isEmpty() && pm.loadFromData(ji.icon)) {
                if (auto* ic = f->findChild<QLabel*>("rowIcon"))
                    ic->setPixmap(Sagiri::roundedPixmap(pm, 48, 48, 10));
            }
            if (!ji.name.isEmpty()) {
                if (auto* t = f->findChild<QLabel*>("rowTitle"))
                    t->setText(QString("<b>%1</b>").arg(ji.name.toHtmlEscaped()));
                f->setProperty("name", ji.name.toLower());
            }
            if (!ji.author.isEmpty()) {
                if (auto* s = f->findChild<QLabel*>("rowSub"))
                    s->setText(tr("por %1").arg(ji.author));
            }
        }
    });
    watcher->setFuture(QtConcurrent::run([paths]() {
        QMap<QString, JarInfo> m;
        for (const QString& p : paths)
            m.insert(p, readJarInfo(p));
        return m;
    }));
}

void InstancePage::lookupHashes()
{
    QStringList paths;
    for (auto* f : m_frames) {
        const QString p = f->property("path").toString();
        if (QFileInfo(p).isFile())
            paths << p;
    }
    if (paths.isEmpty())
        return;
    const int token = m_token;
    auto* watcher = new QFutureWatcher<QMap<QString, QString>>(this);
    connect(watcher, &QFutureWatcher<QMap<QString, QString>>::finished, this, [this, watcher, token]() {
        const QMap<QString, QString> hashes = watcher->result();
        watcher->deleteLater();
        if (token == m_token)
            applyHashes(hashes, token);
    });
    watcher->setFuture(QtConcurrent::run([paths]() {
        QMap<QString, QString> m;
        for (const QString& p : paths) {
            QFile f(p);
            if (!f.open(QIODevice::ReadOnly))
                continue;
            QCryptographicHash h(QCryptographicHash::Sha1);
            h.addData(&f);
            m.insert(p, QString::fromLatin1(h.result().toHex()));
        }
        return m;
    }));
}

void InstancePage::applyHashes(const QMap<QString, QString>& hashes, int token)
{
    QJsonArray arr;
    for (auto* f : m_frames) {
        const QString p = f->property("path").toString();
        if (hashes.contains(p)) {
            f->setProperty("sha1", hashes.value(p));
            arr.append(hashes.value(p));
        }
    }
    if (arr.isEmpty())
        return;
    QJsonObject body;
    body["hashes"] = arr;
    body["algorithm"] = "sha1";
    Sagiri::Http::get().post(QUrl("https://api.modrinth.com/v2/version_files"), QJsonDocument(body).toJson(QJsonDocument::Compact), this, [this, token](const QJsonDocument& d) {
        if (token != m_token)
            return;
        const QJsonObject map = d.object();
        QJsonArray ids;
        QHash<QFrame*, QString> projectOf;
        for (auto* f : m_frames) {
            const QString sha = f->property("sha1").toString();
            if (!map.contains(sha))
                continue;
            const QJsonObject ver = map.value(sha).toObject();
            const QString pid = ver.value("project_id").toString();
            projectOf.insert(f, pid);
            if (auto* l = f->findChild<QLabel*>("rowVer"))
                l->setText(QString("<b>%1</b><br><span style='color:#9aa7c7'>%2</span>")
                               .arg(ver.value("version_number").toString().toHtmlEscaped(), QFileInfo(f->property("path").toString()).fileName().toHtmlEscaped()));
            if (!ids.contains(pid))
                ids.append(pid);
        }
        if (ids.isEmpty())
            return;
        QUrl url("https://api.modrinth.com/v2/projects");
        QUrlQuery q;
        q.addQueryItem("ids", QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact)));
        url.setQuery(q);
        Sagiri::Http::get().json(url, this, [this, token, projectOf](const QJsonDocument& pd) {
            if (token != m_token)
                return;
            QHash<QString, QJsonObject> projects;
            QJsonArray teamIds;
            QHash<QString, QString> teamOfProject;
            for (const auto& pv : pd.array()) {
                const QJsonObject p = pv.toObject();
                projects.insert(p.value("id").toString(), p);
                teamOfProject.insert(p.value("id").toString(), p.value("team").toString());
                if (!teamIds.contains(p.value("team").toString()))
                    teamIds.append(p.value("team").toString());
            }
            for (auto it = projectOf.begin(); it != projectOf.end(); ++it) {
                QFrame* f = it.key();
                const QJsonObject p = projects.value(it.value());
                if (p.isEmpty())
                    continue;
                f->setProperty("fromModrinth", true);
                if (auto* t = f->findChild<QLabel*>("rowTitle"))
                    t->setText(QString("<b>%1</b>").arg(p.value("title").toString().toHtmlEscaped()));
                f->setProperty("name", p.value("title").toString().toLower());
                const QString icon = p.value("icon_url").toString();
                if (!icon.isEmpty()) {
                    if (auto* ic = f->findChild<QLabel*>("rowIcon"))
                        Sagiri::Http::get().pixmap(QUrl(icon), ic, [ic](const QPixmap& pm) { ic->setPixmap(Sagiri::roundedPixmap(pm, 48, 48, 10)); });
                }
            }
            // autores (dueno del equipo de cada proyecto)
            QUrl turl("https://api.modrinth.com/v2/teams");
            QUrlQuery tq;
            tq.addQueryItem("ids", QString::fromUtf8(QJsonDocument(teamIds).toJson(QJsonDocument::Compact)));
            turl.setQuery(tq);
            Sagiri::Http::get().json(turl, this, [this, token, projectOf, teamOfProject, teamIds](const QJsonDocument& td) {
                if (token != m_token)
                    return;
                const QJsonArray teams = td.array();
                QHash<QString, QString> ownerOf;
                for (int i = 0; i < teams.size() && i < teamIds.size(); ++i) {
                    QString name;
                    for (const auto& mv : teams.at(i).toArray()) {
                        const QJsonObject m = mv.toObject();
                        const QString u = m.value("user").toObject().value("username").toString();
                        if (name.isEmpty() || m.value("role").toString() == "Owner")
                            name = u;
                    }
                    ownerOf.insert(teamIds.at(i).toString(), name);
                }
                for (auto it = projectOf.begin(); it != projectOf.end(); ++it) {
                    const QString owner = ownerOf.value(teamOfProject.value(it.value()));
                    if (!owner.isEmpty()) {
                        if (auto* s = it.key()->findChild<QLabel*>("rowSub"))
                            s->setText(tr("por %1").arg(owner));
                    }
                }
            });
        });
    });
}

void InstancePage::toggleMod(QFrame* row, bool on)
{
    const QString path = row->property("path").toString();
    QString target = path;
    if (on)
        target.remove(QRegularExpression("\\.disabled$", QRegularExpression::CaseInsensitiveOption));
    else if (!path.endsWith(".disabled", Qt::CaseInsensitive))
        target += ".disabled";
    if (target != path && QFile::rename(path, target))
        row->setProperty("path", target);
}

void InstancePage::removeRow(QFrame* row)
{
    const QString path = row->property("path").toString();
    if (!QFile::moveToTrash(path)) {
        if (QFileInfo(path).isDir())
            QDir(path).removeRecursively();
        else
            QFile::remove(path);
    }
    m_frames.removeAll(row);
    row->hide();
    row->deleteLater();
    applyFilter();
    emit toast(tr("Movido a la papelera."));
}

void InstancePage::loadWorlds()
{
    m_worlds->clear();
    auto* inst = APPLICATION->instances()->getInstanceById(m_id);
    if (!inst)
        return;
    const QDir saves(QDir(inst->gameRoot()).filePath("saves"));
    for (const QFileInfo& fi : saves.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
        new QListWidgetItem(Sagiri::icon("store", Qt::white, 20), fi.fileName() + "    (" + fi.lastModified().toString("dd/MM/yyyy HH:mm") + ")", m_worlds);
    }
    if (m_worlds->count() == 0)
        m_worlds->addItem(tr("Todavia no hay mundos."));
}

void InstancePage::loadLog()
{
    auto* inst = APPLICATION->instances()->getInstanceById(m_id);
    if (!inst)
        return;
    QFile f(QDir(inst->gameRoot()).filePath("logs/latest.log"));
    if (!f.open(QIODevice::ReadOnly)) {
        m_log->setPlainText(tr("Todavia no hay registros: abre el juego una vez."));
        return;
    }
    const QList<QByteArray> lines = f.readAll().split('\n');
    QStringList tail;
    for (qsizetype i = qMax<qsizetype>(0, lines.size() - 400); i < lines.size(); ++i)
        tail << QString::fromUtf8(lines.at(i));
    m_log->setPlainText(tail.join(QLatin1Char('\n')));
    m_log->verticalScrollBar()->setValue(m_log->verticalScrollBar()->maximum());
}

// =================================================================== SkinsPage
SkinsPage::SkinsPage(QWidget* parent) : QWidget(parent)
{
    setAcceptDrops(true);
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(24);
    auto* left = new QVBoxLayout();
    left->addWidget(new QLabel(tr("<h1>Selector de skin</h1>")));
    m_pill = new QLabel(tr("Previsualizando"), this);
    m_pill->setAlignment(Qt::AlignCenter);
    m_pill->setStyleSheet("background:rgba(59,130,246,0.25);border:1px solid rgba(59,130,246,0.7);border-radius:12px;padding:3px 12px;font-weight:600;");
    m_pill->hide();
    left->addWidget(m_pill, 0, Qt::AlignHCenter);
    m_tag = new QLabel(this);
    m_tag->setAlignment(Qt::AlignCenter);
    m_tag->setStyleSheet("background:rgba(255,255,255,0.08);border-radius:8px;padding:6px 14px;font-weight:700;font-family:Consolas,monospace;font-size:16px;");
    left->addWidget(m_tag, 0, Qt::AlignHCenter);
    QWidget* previewWidget = nullptr;
    if (SkinOpenGLWindow::hasOpenGL()) {
        m_preview = new SkinOpenGLWindow(this, Sagiri::Config::get().theme().bg);
        previewWidget = QWidget::createWindowContainer(m_preview, this);
    } else {
        m_previewLabel = new QLabel(this);
        m_previewLabel->setAlignment(Qt::AlignCenter);
        previewWidget = m_previewLabel;
    }
    previewWidget->setMinimumSize(280, 220);
    previewWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    left->addWidget(previewWidget, 1);
    auto* drag = new QLabel(tr("Arrastra para girar"), this);
    drag->setAlignment(Qt::AlignCenter);
    drag->setStyleSheet("color:#9aa7c7;");
    left->addWidget(drag);
    auto* style = new QWidget(this);
    auto* sv = new QVBoxLayout(style);
    sv->setContentsMargins(0, 4, 0, 4);
    sv->setSpacing(6);
    auto* armRow = new QHBoxLayout();
    armRow->addWidget(new QLabel(tr("Brazos:"), style));
    m_wideBtn = new QPushButton(tr("Ancho (Steve)"), style);
    m_slimBtn = new QPushButton(tr("Delgado (Alex)"), style);
    for (auto* b : { m_wideBtn, m_slimBtn }) {
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setProperty("seg", true);
        b->setCursor(Qt::PointingHandCursor);
        armRow->addWidget(b);
    }
    connect(m_wideBtn, &QPushButton::clicked, this, [this]() { setModelForSelected(false); });
    connect(m_slimBtn, &QPushButton::clicked, this, [this]() { setModelForSelected(true); });
    sv->addLayout(armRow);
    sv->addWidget(new QLabel(tr("Capa:"), style));
    auto* capeHost = new QWidget();
    m_capeRow = new QHBoxLayout(capeHost);
    m_capeRow->setContentsMargins(4, 3, 4, 3);
    m_capeRow->setSpacing(8);
    auto* capeScroll = new QScrollArea(style);
    capeScroll->setWidget(capeHost);
    capeScroll->setWidgetResizable(true);
    capeScroll->setFrameShape(QFrame::NoFrame);
    capeScroll->setFixedHeight(112);
    capeScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    capeScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sv->addWidget(capeScroll);
    left->addWidget(style);
    m_applyRow = new QWidget(this);
    auto* ar = new QHBoxLayout(m_applyRow);
    ar->setContentsMargins(0, 0, 0, 0);
    ar->addWidget(Sagiri::makeButton(m_applyRow, tr("Restablecer"), false, [this]() { select(m_current); rebuild(); }, "undo"));
    ar->addWidget(Sagiri::makeButton(m_applyRow, tr("Aplicar"), true, [this]() { apply(); }, "check"));
    m_applyRow->hide();
    left->addWidget(m_applyRow);
    left->addWidget(Sagiri::makeButton(this, tr("Editar skin"), false, [this]() { editSelected(); }, "edit"));
    auto* leftW = new QWidget(this);
    leftW->setLayout(left);
    leftW->setFixedWidth(340);
    h->addWidget(leftW);
    auto* right = new QVBoxLayout();
    right->addWidget(new QLabel(tr("<h2>Skins guardadas</h2>")));
    m_info = new QLabel(this);
    m_info->setStyleSheet("color:#9aa7c7;");
    right->addWidget(m_info);
    m_gridHost = new QWidget();
    m_grid = new QGridLayout(m_gridHost);
    m_grid->setSpacing(14);
    m_grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* both = new QWidget();
    auto* bv = new QVBoxLayout(both);
    bv->setContentsMargins(0, 0, 0, 0);
    bv->setSpacing(14);
    bv->addWidget(m_gridHost);
    auto* histTitle = new QLabel(tr("<h2>Historial de tu cuenta</h2>"), both);
    bv->addWidget(histTitle);
    m_histInfo = new QLabel(both);
    m_histInfo->setWordWrap(true);
    m_histInfo->setStyleSheet("color:#9aa7c7;");
    bv->addWidget(m_histInfo);
    m_histHost = new QWidget(both);
    m_histGrid = new QGridLayout(m_histHost);
    m_histGrid->setContentsMargins(0, 0, 0, 0);
    m_histGrid->setSpacing(14);
    m_histGrid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    bv->addWidget(m_histHost);
    bv->addStretch(1);
    right->addWidget(wrapScroll(both), 1);
    h->addLayout(right, 1);
}

SkinsPage::~SkinsPage()
{
    delete m_preview;
    delete m_list;
}

void SkinsPage::reload()
{
    auto acct = APPLICATION->accounts()->defaultAccount();
    if (!acct) {
        m_acct = MinecraftAccountPtr();
        delete m_list;
        m_list = nullptr;
        m_tag->setText(tr("Sin cuenta"));
        m_info->setText(tr("Inicia sesion con una cuenta de Microsoft en la pagina Cuenta para ver y cambiar tus skins."));
        Sagiri::clearLayout(m_grid);
        return;
    }
    m_info->clear();
    if (!m_list || m_acct.get() != acct.get()) {
        delete m_list;
        m_acct = acct;
        m_list = new SkinList(this, APPLICATION->settings()->get("SkinsDir").toString(), acct);
        const int row = m_list->getSelectedAccountSkin();
        if (row >= 0)
            m_selected = m_list->data(m_list->index(row), Qt::UserRole).toString();
        m_current = m_selected;
    }
    m_tag->setText(m_acct->profileName());
    loadCapes();
    recordCurrent();
    rebuild();
    rebuildHistory();
    select(m_selected);
}

void SkinsPage::rebuild()
{
    Sagiri::clearLayout(m_grid);
    if (!m_list)
        return;
    int n = 0;
    auto* add = new Sagiri::LinkCard(m_gridHost);
    add->setFixedSize(200, 340);
    add->setStyleSheet("QFrame{border:1px dashed rgba(255,255,255,0.35);border-radius:16px;background:transparent;}");
    auto* av = new QVBoxLayout(add);
    av->setAlignment(Qt::AlignCenter);
    auto* plus = new QLabel(add);
    plus->setPixmap(Sagiri::icon("plus", Qt::white, 36).pixmap(36, 36));
    plus->setAlignment(Qt::AlignCenter);
    plus->setStyleSheet("border:0;");
    auto* at = new QLabel(tr("<b>Anadir skin</b><br><span style='color:#9aa7c7'>Arrastra y suelta</span>"), add);
    at->setAlignment(Qt::AlignCenter);
    at->setStyleSheet("border:0;");
    av->addWidget(plus);
    av->addWidget(at);
    connect(add, &Sagiri::LinkCard::clicked, this, [this, add]() {
        Sagiri::CardMenu menu(this);
        QAction* file = menu.addAction(Sagiri::icon("image", Qt::white, 18), tr("Desde un archivo..."));
        QAction* text = menu.addAction(Sagiri::icon("search", Qt::white, 18), tr("Desde un nombre de usuario o enlace..."));
        QAction* chosen = menu.exec(add->mapToGlobal(QPoint(add->width() / 2, add->height() / 2)));
        if (chosen == file) {
            const QString f = QFileDialog::getOpenFileName(this, tr("Elegir skin"), QString(), tr("Skins (*.png)"));
            if (!f.isEmpty())
                addFile(f);
        } else if (chosen == text) {
            addFromText();
        }
    });
    m_grid->addWidget(add, 0, 0);
    ++n;
    for (int r = 0; r < m_list->rowCount(); ++r) {
        const QString key = m_list->data(m_list->index(r), Qt::UserRole).toString();
        auto* skin = m_list->skin(key);
        if (!skin)
            continue;
        const bool selected = (key == m_selected);
        auto* c = new Sagiri::LinkCard(m_gridHost);
        c->setObjectName("card");
        c->setFixedSize(200, 340);
        if (selected)
            c->setGlassRim(true);
        auto* v = new QVBoxLayout(c);
        v->setContentsMargins(10, 12, 10, 12);
        auto* img = new QLabel(c);
        img->setAlignment(Qt::AlignCenter);
        img->setPixmap(Sagiri::skinRender(skin->getTexture(), skin->getModel() == SkinModel::SLIM, 176, 236));
        img->setStyleSheet("border:0;background:transparent;");
        v->addWidget(img, 1);
        Sagiri::fadeIn(c, qMin(n * 40, 400));
        if (selected) {
            auto* row = new QHBoxLayout();
            auto* edit = Sagiri::makeButton(c, tr("Editar"), true, [this]() { editSelected(); }, "edit");
            auto* del = Sagiri::makeButton(c, QString(), false, [this]() { removeSelected(); }, "trash");
            del->setProperty("danger", true);
            row->addWidget(edit);
            row->addWidget(del);
            v->addLayout(row);
            auto* ck = new QLabel(c);
            QPixmap pm(28, 28);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor(255, 255, 255, 46));
            p.setPen(Qt::NoPen);
            p.drawEllipse(QRectF(1, 1, 26, 26));
            Sagiri::paintGlassRim(p, QRectF(0, 0, 28, 28), 14, 1.3);
            p.setPen(QPen(QColor(255, 255, 255, 245), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF({ QPointF(8, 14), QPointF(12.5, 18.5), QPointF(20, 9) }));
            p.end();
            ck->setPixmap(pm);
            ck->setStyleSheet("border:0;background:transparent;");
            ck->move(160, 10);
            ck->show();
        } else {
            auto* nm = new QLabel(skin->name(), c);
            nm->setAlignment(Qt::AlignCenter);
            nm->setStyleSheet("border:0;color:#9aa7c7;");
            v->addWidget(nm);
            if (key == m_current) {
                auto* dot = new QLabel(c);
                dot->setFixedSize(10, 10);
                dot->setStyleSheet("background:#1bd96a;border-radius:5px;border:0;");
                dot->move(180, 12);
                dot->show();
            }
        }
        connect(c, &Sagiri::LinkCard::clicked, this, [this, key]() {
            select(key);
            rebuild();
        });
        m_grid->addWidget(c, n / 3, n % 3);
        ++n;
    }
}

void SkinsPage::updateControls()
{
    const bool previewing = (!m_selected.isEmpty() && m_selected != m_current) || m_dirty;
    m_pill->setVisible(previewing);
    m_applyRow->setVisible(previewing);
}

void SkinsPage::select(const QString& key)
{
    if (key != m_selected)
        m_dirty = false;
    m_selected = key;
    updateControls();
    auto* skin = m_list ? m_list->skin(key) : nullptr;
    if (!skin)
        return;
    m_wideBtn->setChecked(skin->getModel() != SkinModel::SLIM);
    m_slimBtn->setChecked(skin->getModel() == SkinModel::SLIM);
    rebuildCapes();
    if (m_preview) {
        m_preview->updateCape(m_capes.value(skin->getCapeId()));
        m_preview->updateScene(skin);
    }
    else if (m_previewLabel)
        m_previewLabel->setPixmap(Sagiri::skinRender(skin->getTexture(), skin->getModel() == SkinModel::SLIM, 300, 420));
}

// ---------------------------------------------------------------- capa y modelo (Steve / Alex)
static QPixmap capeFront(const QImage& img)
{
    if (img.isNull())
        return QPixmap();
    int f = 1;
    if (img.width() % 64 == 0)
        f = img.width() / 64;
    else if (img.width() % 46 == 0)
        f = img.width() / 46;
    const QImage front = img.copy(f, f, 10 * f, 16 * f);
    return QPixmap::fromImage(front.scaled(40, 64, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

void SkinsPage::loadCapes()
{
    m_capes.clear();
    m_capeNames.clear();
    if (m_acct && m_list) {
        const QString dir = QDir(m_list->getDir()).filePath("capes");
        QDir().mkpath(dir);
        for (const auto& cape : m_acct->accountData()->minecraftProfile.capes) {
            m_capeNames[cape.id] = cape.alias;
            QImage img;
            const QString path = QDir(dir).filePath(cape.id + ".png");
            if (!cape.data.isEmpty() && img.loadFromData(cape.data, "PNG"))
                img.save(path);
            else if (QFileInfo::exists(path))
                img.load(path);
            if (!img.isNull()) {
                m_capes[cape.id] = img;
                continue;
            }
            if (!cape.url.isEmpty()) {
                const QString id = cape.id;
                Sagiri::Http::get().bytes(QUrl(cape.url), this, [this, id, path](const QByteArray& b) {
                    QImage im;
                    if (!b.isEmpty() && im.loadFromData(b)) {
                        im.save(path);
                        m_capes[id] = im;
                        rebuildCapes();
                    }
                });
            }
        }
    }
    rebuildCapes();
}

void SkinsPage::rebuildCapes()
{
    if (!m_capeRow)
        return;
    Sagiri::clearLayout(m_capeRow);
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    const QString cur = skin ? skin->getCapeId() : QString();
    auto addBtn = [&](const QString& id, const QPixmap& pm, const QString& tip) {
        auto* b = new QPushButton();
        b->setCheckable(true);
        b->setChecked(id == cur);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(58, 78);
        b->setStyleSheet("QPushButton{padding:0;font-size:10px;border:1px solid rgba(255,255,255,0.14);border-radius:12px;}"
                         "QPushButton:checked{border:2px solid rgba(255,255,255,0.9);background:rgba(255,255,255,0.12);}");
        if (!pm.isNull()) {
            b->setIcon(QIcon(pm));
            b->setIconSize(QSize(40, 64));
        } else {
            b->setText(tr("Sin capa"));
        }
        connect(b, &QPushButton::clicked, this, [this, id]() { setCapeForSelected(id); });
        m_capeRow->addWidget(b);
    };
    addBtn(QString(), QPixmap(), tr("Sin capa"));
    for (auto it = m_capes.constBegin(); it != m_capes.constEnd(); ++it)
        addBtn(it.key(), capeFront(it.value()), m_capeNames.value(it.key()));
    m_capeRow->addStretch(1);
}

void SkinsPage::setCapeForSelected(const QString& id)
{
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    if (!skin) {
        emit toast(tr("Elige primero una skin."));
        rebuildCapes();
        return;
    }
    skin->setCapeId(id);
    m_list->save();
    m_dirty = true;
    if (m_preview) {
        m_preview->updateCape(m_capes.value(id));
        m_preview->updateScene(skin);
    }
    updateControls();
    rebuildCapes();
}

void SkinsPage::setModelForSelected(bool slim)
{
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    if (!skin) {
        emit toast(tr("Elige primero una skin."));
        return;
    }
    skin->setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
    m_list->save();
    m_dirty = true;
    if (m_preview)
        m_preview->updateScene(skin);
    else if (m_previewLabel)
        m_previewLabel->setPixmap(Sagiri::skinRender(skin->getTexture(), slim, 300, 420));
    updateControls();
    rebuild();
}

void SkinsPage::addFile(const QString& file)
{
    if (!m_list)
        return;
    const QString msg = m_list->installSkin(file);
    if (!msg.isEmpty()) {
        emit toast(msg);
        return;
    }
    rebuild();
    emit toast(tr("Skin anadida."));
}

void SkinsPage::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void SkinsPage::dropEvent(QDropEvent* e)
{
    for (const QUrl& u : e->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".png", Qt::CaseInsensitive))
            addFile(u.toLocalFile());
    }
}

void SkinsPage::editSelected()
{
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    if (!skin) {
        emit toast(tr("Elige primero una skin."));
        return;
    }
    SkinEditorDialog dlg(this, skin->getTexture(), skin->getModel() == SkinModel::SLIM, skin->name());
    if (dlg.exec() != QDialog::Accepted)
        return;
    QTemporaryDir tmp;
    const QString file = tmp.filePath("skin.png");
    if (!tmp.isValid() || !dlg.image().save(file, "PNG")) {
        emit toast(tr("No pude guardar la skin."));
        return;
    }
    QString name = dlg.skinName().trimmed();
    name.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
    if (name.isEmpty())
        name = skin->name() + " editada";
    const QString capeId = skin->getCapeId();  // se guarda antes: la lista puede moverse en memoria al instalar
    const QString msg = m_list->installSkin(file, name + ".png");
    if (!msg.isEmpty()) {
        emit toast(msg);
        return;
    }
    for (int r = 0; r < m_list->rowCount(); ++r) {  // la skin nueva conserva el modelo elegido en el editor y la capa
        const QString key = m_list->data(m_list->index(r), Qt::UserRole).toString();
        auto* ns = m_list->skin(key);
        if (ns && ns->name() == name) {
            ns->setModel(dlg.slim() ? SkinModel::SLIM : SkinModel::CLASSIC);
            ns->setCapeId(capeId);
            m_list->save();
            m_selected = key;
            break;
        }
    }
    rebuild();
    select(m_selected);
}

void SkinsPage::removeSelected()
{
    if (!m_list || m_selected.isEmpty())
        return;
    const auto r = CustomMessageBox::selectable(this, tr("Eliminar skin"), tr("Mover esta skin a la papelera?"), QMessageBox::Warning,
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                       ->exec();
    if (r != QMessageBox::Yes)
        return;
    m_list->deleteSkin(m_selected, true);
    m_selected.clear();
    rebuild();
}

void SkinsPage::apply()
{
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    if (!skin || !m_acct) {
        emit toast(tr("Elige primero una skin."));
        return;
    }
    const QString path = skin->getPath();
    if (!QFile::exists(path)) {
        emit toast(tr("No existe el archivo de la skin."));
        return;
    }
    NetJob::Ptr skinUpload{ new NetJob(tr("Cambiar skin"), APPLICATION->network(), 1) };
    skinUpload->addNetAction(makeSkinUploadRequest(m_acct->accessToken(), path, skin->getModelString()));
    const auto selectedCape = skin->getCapeId();
    if (selectedCape != m_acct->accountData()->minecraftProfile.currentCape)
        skinUpload->addNetAction(makeCapeChangeRequest(m_acct->accessToken(), selectedCape));
    skinUpload->addTask(m_acct->refresh().staticCast<Task>());

    auto& hub = Sagiri::Downloads::get();
    const int hubId = hub.begin(tr("Cambiando tu skin"), tr("Subiendo a Mojang..."), {});
    const QString key = m_selected;
    Task* job = skinUpload.get();
    connect(job, &Task::progress, this, [hubId](qint64 a, qint64 b) { Sagiri::Downloads::get().update(hubId, a, b); });
    connect(job, &Task::succeeded, this, [this, key, hubId]() {
        if (auto* sk = m_list ? m_list->skin(key) : nullptr)
            sk->setURL(m_acct->accountData()->minecraftProfile.skin.url);
        m_current = key;
        m_dirty = false;
        updateControls();
        rebuild();
        recordCurrent();
        rebuildHistory();
        Sagiri::Downloads::get().finish(hubId, true, tr("Skin aplicada a tu cuenta"));
    });
    connect(job, &Task::failed, this, [hubId](const QString& reason) { Sagiri::Downloads::get().finish(hubId, false, reason); });
    auto conn = std::make_shared<QMetaObject::Connection>();
    *conn = connect(job, &Task::finished, this, [skinUpload, conn]() { QObject::disconnect(*conn); });
    skinUpload->start();
}

// ---------------------------------------------------------------- historial y anadir por texto
QString SkinsPage::historyDir() const
{
    const QString who = m_acct ? m_acct->profileId().left(8) : QString("sin-cuenta");
    return QDir(APPLICATION->dataRoot()).filePath("sagiriprism-skins/historial/" + who);
}

// Guarda en disco cada skin distinta que tu cuenta ha tenido puesta mientras usas SagiriPrism.
void SkinsPage::recordCurrent()
{
    if (!m_acct)
        return;
    const QByteArray png = m_acct->accountData()->minecraftProfile.skin.data;
    if (png.isEmpty())
        return;
    const QString sha = QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(10));
    QDir dir(historyDir());
    dir.mkpath(".");
    if (!dir.entryList(QStringList() << ("*_" + sha + ".png")).isEmpty())
        return;
    QFile f(dir.filePath(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + "_" + sha + ".png"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(png);
        f.close();
    }
}

void SkinsPage::rebuildHistory()
{
    Sagiri::clearLayout(m_histGrid);
    QDir dir(historyDir());
    const QStringList files = dir.entryList(QStringList() << "*.png", QDir::Files, QDir::Name | QDir::Reversed);
    m_histInfo->setText(files.isEmpty() ? tr("Aqui apareceran las skins que uses en tu cuenta desde ahora. Mojang no guarda las anteriores: para recuperar skins viejas, abre tu perfil en NameMC, copia el enlace de la imagen de la skin y pegalo en \"Anadir skin\" > \"Desde un nombre de usuario o enlace\".")
                                        : tr("Skins que has tenido puestas en tu cuenta (se guardan solas cada vez que abres esta pestana)."));
    int n = 0;
    for (const QString& fn : files) {
        if (n >= 60)
            break;
        const QString path = dir.filePath(fn);
        const QImage img(path);
        if (img.isNull())
            continue;
        auto* c = new Sagiri::GlassFrame(m_histHost);
        c->setObjectName("card");
        c->setFixedSize(200, 330);
        auto* v = new QVBoxLayout(c);
        v->setContentsMargins(10, 12, 10, 12);
        auto* pic = new QLabel(c);
        pic->setAlignment(Qt::AlignCenter);
        pic->setStyleSheet("border:0;background:transparent;");
        pic->setPixmap(Sagiri::skinRender(img, false, 176, 226));
        v->addWidget(pic, 1);
        const QDateTime when = QDateTime::fromString(fn.left(15), "yyyyMMdd-HHmmss");
        auto* date = new QLabel(when.isValid() ? when.toString("dd/MM/yyyy HH:mm") : fn, c);
        date->setAlignment(Qt::AlignCenter);
        date->setStyleSheet("border:0;color:#9aa7c7;");
        v->addWidget(date);
        v->addWidget(Sagiri::makeButton(c, tr("Guardar en mis skins"), false, [this, path, when]() {
            if (!m_list)
                return;
            const QString name = "historial " + (when.isValid() ? when.toString("yyyy-MM-dd HH.mm") : QString("skin"));
            const QString msg = m_list->installSkin(path, name + ".png");
            emit toast(msg.isEmpty() ? tr("Skin guardada en tus skins.") : msg);
            rebuild();
        }, "plus"));
        Sagiri::fadeIn(c, qMin(n * 40, 400));
        m_histGrid->addWidget(c, n / 3, n % 3);
        ++n;
    }
}

// Anade una skin desde el nombre de un jugador (API de Mojang) o desde un enlace directo a una imagen PNG.
void SkinsPage::addFromText()
{
    if (!m_list)
        return;
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Anadir skin"), tr("Nombre de usuario de Minecraft o enlace a la imagen PNG de la skin:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || text.isEmpty())
        return;
    auto saveBytes = [this](const QByteArray& png, const QString& name) {
        QImage img;
        if (png.isEmpty() || !img.loadFromData(png)) {
            emit toast(tr("No pude descargar una skin valida."));
            return;
        }
        QTemporaryDir tmp;
        const QString file = tmp.filePath("skin.png");
        if (!tmp.isValid() || !img.save(file, "PNG")) {
            emit toast(tr("No pude guardar la skin."));
            return;
        }
        const QString msg = m_list->installSkin(file, name + ".png");
        emit toast(msg.isEmpty() ? tr("Skin anadida.") : msg);
        rebuild();
    };
    if (text.startsWith("http", Qt::CaseInsensitive)) {
        QUrl url(text);
        const QRegularExpressionMatch m = QRegularExpression("namemc\\.com/skin/([0-9a-fA-F]+)").match(text);
        if (m.hasMatch())
            url = QUrl("https://s.namemc.com/i/" + m.captured(1) + ".png");
        const QString name = QFileInfo(url.path()).completeBaseName().isEmpty() ? QString("skin web") : QFileInfo(url.path()).completeBaseName();
        Sagiri::Http::get().bytes(url, this, [saveBytes, name](const QByteArray& b) { saveBytes(b, name); });
        return;
    }
    Sagiri::Http::get().json(QUrl("https://api.mojang.com/users/profiles/minecraft/" + QString::fromUtf8(QUrl::toPercentEncoding(text))), this, [this, text, saveBytes](const QJsonDocument& d) {
        const QString id = d.object().value("id").toString();
        if (id.isEmpty()) {
            emit toast(tr("No encontre al jugador \"%1\".").arg(text));
            return;
        }
        Sagiri::Http::get().json(QUrl("https://sessionserver.mojang.com/session/minecraft/profile/" + id), this, [this, text, saveBytes](const QJsonDocument& pd) {
            const QJsonArray props = pd.object().value("properties").toArray();
            if (props.isEmpty()) {
                emit toast(tr("Mojang no devolvio la skin (espera un momento e intenta otra vez)."));
                return;
            }
            const QJsonObject tex = QJsonDocument::fromJson(QByteArray::fromBase64(props.first().toObject().value("value").toString().toLatin1())).object();
            const QString skinUrl = tex.value("textures").toObject().value("SKIN").toObject().value("url").toString();
            if (skinUrl.isEmpty()) {
                emit toast(tr("Ese jugador no tiene skin personalizada."));
                return;
            }
            Sagiri::Http::get().bytes(QUrl(skinUrl), this, [saveBytes, text](const QByteArray& b) { saveBytes(b, text); });
        });
    });
}

// ================================================================= DownloadsPage
DownloadsPage::DownloadsPage(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto* head = new QHBoxLayout();
    head->addWidget(new QLabel(tr("<h1>Descargas</h1>")), 1);
    head->addWidget(Sagiri::makeButton(this, tr("Limpiar terminadas"), false, []() { Sagiri::Downloads::get().clearFinished(); }, "trash"));
    v->addLayout(head);
    auto* host = new QWidget();
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(10);
    m_empty = new QLabel(tr("No hay descargas ni instalaciones en curso. Cuando instales un modpack, un mod o cambies tu skin, el progreso aparecera aqui."), host);
    m_empty->setWordWrap(true);
    m_empty->setStyleSheet("color:#9aa7c7;");
    m_list->addWidget(m_empty);
    m_list->addStretch(1);
    v->addWidget(wrapScroll(host), 1);
    connect(&Sagiri::Downloads::get(), &Sagiri::Downloads::changed, this, [this]() { sync(); });
    sync();
}

void DownloadsPage::sync()
{
    const auto items = Sagiri::Downloads::get().items();
    QSet<int> alive;
    int index = 0;
    for (const auto& it : items) {
        alive.insert(it.id);
        Row r = m_rows.value(it.id);
        if (!r.frame) {
            r.frame = new Sagiri::GlassFrame();
            r.frame->setObjectName("card");
            auto* h = new QHBoxLayout(r.frame);
            h->setContentsMargins(16, 14, 16, 14);
            h->setSpacing(14);
            auto* ic = new QLabel(r.frame);
            ic->setPixmap(Sagiri::icon("download", Qt::white, 26).pixmap(26, 26));
            h->addWidget(ic, 0, Qt::AlignTop);
            auto* col = new QVBoxLayout();
            col->setSpacing(6);
            r.title = new QLabel(r.frame);
            r.status = new QLabel(r.frame);
            r.status->setStyleSheet("color:#9aa7c7;");
            r.bar = new QProgressBar(r.frame);
            r.bar->setTextVisible(false);
            col->addWidget(r.title);
            col->addWidget(r.status);
            col->addWidget(r.bar);
            h->addLayout(col, 1);
            r.btn = new QPushButton(r.frame);
            h->addWidget(r.btn, 0, Qt::AlignVCenter);
            const int id = it.id;
            connect(r.btn, &QPushButton::clicked, this, [id]() {
                auto& hub = Sagiri::Downloads::get();
                for (const auto& x : hub.items()) {
                    if (x.id != id)
                        continue;
                    if (x.state == Sagiri::Downloads::Running) {
                        if (x.cancel)
                            x.cancel();
                    } else {
                        hub.remove(id);
                    }
                    break;
                }
            });
            m_list->insertWidget(index, r.frame);
            Sagiri::fadeIn(r.frame);
            m_rows.insert(it.id, r);
        }
        r.title->setText("<b>" + it.title.toHtmlEscaped() + "</b>");
        r.status->setText(it.status);
        if (it.state == Sagiri::Downloads::Running) {
            if (it.total > 0) {
                r.bar->setRange(0, 1000);
                r.bar->setValue(int(1000.0 * double(it.done) / double(it.total)));
            } else {
                r.bar->setRange(0, 0);
            }
            r.btn->setText(tr("Cancelar"));
            r.btn->setVisible(bool(it.cancel));
        } else {
            r.bar->setRange(0, 1000);
            r.bar->setValue(it.state == Sagiri::Downloads::Done ? 1000 : 0);
            r.btn->setText(tr("Quitar"));
            r.btn->setVisible(true);
        }
        ++index;
    }
    for (auto i = m_rows.begin(); i != m_rows.end();) {
        if (!alive.contains(i.key())) {
            i.value().frame->deleteLater();
            i = m_rows.erase(i);
        } else {
            ++i;
        }
    }
    m_empty->setVisible(items.isEmpty());
}

// ======================================================== CreateInstanceDialog
CreateInstanceDialog::CreateInstanceDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Crear instancia"));
    resize(540, 440);
    auto* v = new QVBoxLayout(this);
    v->addWidget(new QLabel(tr("<h2>Crear instancia</h2><p>Elige la version de Minecraft y el cargador de mods que quieras.</p>")));
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(tr("Nombre de la instancia"));
    m_mc = new QComboBox(this);
    m_snap = new Sagiri::UiCheckBox(tr("Mostrar snapshots y versiones antiguas"), this);
    m_loader = new QComboBox(this);
    m_loader->addItem(tr("Vanilla (sin mods)"), QString());
    m_loader->addItem("Fabric", "net.fabricmc.fabric-loader");
    m_loader->addItem("Quilt", "org.quiltmc.quilt-loader");
    m_loader->addItem("Forge", "net.minecraftforge");
    m_loader->addItem("NeoForge", "net.neoforged");
    m_lver = new QComboBox(this);
    m_lver->setEnabled(false);
    m_status = new QLabel(this);
    m_status->setStyleSheet("color:#ff8a8a;");
    auto* g = new QGridLayout();
    g->addWidget(new QLabel(tr("Nombre"), this), 0, 0);
    g->addWidget(m_name, 0, 1);
    g->addWidget(new QLabel(tr("Version de Minecraft"), this), 1, 0);
    g->addWidget(m_mc, 1, 1);
    g->addWidget(m_snap, 2, 1);
    g->addWidget(new QLabel(tr("Cargador de mods"), this), 3, 0);
    g->addWidget(m_loader, 3, 1);
    g->addWidget(new QLabel(tr("Version del cargador"), this), 4, 0);
    g->addWidget(m_lver, 4, 1);
    g->setColumnStretch(1, 1);
    v->addLayout(g);
    v->addWidget(m_status);
    v->addStretch(1);
    auto* row = new QHBoxLayout();
    row->addStretch(1);
    row->addWidget(Sagiri::makeButton(this, tr("Cancelar"), false, [this]() { reject(); }));
    row->addWidget(Sagiri::makeButton(this, tr("Crear instancia"), true, [this]() { accept(); }, "plus"));
    v->addLayout(row);

    connect(m_snap, &QCheckBox::toggled, this, [this]() { fillMc(); });
    connect(m_mc, &QComboBox::activated, this, [this]() { loadLoader(); });
    connect(m_loader, &QComboBox::activated, this, [this]() { loadLoader(); });
    fetchIndex("net.minecraft", [this](const QJsonArray&) { fillMc(); });
}

void CreateInstanceDialog::fetchIndex(const QString& uid, const std::function<void(const QJsonArray&)>& cb)
{
    if (m_idx.contains(uid)) {
        cb(m_idx.value(uid));
        return;
    }
    m_status->setText(tr("Cargando versiones..."));
    Sagiri::Http::get().json(QUrl("https://meta.prismlauncher.org/v1/" + uid + "/index.json"), this, [this, uid, cb](const QJsonDocument& d) {
        const QJsonArray versions = d.object().value("versions").toArray();
        if (versions.isEmpty()) {
            m_status->setText(tr("No pude cargar la lista de versiones (revisa tu internet)."));
            return;
        }
        m_status->clear();
        m_idx.insert(uid, versions);
        cb(versions);
    });
}

void CreateInstanceDialog::fillMc()
{
    m_mc->clear();
    for (const auto& vv : m_idx.value("net.minecraft")) {
        const QJsonObject v = vv.toObject();
        if (!m_snap->isChecked() && v.value("type").toString() != "release")
            continue;
        m_mc->addItem(v.value("version").toString(), v.value("version").toString());
    }
    loadLoader();
}

void CreateInstanceDialog::loadLoader()
{
    m_lver->clear();
    const QString uid = m_loader->currentData().toString();
    if (uid.isEmpty()) {
        m_lver->setEnabled(false);
        return;
    }
    const QString mc = m_mc->currentData().toString();
    fetchIndex(uid, [this, mc](const QJsonArray& versions) {
        m_lver->clear();
        for (const auto& vv : versions) {
            const QJsonObject v = vv.toObject();
            if (!compatibleWith(v, mc))
                continue;
            const QString ver = v.value("version").toString();
            m_lver->addItem(v.value("recommended").toBool() ? ver + tr(" (recomendada)") : ver, ver);
        }
        m_lver->setEnabled(m_lver->count() > 0);
        if (m_lver->count() == 0)
            m_status->setText(tr("Ese cargador no tiene version para Minecraft %1.").arg(mc));
        else
            m_status->clear();
    });
}

void CreateInstanceDialog::accept()
{
    const QString name = m_name->text().trimmed();
    const QString mc = m_mc->currentData().toString();
    const QString uid = m_loader->currentData().toString();
    const QString lv = m_lver->currentData().toString();
    if (name.isEmpty() || mc.isEmpty()) {
        m_status->setText(tr("Escribe un nombre y elige una version de Minecraft."));
        return;
    }
    if (!uid.isEmpty() && lv.isEmpty()) {
        m_status->setText(tr("Elige una version del cargador."));
        return;
    }
    QString base = APPLICATION->settings()->get("InstanceDir").toString();
    if (QDir::isRelativePath(base))
        base = QDir(APPLICATION->dataRoot()).absoluteFilePath(base);
    const QString folder = slugOf(name);
    QString full = QDir(base).filePath(folder);
    int n = 2;
    while (QFileInfo::exists(full))
        full = QDir(base).filePath(folder + "-" + QString::number(n++));
    if (!QDir().mkpath(QDir(full).filePath("minecraft"))) {
        m_status->setText(tr("No pude crear la carpeta de la instancia."));
        return;
    }
    QJsonArray comps;
    QJsonObject mcc;
    mcc["important"] = true;
    mcc["uid"] = "net.minecraft";
    mcc["version"] = mc;
    comps.append(mcc);
    if (!uid.isEmpty()) {
        if (uid == "net.fabricmc.fabric-loader" || uid == "org.quiltmc.quilt-loader") {
            QJsonObject inter;
            inter["uid"] = "net.fabricmc.intermediary";
            inter["version"] = mc;
            inter["dependencyOnly"] = true;
            comps.append(inter);
        }
        QJsonObject lc;
        lc["uid"] = uid;
        lc["version"] = lv;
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
    QFile cfg(QDir(full).filePath("instance.cfg"));
    if (cfg.open(QIODevice::WriteOnly | QIODevice::Text)) {
        cfg.write(QString("[General]\nInstanceType=OneSix\niconKey=default\nname=%1\n").arg(name).toUtf8());
        cfg.close();
    }
    APPLICATION->instances()->loadList();
    QDialog::accept();
}

// ================================================================= OtherLaunchersPage
OtherLaunchersPage::OtherLaunchersPage(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto* head = new QHBoxLayout();
    head->addWidget(new QLabel(tr("<h1>Otros launchers</h1>")), 1);
    head->addWidget(Sagiri::makeButton(this, tr("Buscar de nuevo"), false, [this]() { rescan(); }, "search"));
    head->addWidget(Sagiri::makeButton(this, tr("Elegir carpeta..."), false, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Carpeta de otro launcher (instancias de Prism/PolyMC o datos de Modrinth App)"));
        if (dir.isEmpty())
            return;
        auto& cfg = Sagiri::Config::get();
        if (QFileInfo::exists(QDir(dir).filePath("app.db"))) {
            cfg.setValue("modrinth_dir", dir);
        } else {
            QStringList l = cfg.value("extra_prism_dirs").toStringList();
            if (!l.contains(dir))
                l << dir;
            cfg.setValue("extra_prism_dirs", l);
        }
        rescan();
    }, "folder"));
    head->addWidget(Sagiri::makeButton(this, tr("Vincular todo"), true, [this]() { linkAll(); }, "plus"));
    v->addLayout(head);
    m_info = new QLabel(this);
    m_info->setWordWrap(true);
    m_info->setStyleSheet("color:#9aa7c7;");
    v->addWidget(m_info);
    auto* host = new QWidget();
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(10);
    v->addWidget(wrapScroll(host), 1);
}

void OtherLaunchersPage::rescan()
{
    m_scan = Sagiri::scanExternal();
    rebuild();
}

void OtherLaunchersPage::linkAll()
{
    int ok = 0;
    QStringList errors;
    for (const auto& d : m_scan.prismDirs) {
        if (!d.added) {
            Sagiri::addPrismDir(d.dir);
            ok += d.count;
        }
    }
    for (const auto& m : m_scan.modrinth) {
        if (m.linked)
            continue;
        const QString err = Sagiri::linkModrinthProfile(m);
        if (err.isEmpty())
            ++ok;
        else
            errors << m.name + ": " + err;
    }
    emit toast(errors.isEmpty() ? tr("Listo: %1 instancias disponibles.").arg(ok) : tr("%1 listas, %2 con problemas: %3").arg(ok).arg(errors.size()).arg(errors.first()));
    emit changed();
    rescan();
}

void OtherLaunchersPage::rebuild()
{
    Sagiri::clearLayout(m_list);
    m_info->setText(tr("Prism Launcher y PolyMC: sus instancias se muestran aqui directamente desde su carpeta, sin copiar nada. "
                       "Modrinth App: se crea una instancia enlazada a la carpeta de cada perfil (los mods y mundos son los mismos). "
                       "Si borras una instancia enlazada solo se quita el enlace."));
    auto section = [this](const QString& title) {
        auto* l = new QLabel(QString("<h2>%1</h2>").arg(title.toHtmlEscaped()));
        m_list->addWidget(l);
    };
    int idx = 0;
    section(tr("Prism Launcher y PolyMC"));
    if (m_scan.prismDirs.isEmpty()) {
        auto* none = new QLabel(tr("No encontre carpetas de instancias de otros launchers. Usa \"Elegir carpeta...\" si estan en otro lugar."));
        none->setStyleSheet("color:#9aa7c7;");
        m_list->addWidget(none);
    }
    for (const auto& d : m_scan.prismDirs) {
        auto* f = new Sagiri::GlassFrame();
        f->setObjectName("card");
        auto* h = new QHBoxLayout(f);
        h->setContentsMargins(16, 12, 16, 12);
        auto* col = new QVBoxLayout();
        col->addWidget(new QLabel(QString("<b>%1</b> - %2").arg(d.source.toHtmlEscaped(), tr("%1 instancias").arg(d.count)), f));
        auto* path = new QLabel(QDir::toNativeSeparators(d.dir), f);
        path->setStyleSheet("color:#9aa7c7;");
        col->addWidget(path);
        h->addLayout(col, 1);
        auto* sw = new Sagiri::SwitchBox(tr("Mostrar en SagiriPrism"), f);
        sw->setChecked(d.added);
        const QString dir = d.dir;
        connect(sw, &QCheckBox::toggled, this, [this, dir](bool on) {
            if (on)
                Sagiri::addPrismDir(dir);
            else
                Sagiri::removePrismDir(dir);
            emit changed();
            emit toast(on ? tr("Instancias anadidas a tu biblioteca.") : tr("Instancias quitadas de tu biblioteca (los archivos no se tocan)."));
        });
        h->addWidget(sw);
        m_list->addWidget(f);
        Sagiri::fadeIn(f, qMin(idx++ * 40, 300));
    }
    section(tr("Modrinth App"));
    if (m_scan.modrinthDir.isEmpty()) {
        auto* none = new QLabel(tr("No encontre la app de Modrinth. Usa \"Elegir carpeta...\" y elige su carpeta de datos (la que tiene app.db)."));
        none->setStyleSheet("color:#9aa7c7;");
        m_list->addWidget(none);
    } else {
        auto* where = new QLabel(tr("Datos de Modrinth: %1").arg(QDir::toNativeSeparators(m_scan.modrinthDir)));
        where->setStyleSheet("color:#9aa7c7;");
        m_list->addWidget(where);
    }
    if (!m_scan.modrinthError.isEmpty()) {
        auto* err = new QLabel(m_scan.modrinthError);
        err->setWordWrap(true);
        err->setStyleSheet("color:#ff8a80;");
        m_list->addWidget(err);
    }
    for (const auto& m : m_scan.modrinth) {
        auto* f = new Sagiri::GlassFrame();
        f->setObjectName("card");
        auto* h = new QHBoxLayout(f);
        h->setContentsMargins(16, 12, 16, 12);
        h->setSpacing(14);
        auto* ic = new QLabel(f);
        ic->setFixedSize(48, 48);
        ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 30).pixmap(30, 30));
        ic->setAlignment(Qt::AlignCenter);
        ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
        const QImage img(m.iconPath);
        if (!m.iconPath.isEmpty() && !img.isNull())
            ic->setPixmap(Sagiri::roundedPixmap(QPixmap::fromImage(img), 48, 48, 10));
        h->addWidget(ic);
        auto* col = new QVBoxLayout();
        col->addWidget(new QLabel(QString("<b>%1</b>").arg(m.name.toHtmlEscaped()), f));
        QString sub = (m.loader.isEmpty() ? QString("vanilla") : m.loader) + " " + m.mc;
        auto* subL = new QLabel(sub.trimmed(), f);
        subL->setStyleSheet("color:#9aa7c7;");
        col->addWidget(subL);
        h->addLayout(col, 1);
        if (m.linked) {
            auto* done = new QLabel(tr("Ya esta en tu biblioteca"), f);
            done->setStyleSheet("color:#9aa7c7;");
            h->addWidget(done);
        } else {
            const Sagiri::ExternalInstance copy = m;
            h->addWidget(Sagiri::makeButton(f, tr("Vincular"), true, [this, copy]() {
                const QString err = Sagiri::linkModrinthProfile(copy);
                emit toast(err.isEmpty() ? tr("\"%1\" vinculada.").arg(copy.name) : err);
                emit changed();
                rescan();
            }, "plus"));
        }
        m_list->addWidget(f);
        Sagiri::fadeIn(f, qMin(idx++ * 40, 300));
    }
    m_list->addStretch(1);
}
