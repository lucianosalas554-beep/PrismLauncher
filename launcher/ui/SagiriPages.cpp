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
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QDialog>
#include <QInputDialog>
#include <QProcess>
#include "SagiriGameIcons.h"
#include <vector>
#include <cmath>
#include <QScreen>
#include <QWheelEvent>
#include <QSlider>
#include <QMouseEvent>
#include <QColorDialog>
#include <QTimer>
#include <QPointer>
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
#include "ui/dialogs/MSALoginDialog.h"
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
        QAction* rename = menu.addAction(Sagiri::icon("edit", Qt::white, 18), tr("Renombrar"));
        QAction* dup = menu.addAction(Sagiri::icon("plus", Qt::white, 18), tr("Duplicar"));
        QAction* repair = menu.addAction(Sagiri::icon("refresh", Qt::white, 18), tr("Reparar archivos del juego"));
        menu.addSeparator();
        QAction* settingsAct = menu.addAction(Sagiri::icon("gear", Qt::white, 18), tr("Ajustes de la instancia"));
        QAction* worldsAct = menu.addAction(Sagiri::icon("folder", Qt::white, 18), tr("Mundos y copias de seguridad"));
        QAction* logsAct = menu.addAction(Sagiri::icon("news", Qt::white, 18), tr("Registro del juego en vivo"));
        QAction* serversAct = menu.addAction(Sagiri::icon("store", Qt::white, 18), tr("Servidores"));
        QAction* depsAct = menu.addAction(Sagiri::icon("check", Qt::white, 18), tr("Revisar dependencias de los mods"));
        menu.addSeparator();
        QAction* selectAct = menu.addAction(Sagiri::icon("check", Qt::white, 18), tr("Seleccionar varios archivos"));
        QAction* exportAct = menu.addAction(Sagiri::icon("download", Qt::white, 18), tr("Exportar como modpack (.mrpack)"));
        menu.addSeparator();
        QAction* openDir = menu.addAction(Sagiri::icon("folder", Qt::white, 18), tr("Abrir carpeta"));
        QAction* icon = menu.addAction(Sagiri::icon("image", Qt::white, 18), tr("Cambiar icono"));
        menu.addSeparator();
        QAction* del = menu.addAction(Sagiri::icon("trash", Qt::white, 18), tr("Eliminar instancia"));
        menu.setDanger(del);
        menu.addSeparator();
        QAction* adv = menu.addAction(Sagiri::icon("gear", Qt::white, 18), tr("Ajustes avanzados..."));
        menu.setSpecial(adv);
        QAction* chosen = menu.exec(more->mapToGlobal(QPoint(0, more->height())));
        if (chosen == rename) {
            emit renameRequested(m_id);
        } else if (chosen == dup) {
            emit duplicateRequested(m_id);
        } else if (chosen == repair) {
            emit repairRequested(m_id);
        } else if (chosen == worldsAct) {
            emit worldsRequested(m_id);
        } else if (chosen == logsAct) {
            emit logsRequested(m_id);
        } else if (chosen == serversAct) {
            emit serversRequested(m_id);
        } else if (chosen == depsAct) {
            emit depsRequested(m_id);
        } else if (chosen == settingsAct) {
            emit settingsRequested(m_id);
        } else if (chosen == exportAct) {
            emit exportRequested(m_id);
        } else if (chosen == selectAct) {
            if (m_selToggle)
                m_selToggle->click();
        } else if (chosen == openDir) {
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
    m_updBtn = Sagiri::makeButton(cw, tr("Buscar actualizaciones"), false, [this]() {
        if (m_updates.isEmpty())
            checkUpdates();
        else
            updateAll();
    }, "refresh");
    bar->addWidget(m_updBtn);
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
    if (m_id != id)
        m_updates.clear();
    m_id = id;
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    m_icon->setPixmap(Sagiri::roundedPixmap(APPLICATION->icons()->getIcon(inst->iconKey()).pixmap(256, 256), 84, 84, 18));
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
    markUpdates();
    addLocationButtons();
    addExtras();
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
// Huella que usa CurseForge: MurmurHash2 (semilla 1) del archivo sin espacios ni saltos de linea.
quint32 flameFingerprint(const QByteArray& data)
{
    QByteArray b;
    b.reserve(data.size());
    for (char ch : data) {
        const uchar u = uchar(ch);
        if (u != 9 && u != 10 && u != 13 && u != 32)
            b.append(ch);
    }
    const quint32 m = 0x5bd1e995;
    const int r = 24;
    quint32 len = quint32(b.size());
    quint32 h = 1u ^ len;
    const uchar* p = reinterpret_cast<const uchar*>(b.constData());
    while (len >= 4) {
        quint32 k = quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
        k *= m;
        k ^= k >> r;
        k *= m;
        h *= m;
        h ^= k;
        p += 4;
        len -= 4;
    }
    switch (len) {
        case 3:
            h ^= quint32(p[2]) << 16;
            [[fallthrough]];
        case 2:
            h ^= quint32(p[1]) << 8;
            [[fallthrough]];
        case 1:
            h ^= quint32(p[0]);
            h *= m;
    }
    h ^= h >> 13;
    h *= m;
    h ^= h >> 15;
    return h;
}

// Pone nombre, autor e icono (descargado) a una fila de contenido.
void applyRemoteInfo(QFrame* f, const QString& name, const QString& author, const QString& iconUrl)
{
    if (!f)
        return;
    if (!name.isEmpty()) {
        if (auto* t = f->findChild<QLabel*>("rowTitle"))
            t->setText(QString("<b>%1</b>").arg(name.toHtmlEscaped()));
    }
    if (!author.isEmpty()) {
        if (auto* s = f->findChild<QLabel*>("rowSub"))
            s->setText(QObject::tr("por %1").arg(author));
    }
    if (!iconUrl.isEmpty()) {
        QPointer<QLabel> ic = f->findChild<QLabel*>("rowIcon");
        Sagiri::Http::get().pixmap(QUrl(iconUrl), f, [ic](const QPixmap& pm) {
            if (ic && !pm.isNull())
                ic->setPixmap(Sagiri::roundedPixmap(pm, 48, 48, 10));
        });
    }
}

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
        QList<QFrame*> missing;  // mods que no traen icono dentro del archivo
        for (auto* f : m_frames) {
            const QString p = f->property("path").toString();
            if (!infos.contains(p) || f->property("fromModrinth").toBool())
                continue;
            const JarInfo& ji = infos.value(p);
            QPixmap pm;
            bool gotIcon = false;
            if (!ji.icon.isEmpty() && pm.loadFromData(ji.icon)) {
                if (auto* ic = f->findChild<QLabel*>("rowIcon"))
                    ic->setPixmap(Sagiri::roundedPixmap(pm, 48, 48, 10));
                gotIcon = true;
            }
            if (!gotIcon)
                missing << f;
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
        if (!missing.isEmpty())
            fillMissingIcons(missing);
    });
    watcher->setFuture(QtConcurrent::run([paths]() {
        QMap<QString, JarInfo> m;
        for (const QString& p : paths)
            m.insert(p, readJarInfo(p));
        return m;
    }));
}

// ------------------------------------------------------------ actualizar mods (Modrinth)
void InstancePage::markUpdates()
{
    for (auto* f : m_frames) {
        const QString p = f->property("path").toString();
        if (!m_updates.contains(p) || f->findChild<QPushButton*>("rowUpdate"))
            continue;
        const QJsonObject ver = m_updates.value(p);
        auto* hl = qobject_cast<QHBoxLayout*>(f->layout());
        if (!hl)
            continue;
        auto* ub = Sagiri::makeButton(f, tr("Actualizar"), true, [this, p]() { updateOne(p); }, "download");
        ub->setObjectName("rowUpdate");
        ub->setToolTip(tr("Nueva version: %1").arg(ver.value("version_number").toString()));
        hl->insertWidget(qMax(0, hl->count() - 2), ub);
        if (auto* l = f->findChild<QLabel*>("rowVer"))
            l->setText(QString("<span style='color:#9aa7c7'>%1</span><br><b>%2</b>")
                           .arg(QFileInfo(p).fileName().toHtmlEscaped(), tr("Disponible: %1").arg(ver.value("version_number").toString().toHtmlEscaped())));
    }
    if (m_updBtn)
        m_updBtn->setText(m_updates.isEmpty() ? tr("Buscar actualizaciones") : tr("Actualizar todo (%1)").arg(m_updates.size()));
}

void InstancePage::checkUpdates()
{
    auto* inst = APPLICATION->instances()->getInstanceById(m_id);
    if (!inst)
        return;
    QString mc;
    const QString loader = loaderOf(inst, &mc).toLower();
    QJsonArray hashes;
    QHash<QString, QString> pathBySha;
    for (auto* f : m_frames) {
        if (f->property("kind").toString() != "mod")
            continue;
        const QString sha = f->property("sha1").toString();
        if (sha.isEmpty())
            continue;
        hashes.append(sha);
        pathBySha.insert(sha, f->property("path").toString());
    }
    if (hashes.isEmpty()) {
        emit toast(tr("Aun estoy revisando tus mods, intenta de nuevo en unos segundos."));
        return;
    }
    emit toast(tr("Buscando actualizaciones..."));
    QJsonObject body;
    body["hashes"] = hashes;
    body["algorithm"] = "sha1";
    if (!loader.isEmpty())
        body["loaders"] = QJsonArray{ loader };
    if (!mc.isEmpty())
        body["game_versions"] = QJsonArray{ mc };
    const QString id = m_id;
    Sagiri::Http::get().post(QUrl("https://api.modrinth.com/v2/version_files/update"), QJsonDocument(body).toJson(QJsonDocument::Compact), this,
                             [this, pathBySha, id](const QJsonDocument& d) {
                                 if (id != m_id)
                                     return;
                                 const QJsonObject map = d.object();
                                 m_updates.clear();
                                 for (auto it = pathBySha.constBegin(); it != pathBySha.constEnd(); ++it) {
                                     if (!map.contains(it.key()))
                                         continue;
                                     const QJsonObject ver = map.value(it.key()).toObject();
                                     QString newSha;
                                     for (const auto& fv : ver.value("files").toArray()) {
                                         const QJsonObject f = fv.toObject();
                                         if (f.value("primary").toBool() || newSha.isEmpty())
                                             newSha = f.value("hashes").toObject().value("sha1").toString();
                                     }
                                     if (!newSha.isEmpty() && newSha != it.key())
                                         m_updates.insert(it.value(), ver);
                                 }
                                 markUpdates();
                                 emit toast(m_updates.isEmpty() ? tr("Todos tus mods estan al dia.") : tr("%1 mods tienen una actualizacion.").arg(m_updates.size()));
                             });
}

void InstancePage::updateOne(const QString& path)
{
    const QJsonObject ver = m_updates.value(path);
    if (ver.isEmpty())
        return;
    QJsonObject file;
    for (const auto& fv : ver.value("files").toArray()) {
        const QJsonObject f = fv.toObject();
        if (f.value("primary").toBool() || file.isEmpty())
            file = f;
    }
    if (file.isEmpty())
        return;
    const QString name = file.value("filename").toString();
    const QString sha1 = file.value("hashes").toObject().value("sha1").toString();
    const bool disabled = path.endsWith(".disabled", Qt::CaseInsensitive);
    const QString dir = QFileInfo(path).absolutePath();
    const int id = Sagiri::Downloads::get().begin(tr("Actualizando %1").arg(name), tr("Descargando..."), {});
    Sagiri::Http::get().download(
        QUrl(file.value("url").toString()), this,
        [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b, QObject::tr("Descargando...")); },
        [this, path, dir, name, sha1, disabled, id](const QByteArray& b) {
            auto& hub = Sagiri::Downloads::get();
            if (b.isEmpty()) {
                hub.finish(id, false, tr("No pude descargar la actualizacion."));
                return;
            }
            if (!sha1.isEmpty() && QCryptographicHash::hash(b, QCryptographicHash::Sha1).toHex() != sha1.toLatin1()) {
                hub.finish(id, false, tr("La firma del archivo no coincide."));
                return;
            }
            const QString target = QDir(dir).filePath(name + (disabled ? QString(".disabled") : QString()));
            QFile part(target + ".part");  // primero se escribe aparte: si algo falla, el mod viejo sigue intacto
            if (!part.open(QIODevice::WriteOnly) || part.write(b) != b.size()) {
                part.close();
                QFile::remove(target + ".part");
                hub.finish(id, false, tr("No pude guardar el archivo nuevo."));
                return;
            }
            part.close();
            QFile::remove(path);  // ahora si, se quita el mod viejo
            QFile::remove(target);
            if (!QFile::rename(target + ".part", target)) {
                hub.finish(id, false, tr("No pude terminar la actualizacion."));
                return;
            }
            m_updates.remove(path);
            hub.finish(id, true, tr("Mod actualizado"));
            if (!m_reloadPending) {
                m_reloadPending = true;
                QTimer::singleShot(900, this, [this]() {
                    m_reloadPending = false;
                    reloadContent();
                });
            }
        });
}

void InstancePage::updateAll()
{
    const QStringList paths = m_updates.keys();
    for (const QString& p : paths)
        updateOne(p);
    emit toast(tr("Actualizando %1 mods... mira la pestana Descargas.").arg(paths.size()));
}

// Mods sin icono dentro del archivo: primero se usan los datos guardados al instalar (CurseForge) y luego se busca por huella.
void InstancePage::fillMissingIcons(const QList<QFrame*>& frames)
{
    for (QFrame* f : frames) {  // icono propio de cada tipo mientras no haya uno mejor (shaders: sol, texturas: imagen)
        if (f->property("fromModrinth").toBool())
            continue;
        const QString fp = f->property("path").toString();
        const char* ico = fp.contains("shaderpacks", Qt::CaseInsensitive) ? "sun" : (fp.contains("resourcepacks", Qt::CaseInsensitive) ? "image" : nullptr);
        if (!ico)
            continue;
        if (auto* icl = f->findChild<QLabel*>("rowIcon"))
            icl->setPixmap(Sagiri::icon(ico, QColor(255, 255, 255, 190), 30).pixmap(30, 30));
    }
    auto* inst = APPLICATION->instances()->getInstanceById(m_id);
    if (!inst)
        return;
    const QString metaDir = QDir(inst->instanceRoot()).filePath("sagiri-meta");
    QList<QPointer<QFrame>> still;
    for (QFrame* f : frames) {
        if (f->property("fromModrinth").toBool())
            continue;
        QString fname = QFileInfo(f->property("path").toString()).fileName();
        if (fname.endsWith(".disabled", Qt::CaseInsensitive))
            fname.chop(9);
        QFile mf(QDir(metaDir).filePath(fname + ".json"));
        if (mf.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(mf.readAll()).object();
            applyRemoteInfo(f, o.value("name").toString(), o.value("author").toString(), o.value("icon_url").toString());
            continue;
        }
        still << QPointer<QFrame>(f);
    }
    lookupCurseForge(still);
}

void InstancePage::lookupCurseForge(const QList<QPointer<QFrame>>& frames)
{
    const QString key = APPLICATION->getFlameAPIKey();
    if (key.isEmpty() || frames.isEmpty())
        return;
    QStringList paths;
    for (const auto& f : frames) {
        if (f)
            paths << f->property("path").toString();
    }
    if (paths.isEmpty())
        return;
    const int token = m_token;
    auto* watcher = new QFutureWatcher<QMap<QString, quint32>>(this);
    connect(watcher, &QFutureWatcher<QMap<QString, quint32>>::finished, this, [this, watcher, token, key]() {
        const QMap<QString, quint32> fps = watcher->result();
        watcher->deleteLater();
        if (token != m_token || fps.isEmpty())
            return;
        QJsonArray arr;
        for (auto it = fps.constBegin(); it != fps.constEnd(); ++it)
            arr.append(double(it.value()));
        QJsonObject body;
        body["fingerprints"] = arr;
        Sagiri::Http::get().postKeyed(QUrl("https://api.curseforge.com/v1/fingerprints/432"), QJsonDocument(body).toJson(QJsonDocument::Compact), key.toUtf8(), this,
                                      [this, token, key, fps](const QJsonDocument& d, int) {
                                          if (token != m_token)
                                              return;
                                          QHash<quint32, int> modOf;
                                          QJsonArray ids;
                                          for (const auto& mv : d.object().value("data").toObject().value("exactMatches").toArray()) {
                                              const QJsonObject m = mv.toObject();
                                              const QJsonObject file = m.value("file").toObject();
                                              const int modId = m.value("id").toInt() ? m.value("id").toInt() : file.value("modId").toInt();
                                              modOf.insert(quint32(file.value("fileFingerprint").toDouble()), modId);
                                              ids.append(modId);
                                          }
                                          if (modOf.isEmpty())
                                              return;
                                          QJsonObject body2;
                                          body2["modIds"] = ids;
                                          Sagiri::Http::get().postKeyed(
                                              QUrl("https://api.curseforge.com/v1/mods"), QJsonDocument(body2).toJson(QJsonDocument::Compact), key.toUtf8(), this,
                                              [this, token, fps, modOf](const QJsonDocument& d2, int) {
                                                  if (token != m_token)
                                                      return;
                                                  QHash<int, QJsonObject> mods;
                                                  for (const auto& mv : d2.object().value("data").toArray())
                                                      mods.insert(mv.toObject().value("id").toInt(), mv.toObject());
                                                  for (auto* f : m_frames) {
                                                      const QString p = f->property("path").toString();
                                                      if (!fps.contains(p) || f->property("fromModrinth").toBool())
                                                          continue;
                                                      const int modId = modOf.value(fps.value(p), 0);
                                                      if (!mods.contains(modId))
                                                          continue;
                                                      const QJsonObject m = mods.value(modId);
                                                      const QJsonArray au = m.value("authors").toArray();
                                                      const QJsonObject logo = m.value("logo").toObject();
                                                      applyRemoteInfo(f, m.value("name").toString(), au.isEmpty() ? QString() : au.first().toObject().value("name").toString(),
                                                                      logo.value("thumbnailUrl").toString().isEmpty() ? logo.value("url").toString() : logo.value("thumbnailUrl").toString());
                                                  }
                                              });
                                      });
    });
    watcher->setFuture(QtConcurrent::run([paths]() {
        QMap<QString, quint32> out;
        for (const QString& p : paths) {
            QFile f(p);
            if (f.open(QIODevice::ReadOnly))
                out.insert(p, flameFingerprint(f.readAll()));
        }
        return out;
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

    // izquierda: visor 3D, opciones (brazos y capa) y botones; si la ventana es baja se puede bajar con la rueda
    auto* leftHost = new QWidget();
    auto* left = new QVBoxLayout(leftHost);
    left->setContentsMargins(0, 0, 8, 0);
    left->setSpacing(10);
    left->addWidget(new QLabel(tr("<h1>Selector de skin</h1>")));
    m_pill = new QLabel(tr("Previsualizando"), leftHost);
    m_pill->setAlignment(Qt::AlignCenter);
    m_pill->setStyleSheet("background:rgba(59,130,246,0.25);border:1px solid rgba(59,130,246,0.7);border-radius:12px;padding:3px 12px;font-weight:600;");
    m_pill->hide();
    left->addWidget(m_pill, 0, Qt::AlignHCenter);
    m_tag = new QLabel(leftHost);
    m_tag->setAlignment(Qt::AlignCenter);
    m_tag->setStyleSheet("background:rgba(255,255,255,0.08);border-radius:8px;padding:6px 14px;font-weight:700;font-family:Consolas,monospace;font-size:16px;");
    left->addWidget(m_tag, 0, Qt::AlignHCenter);
    m_view = new Sagiri::SkinView(leftHost);
    m_view->setFixedHeight(380);
    left->addWidget(m_view);
    auto* drag = new QLabel(tr("Arrastra para girar. Doble clic para centrar. Si lo dejas quieto, se anima."), leftHost);
    drag->setAlignment(Qt::AlignCenter);
    drag->setWordWrap(true);
    drag->setStyleSheet("color:#9aa7c7;");
    left->addWidget(drag);

    auto* opts = new Sagiri::GlassFrame(leftHost);
    opts->setObjectName("card");
    auto* ov = new QVBoxLayout(opts);
    ov->setContentsMargins(14, 12, 14, 14);
    ov->setSpacing(8);
    ov->addWidget(new QLabel(tr("<b>Modelo de brazos</b>"), opts));
    auto* armRow = new QHBoxLayout();
    armRow->setSpacing(8);
    m_wideBtn = new QPushButton(tr("Ancho (Steve)"), opts);
    m_slimBtn = new QPushButton(tr("Delgado (Alex)"), opts);
    for (auto* b : { m_wideBtn, m_slimBtn }) {
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setProperty("seg", true);
        b->setCursor(Qt::PointingHandCursor);
        armRow->addWidget(b, 1);
    }
    connect(m_wideBtn, &QPushButton::clicked, this, [this]() { setModelForSelected(false); });
    connect(m_slimBtn, &QPushButton::clicked, this, [this]() { setModelForSelected(true); });
    ov->addLayout(armRow);
    ov->addWidget(new QLabel(tr("<b>Capa</b>"), opts));
    auto* capeHost = new QWidget(opts);
    m_capeGrid = new QGridLayout(capeHost);
    m_capeGrid->setContentsMargins(0, 0, 0, 0);
    m_capeGrid->setSpacing(8);
    ov->addWidget(capeHost);
    left->addWidget(opts);

    m_applyRow = new QWidget(leftHost);
    auto* ar = new QHBoxLayout(m_applyRow);
    ar->setContentsMargins(0, 0, 0, 0);
    ar->addWidget(Sagiri::makeButton(m_applyRow, tr("Restablecer"), false, [this]() { select(m_current); rebuild(); }, "undo"));
    ar->addWidget(Sagiri::makeButton(m_applyRow, tr("Aplicar"), true, [this]() { apply(); }, "check"));
    m_applyRow->hide();
    left->addWidget(m_applyRow);
    left->addWidget(Sagiri::makeButton(leftHost, tr("Editar skin"), false, [this]() { editSelected(); }, "edit"));
    left->addStretch(1);
    auto* leftScroll = new QScrollArea(this);
    leftScroll->setWidget(leftHost);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll->setFixedWidth(374);
    Sagiri::installSmoothScroll(leftScroll);
    h->addWidget(leftScroll);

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
    auto* defTitle = new QLabel(tr("<h2>Skins predeterminadas</h2>"), both);
    bv->addWidget(defTitle);
    auto* defHost = new QWidget(both);
    auto* defRow = new QHBoxLayout(defHost);
    defRow->setContentsMargins(0, 0, 0, 0);
    defRow->setSpacing(14);
    const struct {
        const char* label;
        const char* player;
        bool slim;
    } kDefaults[] = { { "Steve", "MHF_Steve", false }, { "Alex", "MHF_Alex", true } };
    for (const auto& dflt : kDefaults) {
        auto* dc = new Sagiri::GlassFrame(defHost);
        dc->setObjectName("card");
        dc->setFixedSize(200, 330);
        auto* dv = new QVBoxLayout(dc);
        dv->setContentsMargins(10, 12, 10, 12);
        auto* pic = new QLabel(dc);
        pic->setAlignment(Qt::AlignCenter);
        pic->setStyleSheet("border:0;background:transparent;");
        pic->setPixmap(Sagiri::icon("image", QColor(255, 255, 255, 120), 40).pixmap(40, 40));
        dv->addWidget(pic, 1);
        auto* nm = new QLabel(tr(dflt.label), dc);
        nm->setAlignment(Qt::AlignCenter);
        nm->setStyleSheet("border:0;color:#9aa7c7;");
        dv->addWidget(nm);
        auto img = std::make_shared<QImage>();
        QPointer<QLabel> picGuard(pic);
        auto front = [](const QImage& sk, bool sl) {  // vista de frente de la skin (cabeza, torso, brazos y piernas)
            QImage out(16, 32, QImage::Format_ARGB32);
            out.fill(Qt::transparent);
            QPainter fp(&out);
            const int aw = sl ? 3 : 4;
            const bool modern = sk.height() >= 64;
            fp.drawImage(4, 0, sk.copy(8, 8, 8, 8));
            fp.drawImage(4, 0, sk.copy(40, 8, 8, 8));
            fp.drawImage(4, 8, sk.copy(20, 20, 8, 12));
            fp.drawImage(4 - aw, 8, sk.copy(44, 20, aw, 12));
            fp.drawImage(12, 8, modern ? sk.copy(36, 52, aw, 12) : sk.copy(44, 20, aw, 12));
            fp.drawImage(4, 20, sk.copy(4, 20, 4, 12));
            fp.drawImage(8, 20, modern ? sk.copy(20, 52, 4, 12) : sk.copy(4, 20, 4, 12));
            fp.end();
            return QPixmap::fromImage(out.scaled(16 * 7, 32 * 7, Qt::KeepAspectRatio, Qt::FastTransformation));
        };
        const QString player = QString::fromLatin1(dflt.player), label = QString::fromLatin1(dflt.label);
        const bool slim = dflt.slim;
        Sagiri::Http::get().json(QUrl("https://api.mojang.com/users/profiles/minecraft/" + player), this, [this, img, picGuard, slim, front](const QJsonDocument& d1) {
            const QString pid = d1.object().value("id").toString();
            if (pid.isEmpty())
                return;
            Sagiri::Http::get().json(QUrl("https://sessionserver.mojang.com/session/minecraft/profile/" + pid), this, [this, img, picGuard, slim, front](const QJsonDocument& d2) {
                const QJsonArray props = d2.object().value("properties").toArray();
                if (props.isEmpty())
                    return;
                const QJsonObject tex = QJsonDocument::fromJson(QByteArray::fromBase64(props.first().toObject().value("value").toString().toLatin1())).object();
                const QString url = tex.value("textures").toObject().value("SKIN").toObject().value("url").toString();
                if (url.isEmpty())
                    return;
                Sagiri::Http::get().bytes(QUrl(url), this, [img, picGuard, slim, front](const QByteArray& b) {
                    if (img->loadFromData(b) && picGuard)
                        picGuard->setPixmap(front(*img, slim));
                });
            });
        });
        dv->addWidget(Sagiri::makeButton(dc, tr("Anadir a mis skins"), false, [this, img, label, slim]() {
            if (img->isNull() || !m_list) {
                emit toast(tr("La skin todavia no se ha descargado."));
                return;
            }
            QTemporaryDir tmp;
            const QString file = tmp.filePath("skin.png");
            if (!tmp.isValid() || !img->save(file, "PNG")) {
                emit toast(tr("No pude guardar la skin."));
                return;
            }
            const QString msg = m_list->installSkin(file, label + ".png");
            if (!msg.isEmpty()) {
                emit toast(msg);
                return;
            }
            for (int r = 0; r < m_list->rowCount(); ++r) {
                const QString key = m_list->data(m_list->index(r), Qt::UserRole).toString();
                auto* ns = m_list->skin(key);
                if (ns && ns->name() == label) {
                    ns->setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
                    m_list->save();
                    break;
                }
            }
            emit toast(tr("%1 anadida a tus skins.").arg(label));
            rebuild();
        }, "plus"));
        defRow->addWidget(dc);
    }
    defRow->addStretch(1);
    bv->addWidget(defHost);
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
            p.setBrush(Sagiri::Config::get().theme().accent);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QRectF(1, 1, 26, 26));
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
    m_view->setSkin(skin->getTexture(), skin->getModel() == SkinModel::SLIM);
    m_view->setCape(m_capes.value(skin->getCapeId()));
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
    if (!m_capeGrid)
        return;
    Sagiri::clearLayout(m_capeGrid);
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    const QString cur = skin ? skin->getCapeId() : QString();
    int n = 0;
    auto addBtn = [&](const QString& id, const QPixmap& pm, const QString& tip) {
        auto* b = new QPushButton();
        b->setCheckable(true);
        b->setChecked(id == cur);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(62, 84);
        b->setStyleSheet("QPushButton{padding:0;font-size:10px;border:1px solid rgba(255,255,255,0.14);border-radius:12px;}"
                         "QPushButton:checked{border:2px solid rgba(255,255,255,0.9);background:rgba(255,255,255,0.12);}");
        if (!pm.isNull()) {
            b->setIcon(QIcon(pm));
            b->setIconSize(QSize(40, 64));
        } else {
            b->setText(tr("Sin capa"));
        }
        connect(b, &QPushButton::clicked, this, [this, id]() { setCapeForSelected(id); });
        m_capeGrid->addWidget(b, n / 4, n % 4);
        ++n;
    };
    addBtn(QString(), QPixmap(), tr("Sin capa"));
    for (auto it = m_capes.constBegin(); it != m_capes.constEnd(); ++it)
        addBtn(it.key(), capeFront(it.value()), m_capeNames.value(it.key()));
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
    m_view->setCape(m_capes.value(id));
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
    m_view->setSkin(skin->getTexture(), slim);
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

namespace {

struct StudioBox {
    int u, v, w, h, d;
    const char* name;
};

// Lienzo de la textura 64x64: pinta con varias herramientas, zoom, cuadricula y plantilla de zonas.
class TextureCanvas : public QWidget {
   public:
    enum Tool { Pencil, Eraser, Fill, Picker, Line, Rect, Ellipse };

    explicit TextureCanvas(const QImage& img, QWidget* parent = nullptr) : QWidget(parent), m_touched(64 * 64, 0)
    {
        QImage base(64, 64, QImage::Format_ARGB32);
        base.fill(Qt::transparent);
        {
            QPainter bp(&base);
            bp.drawImage(0, 0, img);
        }
        m_img = base;
        m_undo.append(m_img);
        setMouseTracking(true);
        setMinimumSize(300, 300);
        setFocusPolicy(Qt::StrongFocus);
        m_checker = QPixmap(16, 16);
        m_checker.fill(QColor(70, 74, 86));
        {
            QPainter cp(&m_checker);
            cp.fillRect(0, 0, 8, 8, QColor(52, 56, 68));
            cp.fillRect(8, 8, 8, 8, QColor(52, 56, 68));
        }
    }
    QImage image() const { return m_img; }
    void setTool(Tool t) { m_tool = t; }
    void setColor(const QColor& c) { m_color = c; }
    QColor color() const { return m_color; }
    void setBrushSize(int s) { m_size = qBound(1, s, 12); update(); }
    void setOpacity(int o) { m_opacity = qBound(0, o, 255); }
    void setRound(bool r) { m_round = r; update(); }
    void setFilled(bool f) { m_filled = f; }
    void setTemplateVisible(bool on) { m_template = on; update(); }
    void setGridVisible(bool on) { m_grid = on; update(); }
    void setSlim(bool s) { m_slim = s; update(); }
    void undo()
    {
        if (m_pos <= 0)
            return;
        --m_pos;
        m_img = m_undo.at(m_pos);
        update();
        if (onChanged)
            onChanged();
    }
    void redo()
    {
        if (m_pos + 1 >= m_undo.size())
            return;
        ++m_pos;
        m_img = m_undo.at(m_pos);
        update();
        if (onChanged)
            onChanged();
    }
    std::function<void()> onChanged;
    std::function<void(const QColor&)> onColorPicked;

   protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(24, 28, 38));
        const double z = zoom();
        const QPointF o = origin();
        const QRectF target(o, QSizeF(64 * z, 64 * z));
        p.setClipRect(rect());
        p.drawTiledPixmap(target.toRect(), m_checker);
        p.drawImage(target, m_img);
        if (m_template)
            drawTemplate(p, z, o);
        if (m_grid && z >= 6.0) {
            p.setPen(QPen(QColor(255, 255, 255, 38), 0));
            for (int i = 0; i <= 64; ++i) {
                p.drawLine(QPointF(o.x() + i * z, o.y()), QPointF(o.x() + i * z, o.y() + 64 * z));
                p.drawLine(QPointF(o.x(), o.y() + i * z), QPointF(o.x() + 64 * z, o.y() + i * z));
            }
        }
        if (inside(m_hover) && m_tool != Fill && m_tool != Picker) {  // contorno del pincel
            const int s = m_size;
            const int x0 = m_hover.x() - (s - 1) / 2, y0 = m_hover.y() - (s - 1) / 2;
            p.setPen(QPen(QColor(255, 255, 255, 210), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(o.x() + x0 * z, o.y() + y0 * z, s * z, s * z));
        } else if (inside(m_hover)) {
            p.setPen(QPen(QColor(255, 255, 255, 210), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(o.x() + m_hover.x() * z, o.y() + m_hover.y() * z, z, z));
        }
        p.setPen(QColor(255, 255, 255, 90));
        p.setBrush(Qt::NoBrush);
        p.drawRect(target);
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        setFocus();
        const QPoint t = texel(e->pos());
        if (e->button() == Qt::MiddleButton) {
            m_panning = true;
            m_lastPos = e->pos();
            setCursor(Qt::ClosedHandCursor);
            return;
        }
        if (e->button() == Qt::RightButton) {
            pick(t);
            return;
        }
        if (e->button() != Qt::LeftButton || !inside(t))
            return;
        if (m_tool == Picker) {
            pick(t);
            return;
        }
        m_drawing = true;
        m_start = t;
        m_last = t;
        m_base = m_img;
        std::fill(m_touched.begin(), m_touched.end(), 0);
        if (m_tool == Pencil || m_tool == Eraser) {
            stampAt(m_img, t.x(), t.y(), m_tool == Eraser);
        } else if (m_tool == Fill) {
            floodFill(t.x(), t.y());
            m_drawing = false;
            commit();
        }
        update();
        if (onChanged)
            onChanged();
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        m_hover = texel(e->pos());
        if (m_panning) {
            m_pan += QPointF(e->pos() - m_lastPos);
            m_lastPos = e->pos();
            update();
            return;
        }
        if (m_drawing) {
            const QPoint t = texel(e->pos());
            if (m_tool == Pencil || m_tool == Eraser) {
                drawLine(m_img, m_last, t, m_tool == Eraser);
                m_last = t;
            } else {
                m_img = m_base;
                drawShape(m_img, m_start, t);
            }
            if (onChanged)
                onChanged();
        }
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::MiddleButton && m_panning) {
            m_panning = false;
            unsetCursor();
            return;
        }
        if (m_drawing && e->button() == Qt::LeftButton) {
            m_drawing = false;
            commit();
        }
    }

    void leaveEvent(QEvent*) override
    {
        m_hover = QPoint(-1, -1);
        update();
    }

    void wheelEvent(QWheelEvent* e) override
    {
        const double f = e->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
        m_mul = qBound(1.0, m_mul * f, 8.0);
        if (m_mul <= 1.001)
            m_pan = QPointF(0, 0);
        update();
    }

   private:
    double zoom() const { return qMin(width(), height()) / 64.0 * m_mul; }
    QPointF origin() const
    {
        const double z = zoom();
        return QPointF((width() - 64 * z) / 2.0 + m_pan.x(), (height() - 64 * z) / 2.0 + m_pan.y());
    }
    QPoint texel(const QPoint& p) const
    {
        const double z = zoom();
        const QPointF o = origin();
        return QPoint(int(std::floor((p.x() - o.x()) / z)), int(std::floor((p.y() - o.y()) / z)));
    }
    static bool inside(const QPoint& p) { return p.x() >= 0 && p.y() >= 0 && p.x() < 64 && p.y() < 64; }

    void commit()
    {
        while (m_undo.size() > m_pos + 1)
            m_undo.removeLast();
        m_undo.append(m_img);
        if (m_undo.size() > 80)
            m_undo.removeFirst();
        m_pos = int(m_undo.size()) - 1;
        update();
        if (onChanged)
            onChanged();
    }

    void pick(const QPoint& t)
    {
        if (!inside(t))
            return;
        const QColor c = QColor::fromRgba(m_img.pixel(t));
        if (c.alpha() == 0)
            return;
        m_color = c;
        if (onColorPicked)
            onColorPicked(c);
    }

    // cada pixel se mezcla una sola vez por trazo: asi la opacidad no se acumula al pasar dos veces
    void blend(QImage& img, int x, int y, bool erase)
    {
        if (!inside(QPoint(x, y)) || m_touched[size_t(y) * 64 + x])
            return;
        m_touched[size_t(y) * 64 + x] = 1;
        const QRgb dst = img.pixel(x, y);
        const double a = m_opacity / 255.0;
        if (erase) {
            img.setPixel(x, y, qRgba(qRed(dst), qGreen(dst), qBlue(dst), qRound(qAlpha(dst) * (1.0 - a))));
            return;
        }
        const double sa = a * m_color.alphaF(), da = qAlpha(dst) / 255.0, oa = sa + da * (1.0 - sa);
        if (oa <= 0.0) {
            img.setPixel(x, y, 0);
            return;
        }
        auto mix = [&](int s, int d) { return qBound(0, qRound((s * sa + d * da * (1.0 - sa)) / oa), 255); };
        img.setPixel(x, y, qRgba(mix(m_color.red(), qRed(dst)), mix(m_color.green(), qGreen(dst)), mix(m_color.blue(), qBlue(dst)), qRound(oa * 255.0)));
    }

    void stampAt(QImage& img, int cx, int cy, bool erase)
    {
        const int s = m_size;
        const int x0 = cx - (s - 1) / 2, y0 = cy - (s - 1) / 2;
        for (int dy = 0; dy < s; ++dy) {
            for (int dx = 0; dx < s; ++dx) {
                if (m_round && s > 2) {
                    const double fx = dx - (s - 1) / 2.0, fy = dy - (s - 1) / 2.0, rr = s / 2.0;
                    if (fx * fx + fy * fy > rr * rr)
                        continue;
                }
                blend(img, x0 + dx, y0 + dy, erase);
            }
        }
    }

    void drawLine(QImage& img, QPoint a, QPoint b, bool erase)
    {
        int x0 = a.x(), y0 = a.y();
        const int x1 = b.x(), y1 = b.y();
        const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        while (true) {
            stampAt(img, x0, y0, erase);
            if (x0 == x1 && y0 == y1)
                break;
            const int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }

    void drawShape(QImage& img, QPoint a, QPoint b)
    {
        std::fill(m_touched.begin(), m_touched.end(), 0);
        if (m_tool == Line) {
            drawLine(img, a, b, false);
            return;
        }
        const int x0 = qMin(a.x(), b.x()), x1 = qMax(a.x(), b.x()), y0 = qMin(a.y(), b.y()), y1 = qMax(a.y(), b.y());
        if (m_tool == Rect) {
            if (m_filled) {
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                        blend(img, x, y, false);
            } else {
                drawLine(img, QPoint(x0, y0), QPoint(x1, y0), false);
                drawLine(img, QPoint(x1, y0), QPoint(x1, y1), false);
                drawLine(img, QPoint(x1, y1), QPoint(x0, y1), false);
                drawLine(img, QPoint(x0, y1), QPoint(x0, y0), false);
            }
            return;
        }
        const double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0, rx = (x1 - x0) / 2.0, ry = (y1 - y0) / 2.0;
        if (m_filled) {
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const double nx = (x - cx) / (rx + 0.5), ny = (y - cy) / (ry + 0.5);
                    if (nx * nx + ny * ny <= 1.0)
                        blend(img, x, y, false);
                }
            }
        } else {
            const int steps = qMax(16, int((rx + ry) * 8));
            for (int i = 0; i <= steps; ++i) {
                const double ang = 2.0 * 3.14159265358979 * i / steps;
                stampAt(img, qRound(cx + rx * std::cos(ang)), qRound(cy + ry * std::sin(ang)), false);
            }
        }
    }

    void floodFill(int x, int y)
    {
        if (!inside(QPoint(x, y)))
            return;
        const QRgb target = m_img.pixel(x, y);
        QColor c = m_color;
        c.setAlpha(qRound(m_color.alpha() * m_opacity / 255.0));
        const QRgb repl = c.rgba();
        if (target == repl)
            return;
        QList<QPoint> stack;
        stack.append(QPoint(x, y));
        while (!stack.isEmpty()) {
            const QPoint p = stack.takeLast();
            if (!inside(p) || m_img.pixel(p) != target)
                continue;
            m_img.setPixel(p, repl);
            stack.append(QPoint(p.x() + 1, p.y()));
            stack.append(QPoint(p.x() - 1, p.y()));
            stack.append(QPoint(p.x(), p.y() + 1));
            stack.append(QPoint(p.x(), p.y() - 1));
        }
    }

    void drawTemplate(QPainter& p, double z, const QPointF& o)
    {
        const int aw = m_slim ? 3 : 4;
        const StudioBox boxes[] = { { 0, 0, 8, 8, 8, "Cabeza" },      { 32, 0, 8, 8, 8, "Sombrero" },    { 16, 16, 8, 12, 4, "Torso" },
                                    { 16, 32, 8, 12, 4, "Chaqueta" }, { 40, 16, aw, 12, 4, "Brazo D" },  { 40, 32, aw, 12, 4, "Manga D" },
                                    { 32, 48, aw, 12, 4, "Brazo I" }, { 48, 48, aw, 12, 4, "Manga I" }, { 0, 16, 4, 12, 4, "Pierna D" },
                                    { 0, 32, 4, 12, 4, "Pantalon D" }, { 16, 48, 4, 12, 4, "Pierna I" }, { 0, 48, 4, 12, 4, "Pantalon I" } };
        auto face = [&](int x, int y, int w, int h, const QColor& c) { p.fillRect(QRectF(o.x() + x * z, o.y() + y * z, w * z, h * z), c); };
        for (const StudioBox& b : boxes) {
            face(b.u + b.d, b.v, b.w, b.d, QColor(255, 255, 255, 50));                 // arriba
            face(b.u + b.d + b.w, b.v, b.w, b.d, QColor(150, 150, 150, 70));           // abajo
            face(b.u, b.v + b.d, b.d, b.h, QColor(70, 220, 110, 70));                  // derecha
            face(b.u + b.d, b.v + b.d, b.w, b.h, QColor(60, 160, 255, 70));            // frente
            face(b.u + b.d + b.w, b.v + b.d, b.d, b.h, QColor(255, 90, 90, 70));       // izquierda
            face(b.u + 2 * b.d + b.w, b.v + b.d, b.w, b.h, QColor(255, 220, 70, 70));  // espalda
            if (z >= 5.0) {
                QFont f = p.font();
                f.setPixelSize(qMax(8, int(z * 1.5)));
                p.setFont(f);
                p.setPen(QColor(255, 255, 255, 170));
                p.drawText(QPointF(o.x() + (b.u + b.d) * z + 2, o.y() + (b.v + b.d) * z + f.pixelSize()), QString::fromUtf8(b.name));
            }
        }
    }

    QImage m_img, m_base;
    QList<QImage> m_undo;
    int m_pos = 0;
    QPixmap m_checker;
    std::vector<char> m_touched;
    Tool m_tool = Pencil;
    QColor m_color = QColor(255, 255, 255);
    int m_size = 1, m_opacity = 255;
    bool m_round = false, m_filled = false, m_template = false, m_grid = true, m_slim = false;
    bool m_drawing = false, m_panning = false;
    QPoint m_start, m_last, m_hover = QPoint(-1, -1), m_lastPos;
    QPointF m_pan;
    double m_mul = 1.0;
};

// Editor de skins: herramientas de pintura, vista 3D en vivo, plantilla de zonas, capas y color.
class SkinStudio : public QDialog {
   public:
    SkinStudio(const QImage& tex, bool slim, const QString& name, const QImage& cape, QWidget* parent) : QDialog(parent), m_slim(slim)
    {
        setWindowTitle(QObject::tr("Editor de skin"));
        setMinimumSize(900, 580);
        {
            const QRect avail = screen() ? screen()->availableGeometry() : QRect(0, 0, 1280, 720);
            resize(qMin(1280, int(avail.width() * 0.94)), qMin(820, int(avail.height() * 0.9)));
        }
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(12);
        auto* body = new QHBoxLayout();
        body->setSpacing(14);

        m_canvas = new TextureCanvas(tex, this);
        m_canvas->setSlim(slim);

        // herramientas
        auto* tools = new QVBoxLayout();
        tools->setSpacing(6);
        auto* toolGroup = new QButtonGroup(this);
        toolGroup->setExclusive(true);
        const struct {
            const char* text;
            const char* tip;
            TextureCanvas::Tool tool;
        } defs[] = { { "Lapiz", "Lapiz (B)", TextureCanvas::Pencil },    { "Borrador", "Borrador (E)", TextureCanvas::Eraser },
                     { "Relleno", "Cubo de relleno (G)", TextureCanvas::Fill }, { "Gotero", "Gotero (I). Clic derecho tambien", TextureCanvas::Picker },
                     { "Linea", "Linea (L)", TextureCanvas::Line },         { "Rectangulo", "Rectangulo (R)", TextureCanvas::Rect },
                     { "Circulo", "Circulo / elipse (C)", TextureCanvas::Ellipse } };
        for (const auto& d : defs) {
            auto* b = new QPushButton(QObject::tr(d.text), this);
            b->setCheckable(true);
            b->setProperty("seg", true);
            b->setToolTip(QObject::tr(d.tip));
            toolGroup->addButton(b);
            tools->addWidget(b);
            const TextureCanvas::Tool tool = d.tool;
            connect(b, &QPushButton::clicked, this, [this, tool]() { m_canvas->setTool(tool); });
            m_toolButtons.append(b);
        }
        m_toolButtons.first()->setChecked(true);
        tools->addSpacing(8);
        tools->addWidget(Sagiri::makeButton(this, QObject::tr("Deshacer"), false, [this]() { m_canvas->undo(); }, "undo"));
        tools->addWidget(Sagiri::makeButton(this, QObject::tr("Rehacer"), false, [this]() { m_canvas->redo(); }));
        tools->addStretch(1);
        auto* toolsW = new QWidget(this);
        toolsW->setLayout(tools);
        toolsW->setFixedWidth(124);
        body->addWidget(toolsW);

        // vista 3D
        m_view = new Sagiri::SkinView(this);
        m_view->setMinimumWidth(280);
        m_view->setCape(cape);
        body->addWidget(m_view, 1);

        // textura y controles
        auto* right = new QVBoxLayout();
        right->setSpacing(8);
        auto* hint = new QLabel(QObject::tr("<b>Textura</b>  (clic izquierdo pinta, clic derecho gotero, rueda = zoom, boton del medio = mover)"), this);
        hint->setWordWrap(true);
        right->addWidget(hint);
        right->addWidget(m_canvas, 1);

        auto* colorRow = new QHBoxLayout();
        m_swatch = new QPushButton(this);
        m_swatch->setFixedSize(46, 32);
        connect(m_swatch, &QPushButton::clicked, this, [this]() {
            const QColor c = QColorDialog::getColor(m_canvas->color(), this, QObject::tr("Color"), QColorDialog::ShowAlphaChannel);
            if (c.isValid())
                setColor(c);
        });
        m_hex = new QLineEdit(this);
        m_hex->setMaximumWidth(120);
        connect(m_hex, &QLineEdit::editingFinished, this, [this]() {
            const QColor c(m_hex->text().trimmed());
            if (c.isValid())
                setColor(c);
        });
        colorRow->addWidget(new QLabel(QObject::tr("Color:"), this));
        colorRow->addWidget(m_swatch);
        colorRow->addWidget(m_hex);
        colorRow->addStretch(1);
        right->addLayout(colorRow);
        static const char* kPalette[] = { "#000000", "#3a3a3a", "#7a7a7a", "#bdbdbd", "#ffffff", "#f5cba7", "#d9a066", "#a9714b", "#7b4a2d", "#4a2c17", "#ff2d2d", "#ff8a1f",
                                          "#ffd60a", "#8bdc3c", "#1e9e4a", "#22c7c7", "#2b6fff", "#1b2a8a", "#7a3cff", "#d63cff", "#ff5fa8", "#8f2a2a", "#2f4f2f", "#c9b27a" };
        auto* pal = new QGridLayout();
        pal->setSpacing(4);
        int pi = 0;
        for (const char* hexc : kPalette) {
            auto* pb = new QPushButton(this);
            pb->setFixedSize(22, 22);
            pb->setCursor(Qt::PointingHandCursor);
            pb->setStyleSheet(QString("QPushButton{background:%1;border:1px solid rgba(255,255,255,0.35);border-radius:6px;padding:0;}QPushButton:hover{border:2px solid #ffffff;}").arg(hexc));
            const QColor pc(hexc);
            connect(pb, &QPushButton::clicked, this, [this, pc]() { setColor(pc); });
            pal->addWidget(pb, pi / 12, pi % 12);
            ++pi;
        }
        right->addLayout(pal);
        m_recentRow = new QHBoxLayout();
        m_recentRow->setSpacing(4);
        right->addWidget(new QLabel(QObject::tr("Usados hace poco"), this));
        right->addLayout(m_recentRow);

        auto addSlider = [this, right](const QString& label, int lo, int hi, int val, const std::function<void(int)>& fn) {
            auto* row = new QHBoxLayout();
            auto* l = new QLabel(label, this);
            l->setMinimumWidth(78);
            auto* s = new QSlider(Qt::Horizontal, this);
            s->setRange(lo, hi);
            s->setValue(val);
            auto* v = new QLabel(QString::number(val), this);
            v->setMinimumWidth(34);
            connect(s, &QSlider::valueChanged, this, [v, fn](int x) {
                v->setText(QString::number(x));
                fn(x);
            });
            row->addWidget(l);
            row->addWidget(s, 1);
            row->addWidget(v);
            right->addLayout(row);
        };
        addSlider(QObject::tr("Tamano"), 1, 8, 1, [this](int x) { m_canvas->setBrushSize(x); });
        addSlider(QObject::tr("Opacidad"), 0, 255, 255, [this](int x) { m_canvas->setOpacity(x); });

        auto* shapeRow = new QHBoxLayout();
        auto* shapeGroup = new QButtonGroup(this);
        auto* sq = new QPushButton(QObject::tr("Cuadrado"), this);
        auto* rd = new QPushButton(QObject::tr("Redondo"), this);
        for (auto* sb : { sq, rd }) {
            sb->setCheckable(true);
            sb->setProperty("seg", true);
            shapeGroup->addButton(sb);
            shapeRow->addWidget(sb);
        }
        sq->setChecked(true);
        connect(sq, &QPushButton::clicked, this, [this]() { m_canvas->setRound(false); });
        connect(rd, &QPushButton::clicked, this, [this]() { m_canvas->setRound(true); });
        auto* filled = new Sagiri::UiCheckBox(QObject::tr("Formas rellenas"), this);
        connect(filled, &QCheckBox::toggled, this, [this](bool on) { m_canvas->setFilled(on); });
        shapeRow->addWidget(filled);
        shapeRow->addStretch(1);
        right->addLayout(shapeRow);

        auto* viewRow = new QHBoxLayout();
        auto* grid = new Sagiri::UiCheckBox(QObject::tr("Cuadricula"), this);
        grid->setChecked(true);
        connect(grid, &QCheckBox::toggled, this, [this](bool on) { m_canvas->setGridVisible(on); });
        auto* tpl = new Sagiri::UiCheckBox(QObject::tr("Plantilla de zonas"), this);
        connect(tpl, &QCheckBox::toggled, this, [this](bool on) { m_canvas->setTemplateVisible(on); });
        viewRow->addWidget(grid);
        viewRow->addWidget(tpl);
        viewRow->addStretch(1);
        right->addLayout(viewRow);

        auto* layerRow = new QHBoxLayout();
        layerRow->addWidget(new QLabel(QObject::tr("Capas en la vista 3D:"), this));
        const struct {
            const char* text;
            bool* flag;
        } layers[] = { { "Sombrero", &m_showHat }, { "Chaqueta", &m_showJacket }, { "Mangas", &m_showSleeves }, { "Pantalones", &m_showPants } };
        for (const auto& ly : layers) {
            auto* cb = new Sagiri::UiCheckBox(QObject::tr(ly.text), this);
            cb->setChecked(true);
            bool* flag = ly.flag;
            connect(cb, &QCheckBox::toggled, this, [this, flag](bool on) {
                *flag = on;
                refreshPreview();
            });
            layerRow->addWidget(cb);
        }
        layerRow->addStretch(1);
        right->addLayout(layerRow);

        auto* armRow = new QHBoxLayout();
        armRow->addWidget(new QLabel(QObject::tr("Brazos:"), this));
        auto* armGroup = new QButtonGroup(this);
        auto* steve = new QPushButton(QObject::tr("Ancho (Steve)"), this);
        auto* alex = new QPushButton(QObject::tr("Delgado (Alex)"), this);
        for (auto* ab : { steve, alex }) {
            ab->setCheckable(true);
            ab->setProperty("seg", true);
            armGroup->addButton(ab);
            armRow->addWidget(ab);
        }
        (slim ? alex : steve)->setChecked(true);
        connect(steve, &QPushButton::clicked, this, [this]() {
            m_slim = false;
            m_canvas->setSlim(false);
            refreshPreview();
        });
        connect(alex, &QPushButton::clicked, this, [this]() {
            m_slim = true;
            m_canvas->setSlim(true);
            refreshPreview();
        });
        armRow->addStretch(1);
        right->addLayout(armRow);

        auto* rightW = new QWidget(this);
        rightW->setLayout(right);
        rightW->setMinimumWidth(440);
        body->addWidget(rightW, 2);
        root->addLayout(body, 1);

        // barra de abajo: nombre y botones siempre visibles
        auto* bottom = new QHBoxLayout();
        bottom->addWidget(new QLabel(QObject::tr("Nombre de la skin:"), this));
        m_name = new QLineEdit(name, this);
        bottom->addWidget(m_name, 1);
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Cancelar"), false, [this]() { reject(); }));
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Guardar skin"), true, [this]() {
            if (!skinName().isEmpty())
                accept();
        }, "check"));
        root->addLayout(bottom);

        m_canvas->onChanged = [this]() { refreshPreview(); };
        m_canvas->onColorPicked = [this](const QColor& c) { setColor(c); };
        setColor(QColor(255, 255, 255), false);
        refreshPreview();
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
    }
    QImage result() const { return m_canvas->image(); }
    QString skinName() const { return m_name->text().trimmed(); }
    bool slim() const { return m_slim; }

   protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->modifiers() & Qt::ControlModifier) {
            if (e->key() == Qt::Key_Z) {
                m_canvas->undo();
                return;
            }
            if (e->key() == Qt::Key_Y) {
                m_canvas->redo();
                return;
            }
        }
        static const int keys[] = { Qt::Key_B, Qt::Key_E, Qt::Key_G, Qt::Key_I, Qt::Key_L, Qt::Key_R, Qt::Key_C };
        if (!(e->modifiers() & ~Qt::ShiftModifier)) {
            for (int i = 0; i < 7; ++i) {
                if (e->key() == keys[i] && i < m_toolButtons.size()) {
                    m_toolButtons.at(i)->click();
                    return;
                }
            }
        }
        QDialog::keyPressEvent(e);
    }

   private:
    void setColor(const QColor& c, bool remember = true)
    {
        m_canvas->setColor(c);
        m_swatch->setStyleSheet(QString("QPushButton{background:%1;border:1px solid rgba(255,255,255,0.55);border-radius:8px;}").arg(c.name(QColor::HexArgb)));
        m_hex->setText(c.name());
        if (!remember)
            return;
        m_recent.removeAll(c);
        m_recent.prepend(c);
        while (m_recent.size() > 12)
            m_recent.removeLast();
        Sagiri::clearLayout(m_recentRow);
        for (const QColor& rc : m_recent) {
            auto* b = new QPushButton();
            b->setFixedSize(22, 22);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(QString("QPushButton{background:%1;border:1px solid rgba(255,255,255,0.35);border-radius:6px;padding:0;}QPushButton:hover{border:2px solid #ffffff;}").arg(rc.name(QColor::HexArgb)));
            connect(b, &QPushButton::clicked, this, [this, rc]() { setColor(rc); });
            m_recentRow->addWidget(b);
        }
        m_recentRow->addStretch(1);
    }

    void refreshPreview()
    {
        QImage img = m_canvas->image();
        auto clear = [&img](int x, int y, int w, int h) {
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx)
                    img.setPixel(xx, yy, 0);
        };
        if (!m_showHat)
            clear(32, 0, 32, 16);
        if (!m_showJacket)
            clear(16, 32, 24, 16);
        if (!m_showSleeves) {
            clear(40, 32, 16, 16);
            clear(48, 48, 16, 16);
        }
        if (!m_showPants) {
            clear(0, 32, 16, 16);
            clear(0, 48, 16, 16);
        }
        m_view->setSkin(img, m_slim);
    }

    TextureCanvas* m_canvas = nullptr;
    Sagiri::SkinView* m_view = nullptr;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_hex = nullptr;
    QPushButton* m_swatch = nullptr;
    QHBoxLayout* m_recentRow = nullptr;
    QList<QPushButton*> m_toolButtons;
    QList<QColor> m_recent;
    bool m_slim = false, m_showHat = true, m_showJacket = true, m_showSleeves = true, m_showPants = true;
};

}  // namespace

void SkinsPage::editSelected()
{
    auto* skin = m_list ? m_list->skin(m_selected) : nullptr;
    if (!skin) {
        emit toast(tr("Elige primero una skin."));
        return;
    }
    const QString capeId = skin->getCapeId();  // se guarda antes: la lista puede moverse en memoria al instalar
    SkinStudio dlg(skin->getTexture(), skin->getModel() == SkinModel::SLIM, skin->name() + " editada", m_capes.value(capeId), this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    QString name = dlg.skinName();
    name.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
    if (name.isEmpty())
        name = "skin editada";
    QTemporaryDir tmp;
    const QString file = tmp.filePath("skin.png");
    if (!tmp.isValid() || !dlg.result().save(file, "PNG")) {
        emit toast(tr("No pude guardar la skin editada."));
        return;
    }
    const bool slim = dlg.slim();
    const QString msg = m_list->installSkin(file, name + ".png");
    if (!msg.isEmpty()) {
        emit toast(msg);
        return;
    }
    for (int r = 0; r < m_list->rowCount(); ++r) {  // la skin nueva conserva el modelo elegido y la capa
        const QString key = m_list->data(m_list->index(r), Qt::UserRole).toString();
        auto* ns = m_list->skin(key);
        if (ns && ns->name() == name) {
            ns->setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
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
        QString statusText = it.status;
        if (it.state == Sagiri::Downloads::Running) {
            if (it.total > 0)
                statusText += QString("  -  %1%").arg(int(100.0 * double(it.done) / double(it.total)));
            if (it.total > 1000000 && it.speed > 0)
                statusText += "  -  " + Sagiri::Downloads::speedText(it.speed);
        }
        r.status->setText(statusText);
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

namespace {
// Secciones de CurseForge, ATLauncher y GDLauncher en la pagina "Otros launchers" (solo salen las que estan instaladas).
void addMoreLauncherSections(QVBoxLayout* list, int& idx, const std::function<void(const QString&)>& toast, const std::function<void()>& changed, const std::function<void()>& rescan)
{
    struct Src {
        QString title;
        QList<Sagiri::ExternalInstance> items;
    };
    const Src sources[] = { { QObject::tr("CurseForge App"), Sagiri::scanCurseForge() },
                            { QObject::tr("ATLauncher"), Sagiri::scanATLauncher() },
                            { QObject::tr("GDLauncher"), Sagiri::scanGDLauncher() } };
    for (const Src& s : sources) {
        if (s.items.isEmpty())
            continue;
        list->addWidget(new QLabel(QString("<h2>%1</h2>").arg(s.title.toHtmlEscaped())));
        for (const auto& m : s.items) {
            auto* f = new Sagiri::GlassFrame();
            f->setObjectName("card");
            auto* h = new QHBoxLayout(f);
            h->setContentsMargins(16, 12, 16, 12);
            h->setSpacing(14);
            auto* ic = new QLabel(f);
            ic->setFixedSize(48, 48);
            ic->setAlignment(Qt::AlignCenter);
            ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 30).pixmap(30, 30));
            ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
            h->addWidget(ic);
            auto* col = new QVBoxLayout();
            col->addWidget(new QLabel(QString("<b>%1</b>").arg(m.name.toHtmlEscaped()), f));
            QString info = QString(m.loader.isEmpty() ? "vanilla" : m.loader.toLatin1().constData()) + " " + m.mc;
            if (!m.loader.isEmpty() && !m.loaderVersion.isEmpty())
                info += " (" + m.loaderVersion + ")";
            if (m.mc.isEmpty())
                info = QObject::tr("Version desconocida");
            auto* subL = new QLabel(info.trimmed(), f);
            subL->setStyleSheet("color:#9aa7c7;");
            col->addWidget(subL);
            h->addLayout(col, 1);
            if (m.linked) {
                auto* done = new QLabel(QObject::tr("Ya esta en tu biblioteca"), f);
                done->setStyleSheet("color:#9aa7c7;");
                h->addWidget(done);
            } else {
                const Sagiri::ExternalInstance copy = m;
                h->addWidget(Sagiri::makeButton(f, QObject::tr("Vincular"), true, [copy, toast, changed, rescan]() {
                    const QString err = Sagiri::linkModrinthProfile(copy);
                    toast(err.isEmpty() ? QObject::tr("\"%1\" vinculada.").arg(copy.name) : err);
                    changed();
                    rescan();
                }, "plus"));
            }
            list->addWidget(f);
            Sagiri::fadeIn(f, qMin(idx++ * 40, 300));
        }
    }
}
}  // namespace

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
    addMoreLauncherSections(m_list, idx, [this](const QString& t) { emit toast(t); }, [this]() { emit changed(); }, [this]() { rescan(); });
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
        if (!m.loader.isEmpty() && m.loader != "vanilla" && !m.loaderVersion.isEmpty())
            sub += " (" + m.loaderVersion + ")";
        if (m.mc.isEmpty())
            sub = tr("Version desconocida: abre este perfil una vez en Modrinth y pulsa Buscar de nuevo");
        else if (!m.loader.isEmpty() && m.loader != "vanilla" && m.loaderVersion.isEmpty())
            sub += tr("  -  falta la version del cargador");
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

// ================================================================= SagiriShotsPage
SagiriShotsPage::SagiriShotsPage(QWidget* parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack);

    // pagina 0: cuadricula de miniaturas
    auto* gp = new QWidget();
    auto* gv = new QVBoxLayout(gp);
    gv->setContentsMargins(0, 0, 0, 0);
    gv->setSpacing(12);
    auto* head = new QHBoxLayout();
    head->addWidget(new QLabel(tr("<h1>Capturas</h1>")), 1);
    m_filter = new QComboBox(gp);
    head->addWidget(m_filter);
    head->addWidget(Sagiri::makeButton(gp, tr("Actualizar"), false, [this]() { reload(); }, "refresh"));
    head->addWidget(Sagiri::makeButton(gp, tr("Abrir carpeta"), false, [this]() {
        if (!m_visible.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_visible.first().path).absolutePath()));
    }, "folder"));
    gv->addLayout(head);
    m_info = new QLabel(gp);
    m_info->setStyleSheet("color:#9aa7c7;");
    gv->addWidget(m_info);
    auto* host = new QWidget();
    m_grid = new QGridLayout(host);
    m_grid->setSpacing(14);
    m_grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    gv->addWidget(wrapScroll(host), 1);
    m_stack->addWidget(gp);
    connect(m_filter, &QComboBox::activated, this, [this]() { rebuildGrid(); });

    // pagina 1: visor de una captura
    auto* vp = new QWidget();
    auto* vv = new QVBoxLayout(vp);
    vv->setContentsMargins(0, 0, 0, 0);
    vv->setSpacing(10);
    auto* vh = new QHBoxLayout();
    vh->addWidget(Sagiri::makeButton(vp, tr("Volver"), false, [this]() { m_stack->setCurrentIndex(0); }, "chevl"));
    m_caption = new QLabel(vp);
    vh->addWidget(m_caption, 1);
    vh->addWidget(Sagiri::makeButton(vp, tr("Copiar"), false, [this]() {
        if (m_cur < 0 || m_cur >= m_visible.size())
            return;
        QGuiApplication::clipboard()->setImage(QImage(m_visible.at(m_cur).path));
        emit toast(tr("Captura copiada al portapapeles."));
    }, "image"));
    vh->addWidget(Sagiri::makeButton(vp, tr("Abrir carpeta"), false, [this]() {
        if (m_cur >= 0 && m_cur < m_visible.size())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_visible.at(m_cur).path).absolutePath()));
    }, "folder"));
    vh->addWidget(Sagiri::makeButton(vp, tr("Eliminar"), false, [this]() {
        if (m_cur < 0 || m_cur >= m_visible.size())
            return;
        const QString path = m_visible.at(m_cur).path;
        if (QMessageBox::question(this, tr("Eliminar captura"), tr("Mover esta captura a la papelera?")) != QMessageBox::Yes)
            return;
        if (!QFile::moveToTrash(path))
            QFile::remove(path);
        m_stack->setCurrentIndex(0);
        reload();
    }, "trash"));
    vv->addLayout(vh);
    auto* mid = new QHBoxLayout();
    mid->addWidget(Sagiri::makeButton(vp, QString(), false, [this]() { showShot(m_cur - 1); }, "chevl"));
    m_big = new QLabel(vp);
    m_big->setAlignment(Qt::AlignCenter);
    m_big->setMinimumSize(200, 200);
    m_big->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    mid->addWidget(m_big, 1);
    mid->addWidget(Sagiri::makeButton(vp, QString(), false, [this]() { showShot(m_cur + 1); }, "chevr"));
    vv->addLayout(mid, 1);
    m_stack->addWidget(vp);
}

void SagiriShotsPage::reload()
{
    m_shots.clear();
    QStringList names;
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        auto* inst = list->at(i);
        const QDir d(QDir(inst->gameRoot()).filePath("screenshots"));
        if (!d.exists())
            continue;
        const QFileInfoList files = d.entryInfoList(QStringList() << "*.png" << "*.jpg" << "*.jpeg", QDir::Files, QDir::Time);
        for (const QFileInfo& fi : files) {
            Shot s;
            s.path = fi.absoluteFilePath();
            s.instance = inst->name();
            s.when = fi.lastModified();
            m_shots.append(s);
        }
        if (!files.isEmpty())
            names << inst->name();
    }
    std::sort(m_shots.begin(), m_shots.end(), [](const Shot& a, const Shot& b) { return a.when > b.when; });
    const QString cur = m_filter->currentData().toString();
    m_filter->clear();
    m_filter->addItem(tr("Todas las instancias"), QString());
    names.removeDuplicates();
    for (const QString& n : names)
        m_filter->addItem(n, n);
    m_filter->setCurrentIndex(qMax(0, m_filter->findData(cur)));
    rebuildGrid();
}

void SagiriShotsPage::rebuildGrid()
{
    ++m_token;
    Sagiri::clearLayout(m_grid);
    m_visible.clear();
    const QString filter = m_filter->currentData().toString();
    for (const Shot& s : m_shots) {
        if (filter.isEmpty() || s.instance == filter)
            m_visible.append(s);
    }
    m_info->setText(m_visible.isEmpty() ? tr("Todavia no hay capturas. Dentro del juego pulsa F2 para sacar una.")
                                        : tr("%1 capturas (se muestran las mas recientes primero).").arg(m_visible.size()));
    const int shown = qMin(int(m_visible.size()), 150);
    const int cols = qMax(2, (width() - 60) / 252);
    QList<QPointer<QLabel>> labels;
    QStringList paths;
    for (int i = 0; i < shown; ++i) {
        const Shot& s = m_visible.at(i);
        auto* c = new Sagiri::LinkCard();
        c->setObjectName("card");
        c->setFixedSize(236, 180);
        auto* v = new QVBoxLayout(c);
        v->setContentsMargins(8, 8, 8, 8);
        v->setSpacing(4);
        auto* img = new QLabel(c);
        img->setFixedSize(220, 124);
        img->setAlignment(Qt::AlignCenter);
        img->setStyleSheet("background:rgba(255,255,255,0.06);border-radius:10px;");
        v->addWidget(img);
        auto* cap = new QLabel(QString("<b>%1</b><br><span style='color:#9aa7c7'>%2</span>").arg(s.instance.toHtmlEscaped(), s.when.toString("dd/MM/yyyy HH:mm")), c);
        v->addWidget(cap);
        connect(c, &Sagiri::LinkCard::clicked, this, [this, i]() { openViewer(i); });
        m_grid->addWidget(c, i / cols, i % cols);
        Sagiri::fadeIn(c, qMin(i * 25, 300));
        labels << QPointer<QLabel>(img);
        paths << s.path;
    }
    if (paths.isEmpty())
        return;
    const int token = m_token;
    auto* watcher = new QFutureWatcher<QList<QImage>>(this);
    connect(watcher, &QFutureWatcher<QList<QImage>>::finished, this, [this, watcher, token, labels]() {
        const QList<QImage> imgs = watcher->result();
        watcher->deleteLater();
        if (token != m_token)
            return;
        for (int i = 0; i < imgs.size() && i < labels.size(); ++i) {
            if (labels.at(i) && !imgs.at(i).isNull())
                labels.at(i)->setPixmap(Sagiri::roundedPixmap(QPixmap::fromImage(imgs.at(i)), 220, 124, 10));
        }
    });
    watcher->setFuture(QtConcurrent::run([paths]() {
        QList<QImage> out;
        for (const QString& p : paths) {
            QImageReader r(p);
            r.setAutoTransform(true);
            const QSize s = r.size();
            if (s.isValid())
                r.setScaledSize(s.scaled(440, 248, Qt::KeepAspectRatioByExpanding));
            out << r.read();
        }
        return out;
    }));
}

void SagiriShotsPage::openViewer(int index)
{
    showShot(index);
    m_stack->setCurrentIndex(1);
    setFocus();
}

void SagiriShotsPage::showShot(int index)
{
    if (index < 0 || index >= m_visible.size())
        return;
    m_cur = index;
    const Shot& s = m_visible.at(index);
    m_bigPm = QPixmap(s.path);
    m_caption->setText(QString("<b>%1</b>  -  %2  -  %3").arg(s.instance.toHtmlEscaped(), s.when.toString("dd/MM/yyyy HH:mm"), QFileInfo(s.path).fileName().toHtmlEscaped()));
    QTimer::singleShot(0, this, [this]() {
        if (!m_bigPm.isNull())
            m_big->setPixmap(m_bigPm.scaled(m_big->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    });
}

void SagiriShotsPage::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (m_stack->currentIndex() == 1 && !m_bigPm.isNull())
        m_big->setPixmap(m_bigPm.scaled(m_big->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void SagiriShotsPage::keyPressEvent(QKeyEvent* e)
{
    if (m_stack->currentIndex() == 1) {
        if (e->key() == Qt::Key_Left) {
            showShot(m_cur - 1);
            return;
        }
        if (e->key() == Qt::Key_Right) {
            showShot(m_cur + 1);
            return;
        }
        if (e->key() == Qt::Key_Escape) {
            m_stack->setCurrentIndex(0);
            return;
        }
    }
    QWidget::keyPressEvent(e);
}

// ================================================================= SetupDialog
SetupDialog::SetupDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Instalacion de SagiriPrism"));
    setModal(true);
    setMinimumSize(660, 470);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(30, 26, 30, 22);
    v->setSpacing(14);
    m_stack = new QStackedWidget(this);
    v->addWidget(m_stack, 1);

    auto addPage = [this](const QString& title, const QString& sub) -> QVBoxLayout* {
        auto* w = new QWidget();
        auto* pv = new QVBoxLayout(w);
        pv->setContentsMargins(0, 0, 0, 0);
        pv->setSpacing(14);
        auto* top = new QHBoxLayout();
        top->setSpacing(16);
        auto* ic = new QLabel(w);
        ic->setPixmap(Sagiri::appIcon().pixmap(56, 56));
        top->addWidget(ic, 0, Qt::AlignTop);
        auto* tl = new QVBoxLayout();
        tl->addWidget(new QLabel(QString("<h1>%1</h1>").arg(title.toHtmlEscaped()), w));
        auto* s = new QLabel(sub, w);
        s->setWordWrap(true);
        s->setStyleSheet("color:#9aa7c7;");
        tl->addWidget(s);
        top->addLayout(tl, 1);
        pv->addLayout(top);
        m_stack->addWidget(w);
        return pv;
    };

    // 1. bienvenida
    {
        auto* pv = addPage(tr("Bienvenido a SagiriPrism"), tr("Vamos a dejar todo listo en unos pasos. Despues puedes cambiar cualquier cosa en Configuracion."));
        auto* box = new Sagiri::GlassFrame();
        box->setObjectName("card");
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(18, 16, 18, 16);
        bv->setSpacing(8);
        for (const QString& line : { tr("Tus instancias, skins, capturas y noticias en un solo lugar."),
                                     tr("Instala modpacks, mods, texturas y shaders desde Modrinth y CurseForge."),
                                     tr("Usa tus instancias de Prism Launcher o Modrinth App sin copiar archivos.") }) {
            auto* l = new QLabel(line, box);
            l->setWordWrap(true);
            bv->addWidget(l);
        }
        pv->addWidget(box);
        pv->addStretch(1);
    }
    // 2. apariencia
    {
        auto* pv = addPage(tr("Elige como se ve"), tr("Toca un tema para probarlo al instante."));
        auto* row = new QHBoxLayout();
        row->setSpacing(16);
        const QString current = Sagiri::Config::get().themeId();
        const QList<QPair<QString, QString>> themes = { { "modern", tr("Moderno") }, { "modrinth", tr("Modrinth") } };
        for (const auto& th : themes) {
            const Sagiri::Theme t = Sagiri::presetOf(th.first);
            auto* card = new Sagiri::LinkCard();
            card->setObjectName("card");
            card->setFixedSize(230, 170);
            card->setProperty("frameAccent", true);
            auto* cv = new QVBoxLayout(card);
            cv->setContentsMargins(12, 12, 12, 12);
            auto* prev = new QLabel(card);
            QPixmap pm(206, 100);
            pm.fill(Qt::transparent);
            QPainter pp(&pm);
            pp.setRenderHint(QPainter::Antialiasing);
            pp.setPen(Qt::NoPen);
            pp.setBrush(t.bg);
            pp.drawRoundedRect(QRectF(0, 0, 206, 100), 12, 12);
            pp.setBrush(t.panel2);
            pp.drawRoundedRect(QRectF(10, 10, 60, 80), 8, 8);
            pp.setBrush(t.panel);
            pp.drawRoundedRect(QRectF(80, 10, 116, 40), 8, 8);
            pp.setBrush(t.accent);
            pp.drawRoundedRect(QRectF(80, 60, 70, 26), 13, 13);
            pp.end();
            prev->setPixmap(pm);
            cv->addWidget(prev);
            auto* name = new QLabel(QString("<b>%1</b>").arg(th.second.toHtmlEscaped()), card);
            name->setAlignment(Qt::AlignCenter);
            cv->addWidget(name);
            card->setGlassRim(th.first == current);
            m_themeCards.append(qMakePair(th.first, static_cast<QFrame*>(card)));
            const QString id = th.first;
            connect(card, &Sagiri::LinkCard::clicked, this, [this, id]() {
                Sagiri::Config::get().setThemeId(id);
                for (const auto& tc : m_themeCards)
                    static_cast<Sagiri::GlassFrame*>(tc.second)->setGlassRim(tc.first == id);
            });
            row->addWidget(card);
        }
        row->addStretch(1);
        pv->addLayout(row);
        pv->addStretch(1);
    }
    // 3. accesos directos (solo Windows)
#ifdef Q_OS_WIN
    {
        auto* pv = addPage(tr("Accesos directos"), tr("Elige donde quieres tener el launcher a mano. Si no se puede crear alguno, todo sigue funcionando igual."));
        auto* box = new Sagiri::GlassFrame();
        box->setObjectName("card");
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(18, 16, 18, 18);
        bv->setSpacing(14);
        auto* d = new Sagiri::SwitchBox(tr("Crear un acceso directo en el escritorio"), box);
        d->setChecked(true);
        auto* s = new Sagiri::SwitchBox(tr("Crear un acceso directo en el menu Inicio"), box);
        connect(d, &QCheckBox::toggled, this, [this](bool on) { m_desktop = on; });
        connect(s, &QCheckBox::toggled, this, [this](bool on) { m_start = on; });
        bv->addWidget(d);
        bv->addWidget(s);
        pv->addWidget(box);
        pv->addStretch(1);
    }
#else
    m_desktop = false;
#endif
    // 4. cuenta de Microsoft (solo si todavia no hay una)
    if (!APPLICATION->accounts()->anyAccountIsValid()) {
        auto* pv = addPage(tr("Tu cuenta de Minecraft"), tr("Para jugar necesitas iniciar sesion con tu cuenta de Microsoft. Tambien puedes hacerlo mas tarde desde tu perfil."));
        auto* box = new Sagiri::GlassFrame();
        box->setObjectName("card");
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(18, 16, 18, 18);
        bv->setSpacing(12);
        m_accStatus = new QLabel(tr("Todavia no has iniciado sesion."), box);
        m_accStatus->setStyleSheet("color:#9aa7c7;");
        bv->addWidget(m_accStatus);
        bv->addWidget(Sagiri::makeButton(box, tr("Iniciar sesion con Microsoft"), true, [this]() {
            auto account = MSALoginDialog::newAccount(this);
            if (!account)
                return;
            auto* accs = APPLICATION->accounts();
            accs->addAccount(account);
            if (accs->count() == 1)
                accs->setDefaultAccount(account);
            m_accStatus->setText(tr("Cuenta conectada: %1").arg(account->profileName()));
        }, "user"), 0, Qt::AlignLeft);
        pv->addWidget(box);
        pv->addStretch(1);
    }
    // 5. listo
    {
        auto* pv = addPage(tr("Todo listo"), tr("SagiriPrism esta preparado. Disfruta tus partidas."));
        pv->addStretch(1);
    }

    auto* foot = new QHBoxLayout();
    m_step = new QLabel(this);
    m_step->setStyleSheet("color:#9aa7c7;");
    foot->addWidget(m_step);
    foot->addStretch(1);
    m_back = Sagiri::makeButton(this, tr("Atras"), false, [this]() { goTo(m_stack->currentIndex() - 1); });
    m_next = Sagiri::makeButton(this, tr("Siguiente"), true, [this]() {
        if (m_stack->currentIndex() + 1 >= m_stack->count())
            accept();
        else
            goTo(m_stack->currentIndex() + 1);
    });
    foot->addWidget(m_back);
    foot->addWidget(m_next);
    v->addLayout(foot);
    goTo(0);
}

void SetupDialog::goTo(int index)
{
    index = qBound(0, index, m_stack->count() - 1);
    m_stack->setCurrentIndex(index);
    m_step->setText(tr("Paso %1 de %2").arg(index + 1).arg(m_stack->count()));
    m_back->setEnabled(index > 0);
    m_next->setText(index + 1 >= m_stack->count() ? tr("Terminar") : tr("Siguiente"));
}

// ================================================================= BedrockPage
namespace {
// Los nombres de los packs a veces son claves ("pack.name") que estan en texts/*.lang
QString bedrockText(const QString& value, const QString& packDir)
{
    if (value.isEmpty() || value.contains(' ') || !(value.startsWith("pack.") || value.contains(".name") || value.contains(".description") || value.startsWith("resourcePack.")))
        return value;
    for (const char* lang : { "en_US", "es_ES", "es_MX", "en_GB" }) {
        QFile f(QDir(packDir).filePath(QString("texts/%1.lang").arg(lang)));
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(value + "=")) {
                QString v = line.mid(value.size() + 1);
                const int c = v.indexOf("\t#");
                if (c >= 0)
                    v = v.left(c);
                return v.trimmed();
            }
        }
    }
    return value;
}
}  // namespace

BedrockPage::BedrockPage(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto* head = new QHBoxLayout();
    head->setSpacing(16);
    auto* ic = new QLabel(this);
    ic->setPixmap(Sagiri::roundedPixmap(Sagiri::gameIcon(0), 84, 84, 18));
    head->addWidget(ic);
    auto* tl = new QVBoxLayout();
    tl->addWidget(new QLabel(tr("<h1>Minecraft Bedrock</h1>"), this));
    m_info = new QLabel(this);
    m_info->setStyleSheet("color:#9aa7c7;");
    tl->addWidget(m_info);
    head->addLayout(tl, 1);
    head->addWidget(Sagiri::makeButton(this, tr("Abrir carpeta"), false, []() {
        const QStringList d = Sagiri::bedrockDataDirs();
        if (!d.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(d.first()));
    }, "folder"));
    head->addWidget(Sagiri::makeButton(this, tr("Jugar"), true, [this]() {
        if (m_launch)
            m_launch();
    }, "play"));
    v->addLayout(head);

    auto* tabs = new QHBoxLayout();
    auto* grp = new QButtonGroup(this);
    grp->setExclusive(true);
    auto* tex = new QPushButton(tr("Texturas"), this);
    auto* add = new QPushButton(tr("Complementos"), this);
    for (auto* b : { tex, add }) {
        b->setCheckable(true);
        b->setProperty("seg", true);
        grp->addButton(b);
        tabs->addWidget(b);
    }
    tex->setChecked(true);
    connect(tex, &QPushButton::clicked, this, [this]() {
        m_tab = "resource";
        rebuild();
    });
    connect(add, &QPushButton::clicked, this, [this]() {
        m_tab = "behavior";
        rebuild();
    });
    tabs->addStretch(1);
    auto* hid = new Sagiri::UiCheckBox(tr("Mostrar ocultos"), this);
    connect(hid, &QCheckBox::toggled, this, [this](bool on) {
        m_showHidden = on;
        rebuild();
    });
    tabs->addWidget(hid);
    tabs->addWidget(Sagiri::makeButton(this, tr("Actualizar"), false, [this]() { reload(); }, "refresh"));
    v->addLayout(tabs);

    auto* host = new QWidget();
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(10);
    v->addWidget(wrapScroll(host), 1);
}

void BedrockPage::reload()
{
    m_packs = scan();
    rebuild();
}

QList<BedrockPage::Pack> BedrockPage::scan() const
{
    QList<Pack> out;
    QSet<QString> seen;
    const struct {
        const char* sub;
        const char* kind;
        bool dev;
    } kinds[] = { { "resource_packs", "resource", false },
                  { "behavior_packs", "behavior", false },
                  { "development_resource_packs", "resource", true },
                  { "development_behavior_packs", "behavior", true } };
    for (const QString& base : Sagiri::bedrockDataDirs()) {
        for (const auto& k : kinds) {
            const QFileInfoList dirs = QDir(QDir(base).filePath(k.sub)).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo& fi : dirs) {
                if (seen.contains(fi.absoluteFilePath()))
                    continue;
                QFile mf(QDir(fi.absoluteFilePath()).filePath("manifest.json"));
                if (!mf.open(QIODevice::ReadOnly))
                    continue;
                QByteArray raw = mf.readAll();
                if (raw.startsWith("\xEF\xBB\xBF"))
                    raw.remove(0, 3);
                const QJsonObject header = QJsonDocument::fromJson(raw).object().value("header").toObject();
                Pack p;
                p.dir = fi.absoluteFilePath();
                p.kind = QString::fromLatin1(k.kind);
                p.dev = k.dev;
                p.uuid = header.value("uuid").toString();
                p.name = bedrockText(header.value("name").toString(), p.dir);
                p.desc = bedrockText(header.value("description").toString(), p.dir);
                if (p.name.isEmpty())
                    p.name = fi.fileName();
                const QJsonArray ver = header.value("version").toArray();
                if (ver.size() >= 3)
                    p.version = QString("%1.%2.%3").arg(ver.at(0).toInt()).arg(ver.at(1).toInt()).arg(ver.at(2).toInt());
                for (const char* img : { "pack_icon.png", "pack_icon.jpg", "world_icon.jpeg" }) {
                    if (QFileInfo::exists(QDir(p.dir).filePath(img))) {
                        p.iconPath = QDir(p.dir).filePath(img);
                        break;
                    }
                }
                seen.insert(p.dir);
                out << p;
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Pack& a, const Pack& b) { return a.name.toLower() < b.name.toLower(); });
    return out;
}

void BedrockPage::rebuild()
{
    Sagiri::clearLayout(m_list);
    const QStringList hidden = Sagiri::Config::get().value("bedrock_hidden").toStringList();
    int shown = 0, hiddenCount = 0;
    for (const Pack& p : m_packs) {
        if (p.kind != m_tab)
            continue;
        const QString key = p.uuid.isEmpty() ? p.dir : p.uuid;
        const bool isHidden = hidden.contains(key);
        if (isHidden)
            ++hiddenCount;
        if (isHidden && !m_showHidden)
            continue;
        auto* f = new Sagiri::GlassFrame();
        f->setObjectName("card");
        auto* h = new QHBoxLayout(f);
        h->setContentsMargins(14, 12, 14, 12);
        h->setSpacing(14);
        auto* ic = new QLabel(f);
        ic->setFixedSize(56, 56);
        ic->setAlignment(Qt::AlignCenter);
        ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:12px;");
        const QPixmap pm(p.iconPath);
        if (!p.iconPath.isEmpty() && !pm.isNull())
            ic->setPixmap(Sagiri::roundedPixmap(pm, 56, 56, 12));
        else
            ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 28).pixmap(28, 28));
        h->addWidget(ic, 0, Qt::AlignTop);
        auto* col = new QVBoxLayout();
        col->setSpacing(4);
        QString title = QString("<b>%1</b>").arg(p.name.toHtmlEscaped());
        if (!p.version.isEmpty())
            title += QString(" <span style='color:#9aa7c7'>%1</span>").arg(p.version.toHtmlEscaped());
        if (p.dev)
            title += QString(" <span style='color:#9aa7c7'>(%1)</span>").arg(tr("desarrollo"));
        if (isHidden)
            title += QString(" <span style='color:#9aa7c7'>(%1)</span>").arg(tr("oculto"));
        auto* tt = new QLabel(title, f);
        tt->setWordWrap(true);
        col->addWidget(tt);
        if (!p.desc.isEmpty()) {
            auto* dd = new QLabel(p.desc.left(160), f);
            dd->setWordWrap(true);
            dd->setStyleSheet("color:#b9c2da;");
            col->addWidget(dd);
        }
        h->addLayout(col, 1);
        h->addWidget(Sagiri::makeButton(f, isHidden ? tr("Mostrar") : tr("Ocultar"), false, [this, key]() {
            auto& cfg = Sagiri::Config::get();
            QStringList l = cfg.value("bedrock_hidden").toStringList();
            if (l.contains(key))
                l.removeAll(key);
            else
                l << key;
            cfg.setValueQuiet("bedrock_hidden", l);
            rebuild();
        }), 0, Qt::AlignVCenter);
        Sagiri::fadeIn(f, qMin(shown * 30, 300));
        m_list->addWidget(f);
        ++shown;
    }
    if (Sagiri::bedrockDataDirs().isEmpty())
        m_info->setText(tr("No encontre la carpeta de datos de Minecraft Bedrock (abre el juego una vez)."));
    else
        m_info->setText(tr("%1 en esta pestana, %2 ocultos. Ocultar no borra nada: solo los quita de esta lista.").arg(shown).arg(hiddenCount));
    if (shown == 0) {
        auto* none = new QLabel(m_tab == "resource" ? tr("No hay texturas instaladas.") : tr("No hay complementos instalados."));
        none->setStyleSheet("color:#9aa7c7;");
        m_list->addWidget(none);
    }
    m_list->addStretch(1);
}

// Boton "Mostrar en la carpeta" en cada archivo (mod, textura o shader): abre el explorador con el archivo seleccionado.
void InstancePage::addLocationButtons()
{
    for (auto* f : m_frames) {
        if (f->findChild<QPushButton*>("rowLocate"))
            continue;
        const QString p = f->property("path").toString();
        auto* hl = qobject_cast<QHBoxLayout*>(f->layout());
        if (p.isEmpty() || !hl)
            continue;
        auto* b = new QPushButton(f);
        b->setObjectName("rowLocate");
        b->setIcon(Sagiri::icon("folder", Qt::white, 16));
        b->setFixedSize(34, 34);
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(tr("Mostrar en la carpeta:\n%1").arg(QDir::toNativeSeparators(p)));
        connect(b, &QPushButton::clicked, this, [p]() {
#ifdef Q_OS_WIN
            QProcess::startDetached("explorer.exe", QStringList() << "/select," << QDir::toNativeSeparators(p));
#else
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(p).absolutePath()));
#endif
        });
        hl->insertWidget(qMax(0, int(hl->count()) - 2), b);
    }
}

// ------------------------------------------------------------------ botones extra de la instancia y seleccion multiple
namespace {
// Busca la fila (QHBoxLayout) que contiene un widget, aunque este dentro de otros contenedores.
QHBoxLayout* findRowLayout(QLayout* l, QWidget* w)
{
    if (!l)
        return nullptr;
    if (auto* hb = qobject_cast<QHBoxLayout*>(l)) {
        if (hb->indexOf(w) >= 0)
            return hb;
    }
    for (int i = 0; i < l->count(); ++i) {
        if (auto* r = findRowLayout(l->itemAt(i)->layout(), w))
            return r;
    }
    for (int i = 0; i < l->count(); ++i) {
        if (QWidget* cw = l->itemAt(i)->widget()) {
            if (auto* r = findRowLayout(cw->layout(), w))
                return r;
        }
    }
    return nullptr;
}
}  // namespace

void InstancePage::addExtras()
{
    // Orden: el engranaje azul abre los ajustes de la instancia, "Seleccionar" va junto a los botones de la lista de contenido,
    // y Mundos, Registro, Exportar y demas estan en el menu de tres puntos (Seleccionar varios archivos tambien).
    if (auto* sb = [this]() -> Sagiri::SettingsButton* {
            for (auto* pb : findChildren<QPushButton*>()) {
                if (auto* s = dynamic_cast<Sagiri::SettingsButton*>(pb))
                    return s;
            }
            return nullptr;
        }()) {
        if (!sb->property("rewired").toBool()) {
            sb->setProperty("rewired", true);
            QObject::disconnect(sb, &QAbstractButton::clicked, nullptr, nullptr);
            connect(sb, &QAbstractButton::clicked, this, [this]() { emit settingsRequested(m_id); });
            sb->setToolTip(tr("Ajustes de la instancia"));
        }
    }
    if (!m_selToggle) {
        m_selToggle = Sagiri::makeButton(this, tr("Seleccionar"), false, [this]() {
            m_selecting = !m_selecting;
            if (m_selBar)
                m_selBar->setVisible(m_selecting);
            for (auto* f : m_frames) {
                if (auto* cb = f->findChild<QCheckBox*>("rowSelect"))
                    cb->setVisible(m_selecting);
            }
            updateSelCount();
        }, "check");
        QPushButton* anchorBtn = nullptr;
        for (auto* b : findChildren<QPushButton*>()) {
            if (b != m_selToggle && b->text().contains(tr("Cargar archivos"))) {
                anchorBtn = b;
                break;
            }
        }
        QHBoxLayout* bar = anchorBtn ? findRowLayout(layout(), anchorBtn) : nullptr;
        if (bar)
            bar->insertWidget(bar->indexOf(anchorBtn) + 1, m_selToggle);
        else
            m_selToggle->hide();  // sin fila conocida: queda en el menu de tres puntos
    }
    // barra de acciones de la seleccion (abajo)
    if (!m_selBar && layout()) {
        m_selBar = new Sagiri::GlassFrame(this);
        m_selBar->setObjectName("card");
        auto* bl = new QHBoxLayout(m_selBar);
        bl->setContentsMargins(14, 8, 14, 8);
        bl->setSpacing(8);
        m_selCount = new QLabel(m_selBar);
        bl->addWidget(m_selCount, 1);
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Todo"), false, [this]() {
            for (auto* f : m_frames) {
                if (auto* cb = f->findChild<QCheckBox*>("rowSelect")) {
                    if (!f->isHidden())
                        cb->setChecked(true);
                }
            }
        }));
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Activar"), false, [this]() { selectionAction("enable"); }));
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Desactivar"), false, [this]() { selectionAction("disable"); }));
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Actualizar"), false, [this]() { selectionAction("update"); }));
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Borrar"), false, [this]() { selectionAction("delete"); }));
        bl->addWidget(Sagiri::makeButton(m_selBar, tr("Cerrar"), false, [this]() {
            if (m_selToggle)
                m_selToggle->click();
        }));
        layout()->addWidget(m_selBar);
        m_selBar->setVisible(m_selecting);
    }
    // casilla en cada archivo
    for (auto* f : m_frames) {
        if (f->findChild<QCheckBox*>("rowSelect"))
            continue;
        auto* hl = qobject_cast<QHBoxLayout*>(f->layout());
        if (!hl || f->property("path").toString().isEmpty())
            continue;
        auto* cb = new Sagiri::UiCheckBox(QString(), f);
        cb->setObjectName("rowSelect");
        cb->setVisible(m_selecting);
        connect(cb, &QCheckBox::toggled, this, [this]() { updateSelCount(); });
        hl->insertWidget(0, cb);
        auto* vb = new QPushButton(f);  // cambiar de version (Modrinth)
        vb->setObjectName("rowVersions");
        vb->setIcon(Sagiri::icon("refresh", Qt::white, 16));
        vb->setFixedSize(34, 34);
        vb->setCursor(Qt::PointingHandCursor);
        vb->setToolTip(tr("Elegir otra version"));
        const QString vpath = f->property("path").toString();
        connect(vb, &QPushButton::clicked, this, [this, vpath]() { emit versionsRequested(m_id, vpath); });
        hl->insertWidget(qMax(0, int(hl->count()) - 2), vb);
    }
    updateSelCount();
}

QStringList InstancePage::selectedPaths() const
{
    QStringList out;
    for (auto* f : m_frames) {
        auto* cb = f->findChild<QCheckBox*>("rowSelect");
        if (cb && cb->isChecked())
            out << f->property("path").toString();
    }
    return out;
}

void InstancePage::updateSelCount()
{
    if (m_selCount)
        m_selCount->setText(tr("%1 seleccionados").arg(selectedPaths().size()));
}

void InstancePage::selectionAction(const QString& what)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        if (m_selCount)
            m_selCount->setText(tr("Marca primero algunos archivos."));
        return;
    }
    if (what == "delete") {
        if (QMessageBox::question(this, tr("Borrar"), tr("Se moveran %1 archivos a la papelera. ¿Seguir?").arg(paths.size())) != QMessageBox::Yes)
            return;
        for (const QString& p : paths) {
            if (!QFile::moveToTrash(p))
                QFile::remove(p);
        }
    } else if (what == "disable") {  // solo los mods se pueden desactivar (se les agrega .disabled)
        for (const QString& p : paths) {
            if (p.endsWith(".jar", Qt::CaseInsensitive))
                QFile::rename(p, p + ".disabled");
        }
    } else if (what == "enable") {
        for (const QString& p : paths) {
            if (p.endsWith(".disabled", Qt::CaseInsensitive))
                QFile::rename(p, p.left(p.size() - 9));
        }
    } else if (what == "update") {
        for (const QString& p : paths)
            updateOne(p);
        return;  // updateOne recarga la lista cuando termina
    }
    setInstance(m_id);  // recarga la lista
}
