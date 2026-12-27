// SPDX-License-Identifier: GPL-3.0-only
#include "BloqueWindow.h"

#include <QAbstractButton>
#include <QDoubleSpinBox>
#include <QApplication>
#include <QDialog>
#include <QGuiApplication>
#include <QSet>
#include <QDataStream>
#include <QTextBrowser>
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "meta/Index.h"
#include <QFormLayout>
#include <QStandardPaths>
#include "LaunchMode.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "minecraft/World.h"
#include <QPointer>
#include <QScrollBar>
#include <QDirIterator>
#include <QVersionNumber>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include "SagiriGameIcons.h"
#include "archive/ArchiveReader.h"
#include <QMimeData>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QImageReader>
#include <QInputDialog>
#include <QMainWindow>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#include "Application.h"
#include "HardwareInfo.h"
#include "BaseInstance.h"
#include "InstanceImportTask.h"
#include "InstanceList.h"
#include "SagiriCore.h"
#include "SagiriLaunchers.h"
#include "SagiriPages.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/auth/AccountList.h"
#include "settings/SettingsObject.h"
#include "ui/MainWindow.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/IconPickerDialog.h"
#include "ui/dialogs/MSALoginDialog.h"
#include "ui/dialogs/skins/SkinManageDialog.h"

namespace {

using Sagiri::Http;

QString loaderName(PackProfile* pp)
{
    if (!pp)
        return QString();
    if (!pp->getComponentVersion("net.neoforged").isEmpty())
        return "NeoForge";
    if (!pp->getComponentVersion("net.minecraftforge").isEmpty())
        return "Forge";
    if (!pp->getComponentVersion("net.fabricmc.fabric-loader").isEmpty())
        return "Fabric";
    if (!pp->getComponentVersion("org.quiltmc.quilt-loader").isEmpty())
        return "Quilt";
    return QString();
}

QString describe(MinecraftInstance* inst)
{
    QStringList parts;
    if (auto* pp = inst->getPackProfile()) {
        const QString loader = loaderName(pp), mc = pp->getComponentVersion("net.minecraft");
        if (!loader.isEmpty())
            parts << loader;
        if (!mc.isEmpty())
            parts << mc;
    }
    return parts.join(" - ");
}

QPushButton* action(QWidget* parent, const QString& text, bool primary, const std::function<void()>& fn, const QString& iconName = QString())
{
    QPushButton* b = primary ? new Sagiri::PrimaryButton(text, parent) : new QPushButton(text, parent);
    b->setProperty("primary", primary);
    b->setCursor(Qt::PointingHandCursor);
    if (!iconName.isEmpty()) {
        b->setIcon(Sagiri::icon(iconName, Qt::white, 18));
        b->setIconSize(QSize(18, 18));
    }
    QObject::connect(b, &QPushButton::clicked, parent, [fn]() { fn(); });
    return b;
}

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

QLabel* title(const QString& text, const QString& sub = QString())
{
    auto* l = new QLabel(sub.isEmpty() ? QString("<h1>%1</h1>").arg(text) : QString("<h1>%1</h1><p style='color:#9aa7c7'>%2</p>").arg(text, sub));
    l->setWordWrap(true);
    return l;
}

void clearLayout(QLayout* l)
{
    while (QLayoutItem* it = l->takeAt(0)) {
        delete it->widget();
        delete it;
    }
}

QString shortNum(qint64 n)
{
    if (n >= 1000000)
        return QString::number(n / 1000000.0, 'f', 1) + "M";
    if (n >= 1000)
        return QString::number(n / 1000.0, 'f', 1) + "k";
    return QString::number(n);
}

QString clip(const QString& s, int n)
{
    return s.size() > n ? s.left(n - 3) + "..." : s;
}

// Tarjeta de proyecto de Modrinth: icono real, titulo, autor, descripcion y boton.
QFrame* projectCard(QWidget* parent, const QJsonObject& h, const QString& btnText, const std::function<void()>& fn)
{
    auto* f = new QFrame(parent);
    f->setObjectName("card");
    auto* v = new QVBoxLayout(f);
    v->setSpacing(8);
    auto* top = new QHBoxLayout();
    auto* ic = new QLabel(f);
    ic->setFixedSize(72, 72);
    ic->setAlignment(Qt::AlignCenter);
    ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 40).pixmap(40, 40));
    const QString iconUrl = h.value("icon_url").toString();
    if (!iconUrl.isEmpty())
        Http::get().pixmap(QUrl(iconUrl), ic, [ic](const QPixmap& p) { ic->setPixmap(Sagiri::roundedPixmap(p, 72, 72, 14)); });
    top->addWidget(ic);
    auto* tv = new QVBoxLayout();
    auto* t = new QLabel(QString("<b>%1</b>").arg(h.value("title").toString().toHtmlEscaped()), f);
    t->setWordWrap(true);
    auto* a = new QLabel(QObject::tr("por %1").arg(h.value("author").toString()), f);
    a->setStyleSheet("color:#9aa7c7;font-size:11px;");
    tv->addWidget(t);
    tv->addWidget(a);
    tv->addStretch(1);
    top->addLayout(tv, 1);
    v->addLayout(top);
    auto* d = new QLabel(clip(h.value("description").toString(), 110), f);
    d->setWordWrap(true);
    d->setStyleSheet("color:#9aa7c7;");
    d->setMinimumHeight(44);
    v->addWidget(d, 1);
    auto* row = new QHBoxLayout();
    auto* dl = new QLabel(QObject::tr("%1 descargas").arg(shortNum(qint64(h.value("downloads").toDouble()))), f);
    dl->setStyleSheet("color:#9aa7c7;font-size:11px;");
    row->addWidget(dl);
    row->addStretch(1);
    row->addWidget(action(f, btnText, true, fn, "download"));
    v->addLayout(row);
    return f;
}

// Tarjeta con miniatura (videos y noticias): al hacer clic abre el enlace.
Sagiri::LinkCard* mediaCard(QWidget* parent, const QString& titleText, const QString& sub, const QUrl& thumb, const QUrl& link)
{
    auto* c = new Sagiri::LinkCard(parent);
    c->setObjectName("card");
    c->setFixedWidth(300);
    auto* v = new QVBoxLayout(c);
    v->setContentsMargins(10, 10, 10, 12);
    v->setSpacing(8);
    auto* img = new QLabel(c);
    img->setFixedSize(280, 158);
    img->setAlignment(Qt::AlignCenter);
    img->setStyleSheet("background:rgba(255,255,255,0.06);border-radius:12px;");
    img->setPixmap(Sagiri::icon("image", QColor(255, 255, 255, 120), 40).pixmap(40, 40));
    if (thumb.isValid())
        Http::get().pixmap(thumb, img, [img](const QPixmap& p) { img->setPixmap(Sagiri::roundedPixmap(p, 280, 158, 12)); });
    v->addWidget(img);
    auto* t = new QLabel(QString("<b>%1</b>").arg(clip(titleText, 90).toHtmlEscaped()), c);
    t->setWordWrap(true);
    v->addWidget(t);
    auto* s = new QLabel(sub, c);
    s->setStyleSheet("color:#9aa7c7;font-size:11px;");
    v->addWidget(s);
    QObject::connect(c, &Sagiri::LinkCard::clicked, c, [link]() { QDesktopServices::openUrl(link); });
    return c;
}

struct Vid {
    QString id, title, published;
};

QList<Vid> parseFeed(const QByteArray& xml)
{
    QList<Vid> out;
    QXmlStreamReader r(xml);
    Vid cur;
    bool inEntry = false;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const auto n = r.qualifiedName();
            if (n == QLatin1String("entry")) {
                inEntry = true;
                cur = Vid();
            } else if (inEntry && n == QLatin1String("yt:videoId")) {
                cur.id = r.readElementText();
            } else if (inEntry && n == QLatin1String("title")) {
                cur.title = r.readElementText();
            } else if (inEntry && n == QLatin1String("published")) {
                cur.published = r.readElementText();
            }
        } else if (r.isEndElement() && r.qualifiedName() == QLatin1String("entry")) {
            if (!cur.id.isEmpty())
                out << cur;
            inEntry = false;
        }
    }
    return out;
}

struct Feed {
    const char* rss;
    const char* channel;
    const char* search;
};
const Feed kFeeds[2] = {
    { "https://www.youtube.com/feeds/videos.xml?channel_id=UCam8T03EOFBsNdR0thrFHdQ", "https://www.youtube.com/@VEGETTA777", "vegetta777" },
    { "https://www.youtube.com/feeds/videos.xml?user=KillerCreeper55", "https://www.youtube.com/@KillerCreeper55", "pacheco cara floja" },
};

// Fondo de la ventana: color, degradado de cristal o imagen propia.
// ------------------------------------------------------------ fondo con imagen (difuminado real y sin trabar la interfaz)
static void boxBlurH(const QRgb* src, QRgb* dst, int w, int h, int r)
{
    const int div = 2 * r + 1;
    for (int y = 0; y < h; ++y) {
        const QRgb* s = src + size_t(y) * w;
        QRgb* d = dst + size_t(y) * w;
        int sr = 0, sg = 0, sb = 0;
        for (int i = -r; i <= r; ++i) {
            const QRgb c = s[qBound(0, i, w - 1)];
            sr += qRed(c);
            sg += qGreen(c);
            sb += qBlue(c);
        }
        for (int x = 0; x < w; ++x) {
            d[x] = qRgb(sr / div, sg / div, sb / div);
            const QRgb add = s[qMin(w - 1, x + r + 1)], sub = s[qMax(0, x - r)];
            sr += qRed(add) - qRed(sub);
            sg += qGreen(add) - qGreen(sub);
            sb += qBlue(add) - qBlue(sub);
        }
    }
}

static void boxBlurV(const QRgb* src, QRgb* dst, int w, int h, int r)
{
    const int div = 2 * r + 1;
    for (int x = 0; x < w; ++x) {
        int sr = 0, sg = 0, sb = 0;
        for (int i = -r; i <= r; ++i) {
            const QRgb c = src[size_t(qBound(0, i, h - 1)) * w + x];
            sr += qRed(c);
            sg += qGreen(c);
            sb += qBlue(c);
        }
        for (int y = 0; y < h; ++y) {
            dst[size_t(y) * w + x] = qRgb(sr / div, sg / div, sb / div);
            const QRgb add = src[size_t(qMin(h - 1, y + r + 1)) * w + x], sub = src[size_t(qMax(0, y - r)) * w + x];
            sr += qRed(add) - qRed(sub);
            sg += qGreen(add) - qGreen(sub);
            sb += qBlue(add) - qBlue(sub);
        }
    }
}

// Tres pasadas de desenfoque por cajas = muy parecido a un desenfoque gaussiano, pero rapido.
static void gaussianBlur(QImage& img, double sigma)
{
    if (sigma < 0.5)
        return;
    const int r = qMax(1, int(std::lround((std::sqrt(4.0 * sigma * sigma + 1.0) - 1.0) / 2.0)));
    QImage tmp(img.size(), QImage::Format_RGB32);
    const int w = img.width(), h = img.height();
    for (int k = 0; k < 3; ++k) {
        boxBlurH(reinterpret_cast<const QRgb*>(img.constBits()), reinterpret_cast<QRgb*>(tmp.bits()), w, h, r);
        boxBlurV(reinterpret_cast<const QRgb*>(tmp.constBits()), reinterpret_cast<QRgb*>(img.bits()), w, h, r);
    }
}

// Prepara la imagen de fondo ya del tamano de la ventana. Con difuminado se trabaja en pequeno y se amplia suavemente.
static QImage renderBackdrop(const QString& path, int w, int h, int blur)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize srcSize = reader.size();
    if (!srcSize.isValid() || w < 8 || h < 8)
        return QImage();
    const double lowF = blur > 0 ? qMin(1.0, 560.0 / qMax(w, h)) : 1.0;
    const int tw = qMax(8, int(w * lowF)), th = qMax(8, int(h * lowF));
    const QSize cover = srcSize.scaled(tw, th, Qt::KeepAspectRatioByExpanding);
    if (cover.width() < srcSize.width())
        reader.setScaledSize(cover);
    QImage img = reader.read();
    if (img.isNull())
        return QImage();
    if (img.size() != cover)
        img = img.scaled(cover, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(QImage::Format_RGB32);
    img = img.copy((img.width() - tw) / 2, (img.height() - th) / 2, tw, th);
    if (blur > 0)
        gaussianBlur(img, blur * 0.6 * lowF);  // 100 = unos 60 px de difuminado en pantalla
    if (img.size() != QSize(w, h))
        img = img.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QPainter p(&img);
    p.fillRect(img.rect(), QColor(0, 0, 0, 120));  // oscurece un poco para que se lea el texto
    return img;
}

class Backdrop : public QWidget {
   public:
    explicit Backdrop(QWidget* parent) : QWidget(parent)
    {
        m_debounce.setSingleShot(true);
        m_debounce.setInterval(30);
        connect(&m_debounce, &QTimer::timeout, this, [this]() { start(); });
    }
    void setLiveBlur(int v)  // mientras se mueve el deslizador: se ve al momento, sin guardar ni reaplicar el estilo
    {
        m_live = v;
        m_debounce.start();
    }
    void clearLive() { m_live = -1; }

   protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const auto& cfg = Sagiri::Config::get();
        const QString path = cfg.value("bg_path").toString();
        if (path != m_checkedPath) {  // se comprueba el archivo solo cuando cambia la ruta (no en cada repintado)
            m_checkedPath = path;
            m_pathExists = !path.isEmpty() && QFileInfo::exists(path);
        }
        if (!m_pathExists) {
            p.fillRect(rect(), cfg.theme().bg);
            m_want.clear();
            return;
        }
        const QString key = wantKey(path);
        if (key != m_want) {
            m_want = key;
            m_debounce.start();
        }
        if (!m_pm.isNull())
            p.drawPixmap(0, 0, m_pm);
        else
            p.fillRect(rect(), cfg.theme().bg);
    }

   private:
    int currentBlur() const { return m_live >= 0 ? m_live : qBound(0, Sagiri::Config::get().value("bg_blur", 0).toInt(), 100); }
    QString wantKey(const QString& path) const { return path + "|" + QString::number(width()) + "x" + QString::number(height()) + "|" + QString::number(currentBlur()); }
    void start()
    {
        const QString path = Sagiri::Config::get().value("bg_path").toString();
        if (path.isEmpty() || !QFileInfo::exists(path))
            return;
        const int w = width(), h = height(), blur = currentBlur();
        m_want = wantKey(path);
        const quint64 gen = ++m_gen;
        auto* watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, gen]() {
            const QImage img = watcher->result();
            watcher->deleteLater();
            if (gen != m_gen || img.isNull())
                return;  // llego tarde: ya hay una version mas nueva
            m_pm = QPixmap::fromImage(img);
            update();
        });
        watcher->setFuture(QtConcurrent::run([path, w, h, blur]() { return renderBackdrop(path, w, h, blur); }));
    }
    QTimer m_debounce;
    QString m_checkedPath;
    bool m_pathExists = false;
    QString m_want;
    QPixmap m_pm;
    int m_live = -1;
    quint64 m_gen = 0;
};

}  // namespace

namespace {

struct InstInfo {
    QString id, name, loader, mc;
    QIcon icon;
    qint64 last = 0;
    qint64 played = 0;
};

QList<InstInfo> collectInstances()
{
    QList<InstInfo> out;
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        auto* inst = list->at(i);
        InstInfo x;
        x.id = inst->id();
        x.name = inst->name();
        x.icon = APPLICATION->icons()->getIcon(inst->iconKey());
        if (auto* pp = inst->getPackProfile()) {
            x.loader = loaderName(pp);
            x.mc = pp->getComponentVersion("net.minecraft");
        }
        x.last = inst->lastLaunch();
        x.played = qint64(inst->totalTimePlayed());
        out << x;
    }
    return out;
}

struct Cat {
    const char* label;
    const char* facet;
};
const Cat kCatModpack[] = { { "Aventura", "adventure" }, { "Combate", "combat" }, { "Desafiante", "challenging" }, { "Ligero", "lightweight" },
                            { "Magia", "magic" }, { "Misiones", "quests" }, { "Multijugador", "multiplayer" }, { "Optimizacion", "optimization" },
                            { "Tecnologia", "technology" } };
const Cat kCatMod[] = { { "Aventura", "adventure" }, { "Decoracion", "decoration" }, { "Equipamiento", "equipment" }, { "Comida", "food" },
                        { "Biblioteca", "library" }, { "Magia", "magic" }, { "Mobs", "mobs" }, { "Optimizacion", "optimization" },
                        { "Almacenamiento", "storage" }, { "Tecnologia", "technology" }, { "Transporte", "transportation" }, { "Utilidad", "utility" },
                        { "Generacion del mundo", "worldgen" } };
const Cat kCatRes[] = { { "Combate", "combat" }, { "Maldito", "cursed" }, { "Decoracion", "decoration" }, { "Con mods", "modded" },
                        { "Realista", "realistic" }, { "Simplista", "simplistic" }, { "Tematico", "themed" }, { "Ajustes", "tweaks" },
                        { "Utilidad", "utility" }, { "Estilo vanilla", "vanilla-like" } };
const Cat kCatShader[] = { { "Caricatura", "cartoon" }, { "Maldito", "cursed" }, { "Fantasia", "fantasy" }, { "Realista", "realistic" },
                           { "Semi realista", "semi-realistic" }, { "Estilo vanilla", "vanilla-like" } };

QString agoText(const QString& iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    if (!t.isValid())
        return QString();
    const qint64 days = t.daysTo(QDateTime::currentDateTime());
    if (days <= 0)
        return QObject::tr("Hoy");
    if (days < 30)
        return QObject::tr("Hace %1 dias").arg(days);
    if (days < 365)
        return QObject::tr("Hace %1 meses").arg(days / 30);
    return QObject::tr("Hace %1 anos").arg(days / 365);
}

// Fila de resultado estilo Modrinth: icono grande, titulo y autor, descripcion, etiquetas y estadisticas a la derecha.
QFrame* discoverRow(QWidget* parent, const QJsonObject& h, const QString& btnText, const std::function<void()>& fn)
{
    auto* f = new Sagiri::GlassFrame(parent);
    f->setObjectName("card");
    auto* row = new QHBoxLayout(f);
    row->setContentsMargins(14, 12, 16, 12);
    row->setSpacing(16);
    auto* ic = new QLabel(f);
    ic->setFixedSize(96, 96);
    ic->setAlignment(Qt::AlignCenter);
    ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 44).pixmap(44, 44));
    ic->setStyleSheet("background:rgba(255,255,255,0.06);border-radius:16px;");
    const QString iconUrl = h.value("icon_url").toString();
    if (!iconUrl.isEmpty())
        Http::get().pixmap(QUrl(iconUrl), ic, [ic](const QPixmap& p) { ic->setPixmap(Sagiri::roundedPixmap(p, 96, 96, 16)); });
    row->addWidget(ic, 0, Qt::AlignTop);

    auto* mid = new QVBoxLayout();
    mid->setSpacing(6);
    auto* t = new QLabel(QString("<span style='font-size:16px'><b>%1</b></span> <span style='color:#9aa7c7'> por %2</span>")
                             .arg(h.value("title").toString().toHtmlEscaped(), h.value("author").toString().toHtmlEscaped()),
                         f);
    t->setWordWrap(true);
    mid->addWidget(t);
    auto* d = new QLabel(clip(h.value("description").toString(), 170), f);
    d->setWordWrap(true);
    d->setStyleSheet("color:#b9c2da;");
    mid->addWidget(d);
    auto* tags = new QHBoxLayout();
    tags->setSpacing(6);
    int shown = 0;
    for (const auto& cv : h.value("display_categories").toArray()) {
        if (shown++ >= 5)
            break;
        auto* chip = new QLabel(cv.toString(), f);
        chip->setProperty("chip", true);
        tags->addWidget(chip);
    }
    tags->addStretch(1);
    mid->addLayout(tags);
    mid->addStretch(1);
    row->addLayout(mid, 1);

    auto* right = new QVBoxLayout();
    right->setSpacing(8);
    right->addWidget(action(f, btnText, true, fn, "download"), 0, Qt::AlignRight);
    auto* stats = new QLabel(f);
    stats->setStyleSheet("color:#9aa7c7;");
    stats->setAlignment(Qt::AlignRight);
    stats->setText(QObject::tr("%1 descargas   -   %2 seguidores").arg(shortNum(qint64(h.value("downloads").toDouble())), shortNum(qint64(h.value("follows").toDouble()))));
    right->addWidget(stats);
    auto* upd = new QLabel(agoText(h.value("date_modified").toString()), f);
    upd->setStyleSheet("color:#9aa7c7;");
    upd->setAlignment(Qt::AlignRight);
    right->addWidget(upd);
    right->addStretch(1);
    row->addLayout(right);
    return f;
}

}  // namespace

void BloqueWindow::closeEvent(QCloseEvent* e)
{
    qApp->removeEventFilter(this);
    e->accept();
    if (m_classic)
        m_classic->close();  // al cerrar la ventana clasica, Prism termina con normalidad
}

namespace {
bool looksInstallable(const QString& f);
}  // namespace

bool BloqueWindow::eventFilter(QObject* obj, QEvent* e)
{
    if (e->type() == QEvent::MouseButtonRelease && m_pages && m_pages->currentIndex() == PageDiscover) {  // abrir el detalle de un resultado
        auto* me = static_cast<QMouseEvent*>(e);
        auto* w = qobject_cast<QWidget*>(obj);
        if (me->button() == Qt::LeftButton && w && w->window() == this) {
            bool onButton = false;
            QWidget* row = nullptr;
            for (QWidget* p = w; p; p = p->parentWidget()) {
                if (qobject_cast<QAbstractButton*>(p))
                    onButton = true;
                if (!p->property("pid").toString().isEmpty()) {
                    row = p;
                    break;
                }
            }
            if (row && !onButton) {
                const QString src = row->property("psrc").toString(), pid = row->property("pid").toString(), ptype = row->property("ptype").toString();
                QTimer::singleShot(0, this, [this, src, pid, ptype]() { openProjectDetail(src, pid, ptype); });
            }
        }
    }
    // Arrastrar archivos: se atiende aqui para que funcione sobre cualquier parte de la ventana,
    // aunque el widget que esta debajo no acepte que le suelten cosas.
    if (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::Drop) {
        auto* target = qobject_cast<QWidget*>(obj);
        if (target && target->window() == this) {
            auto* de = static_cast<QDropEvent*>(e);
            bool ok = false;
            if (de->mimeData() && de->mimeData()->hasUrls()) {
                for (const QUrl& u : de->mimeData()->urls())
                    ok = ok || (u.isLocalFile() && looksInstallable(u.toLocalFile()));
            }
            if (ok) {
                if (e->type() == QEvent::Drop)
                    dropEvent(de);
                else
                    de->acceptProposedAction();
                return true;
            }
        }
    }
    if (e->type() == QEvent::Show && obj->isWidgetType()) {
        auto* w = static_cast<QWidget*>(obj);
        if (w->isWindow() && (qobject_cast<QMainWindow*>(w) || qobject_cast<QDialog*>(w)))
            Sagiri::tintTitleBar(w, Sagiri::Config::get().theme());
    }
    if (e->type() == QEvent::MouseButtonRelease) {
        if (auto* b = qobject_cast<QAbstractButton*>(obj)) {
            if (b->isEnabled() && b->window() == this)
                Sagiri::playSound("click");
        }
    }
    return QMainWindow::eventFilter(obj, e);
}
void BloqueWindow::applyTheme()
{
    auto& cfg = Sagiri::Config::get();
    const Sagiri::Theme t = cfg.theme();
    const bool hasBg = QFileInfo::exists(cfg.value("bg_path").toString());
    const bool translucent = t.glass || hasBg;
    const int alpha = cfg.value("glass_alpha", t.glass ? 18 : (hasBg ? 86 : 100)).toInt();
    const QString family = cfg.value("font").toString().isEmpty() ? t.font : cfg.value("font").toString();
    // El estilo se aplica a toda la aplicacion: asi menus, dialogos y ventanas de Prism usan los mismos colores.
    qApp->setStyleSheet(Sagiri::buildStyleSheet(t, translucent, alpha, family, cfg.value("font_size", 10).toInt()));
    Sagiri::tintTitleBar(this, t);
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (w != this && w->isVisible() && (qobject_cast<QMainWindow*>(w) || qobject_cast<QDialog*>(w)))
            Sagiri::tintTitleBar(w, t);
    }
    if (centralWidget())
        centralWidget()->update();
    if (m_dlBtn)
        updateDownloadsButton();
}
void BloqueWindow::toast(const QString& text)
{
    Sagiri::playSound(text.startsWith("No ") || text.startsWith("Error") ? "err" : "note");
    const Sagiri::Theme t = Sagiri::Config::get().theme();
    auto* l = new Sagiri::GlassLabel(text, centralWidget());
    l->setStyleSheet(QString("background:%1;color:%2;border:1px solid %3;border-radius:14px;padding:10px 18px;font-weight:600;")
                         .arg(t.bg.darker(112).name(), t.text.name(), t.accent.name()));
    l->adjustSize();
    l->move((width() - l->width()) / 2, height() - l->height() - 28);
    l->show();
    l->raise();
    Sagiri::fadeIn(l);
    QTimer::singleShot(3200, l, &QObject::deleteLater);
}

QPixmap BloqueWindow::avatar(int px) const
{
    auto& cfg = Sagiri::Config::get();
    const QString path = cfg.value("avatar_path").toString();
    if (cfg.value("avatar_mode", "skin").toString() == "file" && QFileInfo::exists(path)) {
        const QPixmap pm(path);
        if (!pm.isNull())
            return Sagiri::roundedPixmap(pm, px, px, px / 2);
    }
    if (auto acc = APPLICATION->accounts()->defaultAccount()) {
        QImage tex;
        if (tex.loadFromData(acc->accountData()->minecraftProfile.skin.data) && tex.width() >= 64 && tex.height() >= 32) {
            QImage face(8, 8, QImage::Format_ARGB32);
            face.fill(Qt::transparent);
            QPainter fp(&face);
            fp.drawImage(0, 0, tex, 8, 8, 8, 8);    // cara
            fp.drawImage(0, 0, tex, 40, 8, 8, 8);   // capa externa (sombrero)
            fp.end();
            QPixmap pm = QPixmap::fromImage(face.scaled(px * 2, px * 2, Qt::IgnoreAspectRatio, Qt::FastTransformation));
            QPixmap out = Sagiri::roundedPixmap(pm, px * 2, px * 2, px);
            out.setDevicePixelRatio(2.0);
            return out;
        }
        const QPixmap face = acc->getFace(px, px);
        if (!face.isNull())
            return Sagiri::roundedPixmap(face, px, px, px / 2);
    }
    return Sagiri::icon("user", Qt::white, px).pixmap(px, px);
}

void BloqueWindow::launch(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (inst && !inst->isRunning()) {
        Sagiri::playSound("launch");
        APPLICATION->launch(inst);
    }
}

void BloqueWindow::changeIcon(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    IconPickerDialog dlg(this);
    dlg.execWithSelection(inst->iconKey());
    if (dlg.result() == QDialog::Accepted) {
        inst->setIconKey(dlg.selectedIconKey);
        refresh();
        if (m_curInst == id)
            m_instPage->setInstance(id);
    }
}

void BloqueWindow::deleteInstance(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    if (inst->isRunning()) {
        toast(tr("No se puede eliminar una instancia que esta abierta."));
        return;
    }
    const QString root = inst->instanceRoot();
    const bool linked = QFileInfo::exists(QDir(root).filePath("sagiri-link.txt"));
    QString ownBase = APPLICATION->settings()->get("InstanceDir").toString();
    if (QDir::isRelativePath(ownBase))
        ownBase = QDir(APPLICATION->dataRoot()).absoluteFilePath(ownBase);
    const bool foreign = !linked && !QDir(root).canonicalPath().startsWith(QDir(ownBase).canonicalPath());
    QString extra;
    if (linked)
        extra = tr("\n\nEsta instancia esta enlazada con otro launcher: solo se quitara el enlace, tus archivos originales NO se borran.");
    else if (foreign)
        extra = tr("\n\nEsta instancia esta en la carpeta de otro launcher: se borrara tambien alli.");
    const auto r = CustomMessageBox::selectable(this, tr("Eliminar instancia"),
                                                tr("Vas a eliminar \"%1\" y todos sus archivos (mundos, mods, ajustes).\n\nSeguro que quieres continuar?").arg(inst->name()) + extra,
                                                QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                       ->exec();
    if (r != QMessageBox::Yes)
        return;
    if (linked) {  // se quita primero el enlace: asi nunca se borran los archivos del otro launcher
        Sagiri::unlinkIfLink(QDir(root).filePath("minecraft"));
        Sagiri::unlinkIfLink(QDir(root).filePath(".minecraft"));
    }
    if (!APPLICATION->instances()->trashInstance(id))
        APPLICATION->instances()->deleteInstance(id);
    toast(tr("Instancia eliminada."));
    if (m_pages->currentIndex() == PageInstance)
        go(PageLibrary);
}

void BloqueWindow::openFolder(const QString& id)
{
    if (auto* inst = APPLICATION->instances()->getInstanceById(id))
        QDesktopServices::openUrl(QUrl::fromLocalFile(inst->instanceRoot()));
}

void BloqueWindow::createInstance()
{
    CreateInstanceDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        refresh();
        toast(tr("Instancia creada."));
    }
}

void BloqueWindow::fetchVersion(const QString& projectId, const QString& type, const QString& mc, const QString& loader, bool filtered,
                                const std::function<void(const QJsonObject&)>& cb)
{
    QUrl url("https://api.modrinth.com/v2/project/" + projectId + "/version");
    QUrlQuery q;
    if (filtered && !mc.isEmpty()) {
        QJsonArray gv;
        gv.append(mc);
        q.addQueryItem("game_versions", QString::fromUtf8(QJsonDocument(gv).toJson(QJsonDocument::Compact)));
    }
    if (filtered && type == "mod" && !loader.isEmpty()) {
        QJsonArray lv;
        lv.append(loader);
        q.addQueryItem("loaders", QString::fromUtf8(QJsonDocument(lv).toJson(QJsonDocument::Compact)));
    }
    url.setQuery(q);
    Http::get().json(url, this, [this, projectId, type, mc, loader, filtered, cb](const QJsonDocument& d) {
        const QJsonArray arr = d.array();
        if (arr.isEmpty() && filtered && type != "mod") {
            fetchVersion(projectId, type, mc, loader, false, cb);
            return;
        }
        cb(arr.isEmpty() ? QJsonObject() : arr.first().toObject());
    });
}

void BloqueWindow::downloadVersionFile(const QJsonObject& version, const QString& dir, const std::function<void(bool, const QString&)>& done)
{
    QJsonObject file;
    for (const auto& fv : version.value("files").toArray()) {
        const QJsonObject f = fv.toObject();
        if (f.value("primary").toBool()) {
            file = f;
            break;
        }
        if (file.isEmpty())
            file = f;
    }
    if (file.isEmpty()) {
        done(false, tr("No hay archivos en esa version."));
        return;
    }
    const QString name = file.value("filename").toString();
    const QString sha1 = file.value("hashes").toObject().value("sha1").toString();
    const int id = Sagiri::Downloads::get().begin(tr("Descargando %1").arg(name), tr("Conectando..."), {});
    Http::get().download(
        QUrl(file.value("url").toString()), this,
        [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b, QObject::tr("Descargando...")); },
        [this, dir, name, sha1, done, id](const QByteArray& b) {
            auto fail = [&](const QString& msg) {
                Sagiri::Downloads::get().finish(id, false, msg);
                done(false, msg);
            };
            if (b.isEmpty()) {
                fail(tr("No pude descargar el archivo."));
                return;
            }
            if (!sha1.isEmpty() && QCryptographicHash::hash(b, QCryptographicHash::Sha1).toHex() != sha1.toLatin1()) {
                fail(tr("No coincide la firma del archivo descargado."));
                return;
            }
            QDir().mkpath(dir);
            QFile f(QDir(dir).filePath(name));
            if (!f.open(QIODevice::WriteOnly)) {
                fail(tr("No pude guardar %1").arg(name));
                return;
            }
            f.write(b);
            f.close();
            Sagiri::Downloads::get().finish(id, true, tr("Guardado en la instancia"));
            done(true, QString());
        });
}

void BloqueWindow::installProject(const QString& projectId, const QString& type, const QString& instId, const QString& name)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst) {
        toast(tr("No hay una instancia elegida: crea una primero."));
        return;
    }
    QString mc, loader;
    if (auto* pp = inst->getPackProfile()) {
        mc = pp->getComponentVersion("net.minecraft");
        loader = loaderName(pp).toLower();
    }
    const QString dir = type == "mod" ? inst->modsRoot() : (type == "resourcepack" ? inst->resourcePacksDir() : inst->shaderPacksDir());
    fetchVersion(projectId, type, mc, loader, true, [this, dir, name, mc, loader, type](const QJsonObject& v) {
        if (v.isEmpty()) {
            toast(tr("No encontre una version compatible de \"%1\".").arg(name));
            return;
        }
        downloadVersionFile(v, dir, [](bool, const QString&) {});
        if (type != "mod")
            return;
        for (const auto& dv : v.value("dependencies").toArray()) {
            const QJsonObject d = dv.toObject();
            const QString dep = d.value("project_id").toString();
            if (d.value("dependency_type").toString() != "required" || dep.isEmpty())
                continue;
            fetchVersion(dep, "mod", mc, loader, true, [this, dir](const QJsonObject& dv2) {
                if (!dv2.isEmpty())
                    downloadVersionFile(dv2, dir, [](bool, const QString&) {});
            });
        }
    });
}

void BloqueWindow::loadFeed(int which)
{
    if (which < 0 || which > 2 || m_vidLoaded[which])
        return;
    m_vidLoaded[which] = true;
    QGridLayout* grid = m_vidGrid[which];
    clearLayout(grid);
    grid->addWidget(new QLabel(tr("Cargando..."), m_vidStack), 0, 0);
    auto fail = [this, grid, which]() {
        clearLayout(grid);
        grid->addWidget(new QLabel(tr("No pude cargar esta lista (revisa tu internet). Usa los botones de arriba para abrirla en YouTube."), m_vidStack), 0, 0);
        m_vidLoaded[which] = false;
    };
    if (which < 2) {
        Http::get().bytes(QUrl(kFeeds[which].rss), this, [this, grid, fail](const QByteArray& b) {
            const QList<Vid> vids = parseFeed(b);
            if (vids.isEmpty()) {
                fail();
                return;
            }
            clearLayout(grid);
            int n = 0;
            for (const auto& v : vids) {
                grid->addWidget(mediaCard(m_vidStack, v.title, v.published.left(10), QUrl("https://i.ytimg.com/vi/" + v.id + "/mqdefault.jpg"),
                                          QUrl("https://www.youtube.com/watch?v=" + v.id)),
                                n / 3, n % 3);
                ++n;
            }
        });
    } else {
        Http::get().json(QUrl("https://launchercontent.mojang.com/v2/javaPatchNotes.json"), this, [this, grid, fail](const QJsonDocument& d) {
            const QJsonArray entries = d.object().value("entries").toArray();
            if (entries.isEmpty()) {
                fail();
                return;
            }
            clearLayout(grid);
            int n = 0;
            for (const auto& ev : entries) {
                if (n >= 24)
                    break;
                const QJsonObject e = ev.toObject();
                const QString version = e.value("version").toString();
                QString img = e.value("image").toObject().value("url").toString();
                if (img.startsWith("/"))
                    img = "https://launchercontent.mojang.com" + img;
                const QString sub = e.value("type").toString() + " - " + e.value("date").toString().left(10);
                grid->addWidget(mediaCard(m_vidStack, e.value("title").toString(), sub, QUrl(img), QUrl("https://minecraft.wiki/w/Java_Edition_" + version)), n / 3, n % 3);
                ++n;
            }
        });
    }
}

QWidget* BloqueWindow::makeVideos()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(title(tr("Noticias"), tr("Novedades oficiales de Minecraft. Toca una noticia para leerla.")));
    auto* bar = new QHBoxLayout();
    bar->addStretch(1);
    bar->addWidget(action(w, tr("Actualizar"), false, [this]() {
        m_vidLoaded[2] = false;
        loadFeed(2);
    }, "refresh"));
    bar->addWidget(action(w, tr("Abrir minecraft.net"), false, []() { QDesktopServices::openUrl(QUrl("https://www.minecraft.net/en-us/articles")); }, "news"));
    v->addLayout(bar);
    m_vidStack = new QStackedWidget(w);
    auto* host = new QWidget();
    auto* hv = new QVBoxLayout(host);
    hv->setContentsMargins(0, 0, 0, 0);
    auto* gw = new QWidget(host);
    m_vidGrid[2] = new QGridLayout(gw);
    m_vidGrid[2]->setContentsMargins(0, 0, 0, 0);
    m_vidGrid[2]->setSpacing(12);
    hv->addWidget(gw);
    hv->addStretch(1);
    m_vidStack->addWidget(wrapScroll(host));
    v->addWidget(m_vidStack, 1);
    return w;
}

QWidget* BloqueWindow::makeAccount()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);
    v->addWidget(title(tr("Cuenta"), tr("Tu cuenta de Minecraft, tu foto de perfil y tus skins.")));
    auto* head = new QFrame(w);
    head->setObjectName("panel");
    auto* hl = new QHBoxLayout(head);
    m_accAvatar = new QLabel(head);
    m_accAvatar->setFixedSize(72, 72);
    hl->addWidget(m_accAvatar);
    auto* col = new QVBoxLayout();
    m_accName = new QLabel(head);
    col->addWidget(m_accName);
    auto* btns = new QHBoxLayout();
    btns->addWidget(action(head, tr("Editar skins y capas"), true, [this]() { go(PageSkins); }, "shirt"));
    btns->addWidget(action(head, tr("Foto de perfil: elegir imagen"), false, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, tr("Elegir foto de perfil"), QString(), tr("Imagenes (*.png *.jpg *.jpeg *.bmp *.webp)"));
        if (f.isEmpty())
            return;
        auto& cfg = Sagiri::Config::get();
        cfg.setValue("avatar_path", f);
        cfg.setValue("avatar_mode", "file");
        updateAccount();
    }, "image"));
    btns->addWidget(action(head, tr("Usar la cabeza de mi skin"), false, [this]() {
        Sagiri::Config::get().setValue("avatar_mode", "skin");
        updateAccount();
    }, "user"));
    btns->addStretch(1);
    col->addLayout(btns);
    hl->addLayout(col, 1);
    v->addWidget(head);

    auto* accPanel = new QFrame(w);
    accPanel->setObjectName("panel");
    auto* av = new QVBoxLayout(accPanel);
    av->addWidget(new QLabel(tr("<h3>Cuentas de Minecraft</h3>")));
    m_accounts = new QListWidget(accPanel);
    m_accounts->setIconSize(QSize(40, 40));
    av->addWidget(m_accounts, 1);
    auto* ab = new QHBoxLayout();
    ab->addWidget(action(accPanel, tr("Anadir cuenta de Microsoft"), true, [this]() {
        auto account = MSALoginDialog::newAccount(this);
        if (account) {
            APPLICATION->accounts()->addAccount(account);
            if (APPLICATION->accounts()->count() == 1)
                APPLICATION->accounts()->setDefaultAccount(account);
        }
    }, "plus"));
    ab->addWidget(action(accPanel, tr("Usar como predeterminada"), false, [this]() {
        if (!m_accounts->currentItem())
            return;
        APPLICATION->accounts()->setDefaultAccount(APPLICATION->accounts()->at(m_accounts->currentItem()->data(Qt::UserRole).toInt()));
    }, "check"));
    ab->addWidget(action(accPanel, tr("Quitar"), false, [this]() {
        if (!m_accounts->currentItem())
            return;
        APPLICATION->accounts()->removeAccount(APPLICATION->accounts()->index(m_accounts->currentItem()->data(Qt::UserRole).toInt()));
    }, "trash"));
    ab->addStretch(1);
    av->addLayout(ab);
    v->addWidget(accPanel, 1);
    return w;
}

QWidget* BloqueWindow::makeSettings()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(title(tr("Configuracion"), tr("Todo se cambia aqui mismo, sin ventanas aparte.")));
    auto* nav = new QListWidget(w);
    nav->setFixedWidth(210);
    nav->setIconSize(QSize(18, 18));
    auto* stack = new QStackedWidget(w);
    auto addSection = [nav, stack](QWidget* page, const QString& name, const char* iconName) {
        new QListWidgetItem(Sagiri::icon(iconName, Qt::white, 18), name, nav);
        stack->addWidget(wrapScroll(page));
    };
    auto& cfg = Sagiri::Config::get();

    // ---- Apariencia
    auto* ap = new QWidget();
    auto* av = new QGridLayout(ap);
    av->setAlignment(Qt::AlignTop);
    int r = 0;
    auto label = [ap](const QString& t) { return new QLabel(t, ap); };
    auto* themeBox = new QComboBox(ap);
    const struct {
        const char* id;
        const char* name;
    } themes[] = { { "modern", "Moderno" }, { "black", "Negro total" }, { "modrinth", "Modrinth" }, { "custom", "Personalizado" } };
    for (const auto& t : themes)
        themeBox->addItem(tr(t.name), QString::fromLatin1(t.id));
    themeBox->setCurrentIndex(qMax(0, themeBox->findData(cfg.themeId())));
    connect(themeBox, &QComboBox::activated, this, [themeBox]() { Sagiri::Config::get().setThemeId(themeBox->currentData().toString()); });
    av->addWidget(label(tr("Tema")), r, 0);
    av->addWidget(themeBox, r++, 1);

    auto* fontBox = new QComboBox(ap);
    fontBox->addItem(tr("Predeterminada"), QString());
    for (const QString& fam : QFontDatabase::families())
        fontBox->addItem(fam, fam);
    fontBox->setCurrentIndex(qMax(0, fontBox->findData(cfg.value("font").toString())));
    connect(fontBox, &QComboBox::activated, this, [fontBox]() { Sagiri::Config::get().setValue("font", fontBox->currentData().toString()); });
    av->addWidget(label(tr("Fuente de letra")), r, 0);
    av->addWidget(fontBox, r++, 1);

    auto* sizeSpin = new QSpinBox(ap);
    sizeSpin->setRange(8, 16);
    sizeSpin->setValue(cfg.value("font_size", 10).toInt());
    connect(sizeSpin, &QSpinBox::valueChanged, this, [](int val) { Sagiri::Config::get().setValue("font_size", val); });
    av->addWidget(label(tr("Tamano de letra")), r, 0);
    av->addWidget(sizeSpin, r++, 1);

    const struct {
        const char* key;
        const char* name;
    } colors[] = { { "c_bg", "Color de fondo" }, { "c_panel", "Color de paneles" }, { "c_text", "Color del texto" }, { "c_accent", "Color de acento" } };
    for (const auto& c : colors) {
        auto* b = new QPushButton(tr("Elegir..."), ap);
        const QString key = QString::fromLatin1(c.key);
        connect(b, &QPushButton::clicked, this, [this, key]() {
            const QColor col = QColorDialog::getColor(QColor(Sagiri::Config::get().value(key).toString()), this, tr("Elegir color"));
            if (col.isValid()) {
                Sagiri::Config::get().setValue(key, col.name());
                Sagiri::Config::get().setThemeId("custom");
            }
        });
        av->addWidget(label(tr(c.name) + tr(" (tema Personalizado)")), r, 0);
        av->addWidget(b, r++, 1);
    }

    auto* bgRow = new QHBoxLayout();
    bgRow->addWidget(action(ap, tr("Elegir imagen de fondo..."), true, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, tr("Imagen de fondo"), QString(), tr("Imagenes (*.png *.jpg *.jpeg *.bmp *.webp)"));
        if (!f.isEmpty())
            Sagiri::Config::get().setValue("bg_path", f);
    }, "image"));
    bgRow->addWidget(action(ap, tr("Quitar fondo"), false, []() { Sagiri::Config::get().setValue("bg_path", QString()); }, "trash"));
    bgRow->addStretch(1);
    av->addWidget(label(tr("Fondo del launcher")), r, 0);
    av->addLayout(bgRow, r++, 1);

    auto* blur = new QSlider(Qt::Horizontal, ap);
    blur->setRange(0, 100);
    blur->setValue(cfg.value("bg_blur", 0).toInt());
    auto* blurLbl = new QLabel(QString::number(blur->value()), ap);
    blurLbl->setMinimumWidth(30);
    m_blurValue = blur->value();
    m_blurPersist.setSingleShot(true);
    m_blurPersist.setInterval(600);
    connect(&m_blurPersist, &QTimer::timeout, this, [this]() {
        Sagiri::Config::get().setValueQuiet("bg_blur", m_blurValue);  // se guarda al final, no en cada paso
        if (auto* bd = dynamic_cast<Backdrop*>(centralWidget()))
            bd->clearLive();
    });
    connect(blur, &QSlider::valueChanged, this, [this, blurLbl](int val) {
        blurLbl->setText(QString::number(val));
        m_blurValue = val;
        if (auto* bd = dynamic_cast<Backdrop*>(centralWidget()))
            bd->setLiveBlur(val);
        m_blurPersist.start();
    });
    auto* blurRow = new QHBoxLayout();
    blurRow->addWidget(blur, 1);
    blurRow->addWidget(blurLbl);
    av->addWidget(label(tr("Difuminado de la imagen de fondo")), r, 0);
    av->addLayout(blurRow, r++, 1);

    auto* alpha = new QSlider(Qt::Horizontal, ap);
    alpha->setRange(0, 100);
    alpha->setValue(cfg.value("glass_alpha", cfg.theme().glass ? 18 : 78).toInt());
    m_alphaValue = alpha->value();
    m_alphaPersist.setSingleShot(true);
    m_alphaPersist.setInterval(220);
    connect(&m_alphaPersist, &QTimer::timeout, this, [this]() { Sagiri::Config::get().setValue("glass_alpha", m_alphaValue); });
    connect(alpha, &QSlider::valueChanged, this, [this](int val) {
        m_alphaValue = val;
        m_alphaPersist.start();  // el estilo se reaplica cuando dejas de mover el deslizador
    });
    av->addWidget(label(tr("Transparencia de paneles (con fondo o cristal)")), r, 0);
    av->addWidget(alpha, r++, 1);
    av->setColumnStretch(1, 1);
    addSection(ap, tr("Apariencia"), "palette");

    // ---- Sonido
    auto* so = new QWidget();
    auto* sl = new QGridLayout(so);
    sl->setAlignment(Qt::AlignTop);
    auto* snd = new Sagiri::SwitchBox(tr("Sonidos suaves en la interfaz (Windows)"), so);
    snd->setChecked(cfg.value("sound", true).toBool());
    connect(snd, &QCheckBox::toggled, this, [](bool on) { Sagiri::Config::get().setValue("sound", on); });
    sl->addWidget(snd, 0, 0, 1, 2);
    auto* vol = new QSlider(Qt::Horizontal, so);
    vol->setRange(0, 100);
    vol->setValue(cfg.value("volume", 40).toInt());
    connect(vol, &QSlider::valueChanged, this, [](int val) { Sagiri::Config::get().setValue("volume", val); });
    sl->addWidget(new QLabel(tr("Volumen"), so), 1, 0);
    sl->addWidget(vol, 1, 1);
    sl->addWidget(action(so, tr("Probar sonido"), false, []() { Sagiri::playSound("done"); }, "volume"), 2, 0);
    sl->setColumnStretch(1, 1);
    addSection(so, tr("Sonido"), "volume");

    // ---- Java y memoria
    auto* ja = new QWidget();
    auto* jl = new QGridLayout(ja);
    jl->setAlignment(Qt::AlignTop);
    auto settings = APPLICATION->settings();
    // La memoria se muestra en GB (Prism la guarda en MB: se convierte al guardar).
    const double totalGb = qMax(4.0, double(HardwareInfo::totalRamMiB()) / 1024.0);
    const double maxGb = std::floor(totalGb * 2.0) / 2.0;
    auto memRow = [&](const QString& key, double lowGb) {
        auto* box = new QWidget(ja);
        auto* h = new QHBoxLayout(box);
        h->setContentsMargins(0, 0, 0, 0);
        auto* slider = new QSlider(Qt::Horizontal, box);
        slider->setRange(int(lowGb * 2), int(maxGb * 2));
        auto* spin = new QDoubleSpinBox(box);
        spin->setDecimals(1);
        spin->setSingleStep(0.5);
        spin->setSuffix(" GB");
        spin->setRange(lowGb, maxGb);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setFixedWidth(110);
        const double cur = qBound(lowGb, double(settings->get(key).toInt()) / 1024.0, maxGb);
        spin->setValue(cur);
        slider->setValue(int(std::round(cur * 2.0)));
        connect(slider, &QSlider::valueChanged, spin, [spin](int v) { spin->setValue(v / 2.0); });
        connect(spin, &QDoubleSpinBox::valueChanged, slider, [slider](double v) { slider->setValue(int(std::round(v * 2.0))); });
        connect(spin, &QDoubleSpinBox::valueChanged, this, [key](double v) { APPLICATION->settings()->set(key, int(std::round(v * 1024.0))); });
        h->addWidget(slider, 1);
        h->addWidget(spin);
        return box;
    };
    auto* minMem = memRow("MinMemAlloc", 0.5);
    auto* maxMem = memRow("MaxMemAlloc", 1.0);
    auto* ramInfo = new QLabel(tr("Tu PC tiene %1 GB de RAM. Con 4 a 8 GB de memoria maxima Minecraft con mods suele ir bien.").arg(QString::number(totalGb, 'f', 1)), ja);
    ramInfo->setWordWrap(true);
    ramInfo->setStyleSheet("color:#9aa7c7;");
    auto* conc = new QSlider(Qt::Horizontal, ja);
    conc->setRange(1, 32);
    conc->setValue(qBound(1, settings->get("NumberOfConcurrentDownloads").toInt(), 32));
    auto* concLbl = new QLabel(QString::number(conc->value()), ja);
    concLbl->setMinimumWidth(30);
    connect(conc, &QSlider::valueChanged, this, [concLbl](int val) {
        concLbl->setText(QString::number(val));
        APPLICATION->settings()->set("NumberOfConcurrentDownloads", val);
    });
    auto* concBox = new QWidget(ja);
    auto* concRow = new QHBoxLayout(concBox);
    concRow->setContentsMargins(0, 0, 0, 0);
    concRow->addWidget(conc, 1);
    concRow->addWidget(concLbl);
    auto* concInfo = new QLabel(tr("Archivos que se descargan a la vez al instalar modpacks y juegos. Mas = mas rapido (si tu internet aguanta)."), ja);
    concInfo->setWordWrap(true);
    concInfo->setStyleSheet("color:#9aa7c7;");
    auto* cfKey = new QLineEdit(settings->get("FlameKeyOverride").toString(), ja);
    cfKey->setPlaceholderText(tr("Clave de la API de CurseForge (gratis en console.curseforge.com)"));
    connect(cfKey, &QLineEdit::editingFinished, this, [cfKey]() { APPLICATION->settings()->set("FlameKeyOverride", cfKey->text().trimmed()); });
    auto* javaPath = new QLineEdit(settings->get("JavaPath").toString(), ja);
    javaPath->setPlaceholderText(tr("vacio = automatico"));
    connect(javaPath, &QLineEdit::editingFinished, this, [javaPath]() { APPLICATION->settings()->set("JavaPath", javaPath->text()); });
    auto* jvm = new QLineEdit(settings->get("JvmArgs").toString(), ja);
    connect(jvm, &QLineEdit::editingFinished, this, [jvm]() { APPLICATION->settings()->set("JvmArgs", jvm->text()); });
    auto* console = new Sagiri::SwitchBox(tr("Mostrar la consola del juego"), ja);
    console->setChecked(settings->get("ShowConsole").toBool());
    connect(console, &QCheckBox::toggled, this, [](bool on) { APPLICATION->settings()->set("ShowConsole", on); });
    auto* closeAfter = new Sagiri::SwitchBox(tr("Cerrar SagiriPrism al abrir el juego"), ja);
    closeAfter->setChecked(settings->get("CloseAfterLaunch").toBool());
    connect(closeAfter, &QCheckBox::toggled, this, [](bool on) { APPLICATION->settings()->set("CloseAfterLaunch", on); });
    jl->addWidget(new QLabel(tr("Memoria minima"), ja), 0, 0);
    jl->addWidget(minMem, 0, 1);
    jl->addWidget(new QLabel(tr("Memoria maxima"), ja), 1, 0);
    jl->addWidget(maxMem, 1, 1);
    jl->addWidget(ramInfo, 2, 1);
    jl->addWidget(new QLabel(tr("Descargas a la vez"), ja), 3, 0);
    jl->addWidget(concBox, 3, 1);
    jl->addWidget(concInfo, 4, 1);
    jl->addWidget(new QLabel(tr("Ruta de Java"), ja), 5, 0);
    jl->addWidget(javaPath, 5, 1);
    jl->addWidget(new QLabel(tr("Argumentos de Java"), ja), 6, 0);
    jl->addWidget(jvm, 6, 1);
    jl->addWidget(console, 7, 0, 1, 2);
    jl->addWidget(closeAfter, 8, 0, 1, 2);
    jl->addWidget(new QLabel(tr("Clave de CurseForge"), ja), 9, 0);
    jl->addWidget(cfKey, 9, 1);
    auto* startBox = new QComboBox(ja);
    startBox->addItem(tr("Biblioteca (inicio)"), 0);
    startBox->addItem(tr("Descubrir contenido"), 1);
    startBox->addItem(tr("Selector de skin"), 2);
    startBox->addItem(tr("Capturas"), 9);
    startBox->addItem(tr("Noticias"), 3);
    startBox->setCurrentIndex(qMax(0, startBox->findData(Sagiri::Config::get().value("start_page", 0).toInt())));
    connect(startBox, &QComboBox::activated, this, [startBox]() { Sagiri::Config::get().setValueQuiet("start_page", startBox->currentData().toInt()); });
    auto* minPlay = new Sagiri::SwitchBox(tr("Minimizar el launcher al iniciar Minecraft"), ja);
    minPlay->setChecked(Sagiri::Config::get().value("minimize_on_play", false).toBool());
    connect(minPlay, &QCheckBox::toggled, this, [](bool on) { Sagiri::Config::get().setValueQuiet("minimize_on_play", on); });
    auto* refocus = new Sagiri::SwitchBox(tr("Volver a mostrar el launcher al cerrar el juego"), ja);
    refocus->setChecked(Sagiri::Config::get().value("refocus_on_exit", false).toBool());
    connect(refocus, &QCheckBox::toggled, this, [](bool on) { Sagiri::Config::get().setValueQuiet("refocus_on_exit", on); });
    jl->addWidget(new QLabel(tr("Pagina de inicio"), ja), 10, 0);
    jl->addWidget(startBox, 10, 1);
    jl->addWidget(minPlay, 11, 0, 1, 2);
    jl->addWidget(refocus, 12, 0, 1, 2);
    jl->addWidget(Sagiri::makeButton(ja, tr("Ajustes de Java, memoria, ventana y comandos..."), false, [this]() { openInstanceSettings(QString()); }, "gear"), 13, 0, 1, 2);
    jl->setColumnStretch(1, 1);
    addSection(ja, tr("Java y juego"), "gear");

    // ---- Acerca de
    auto* ab = new QWidget();
    auto* abl = new QVBoxLayout(ab);
    abl->setAlignment(Qt::AlignTop);
    abl->addWidget(new QLabel(tr("<h3>SagiriPrism</h3><p>Hecho sobre Prism Launcher (GPL-3.0). Uso personal.</p>")));
    auto* verLabel = new QLabel(tr("<b>Version de SagiriPrism:</b> Actualizacion 11<br><span style='color:#9aa7c7'>Compilado el %1 a las %2</span>")
                                    .arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)),
                                ab);
    verLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    abl->addWidget(verLabel);
    auto* dcOn = new Sagiri::SwitchBox(tr("Mostrar SagiriPrism en Discord (Rich Presence)"), ab);
    dcOn->setChecked(Sagiri::Config::get().value("discord_on", true).toBool());
    auto* dcId = new QLineEdit(Sagiri::Config::get().value("discord_app_id", "1582271266767900694").toString(), ab);
    dcId->setPlaceholderText(tr("ID de aplicacion de Discord"));
    auto* dcInfo = new QLabel(tr("Crea una aplicacion gratis en discord.com/developers, ponle el nombre SagiriPrism (asi aparece en tu perfil) y pega aqui su Application ID. "
                                 "Para el icono, sube una imagen llamada logo en Rich Presence > Art Assets. Discord tiene que estar abierto."),
                              ab);
    dcInfo->setWordWrap(true);
    dcInfo->setStyleSheet("color:#9aa7c7;");
    connect(dcOn, &QCheckBox::toggled, this, [this](bool on) {
        Sagiri::Config::get().setValueQuiet("discord_on", on);
        if (m_discord)
            m_discord->setEnabled(on);
    });
    connect(dcId, &QLineEdit::editingFinished, this, [this, dcId]() {
        const QString id = dcId->text().trimmed();
        Sagiri::Config::get().setValueQuiet("discord_app_id", id);
        if (m_discord)
            m_discord->setApplicationId(id.isEmpty() ? QString("1582271266767900694") : id);
    });
    abl->addWidget(dcOn);
    abl->addWidget(dcId);
    abl->addWidget(dcInfo);
    auto* dcStatus = new QLabel(ab);
    dcStatus->setStyleSheet("color:#9aa7c7;");
    abl->addWidget(dcStatus);
    auto* dcTimer = new QTimer(dcStatus);
    dcTimer->setInterval(1000);
    connect(dcTimer, &QTimer::timeout, dcStatus, [this, dcStatus]() {
        dcStatus->setText(tr("Estado de Discord: %1").arg(m_discord ? m_discord->statusText() : tr("no disponible")));
    });
    dcTimer->start();
    abl->addWidget(action(ab, tr("Crear acceso directo en el escritorio"), false, [this]() {
        toast(Sagiri::createDesktopShortcut() ? tr("Acceso directo creado en el escritorio.") : tr("No se pudo crear el acceso directo."));
    }, "plus"));
    abl->addWidget(action(ab, tr("Crear acceso directo en el menu Inicio"), false, [this]() {
        toast(Sagiri::createStartMenuShortcut() ? tr("Acceso directo creado en el menu Inicio.") : tr("No se pudo crear el acceso directo."));
    }, "plus"));
    abl->addWidget(action(ab, tr("Ajustes avanzados de Prism (ventana clasica)"), false, [this]() { QMetaObject::invokeMethod(m_classic, "on_actionSettings_triggered"); }));
    addSection(ab, tr("Acerca de"), "news");

    auto* bodyRow = new QHBoxLayout();
    bodyRow->setSpacing(16);
    bodyRow->addWidget(nav);
    bodyRow->addWidget(stack, 1);
    v->addLayout(bodyRow, 1);
    connect(nav, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    nav->setCurrentRow(0);
    return w;
}

// ============================================================ BloqueWindow (estilo Modrinth)
BloqueWindow::BloqueWindow(MainWindow* classicWindow) : m_classic(classicWindow)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName("bloque");
    setAcceptDrops(true);  // se pueden soltar archivos .jar, .zip y .mrpack
    m_discord = new Sagiri::DiscordPresence(this);
    {
        const QString savedId = Sagiri::Config::get().value("discord_app_id").toString();
        m_discord->setApplicationId(savedId.isEmpty() ? QString("1582271266767900694") : savedId);
    }
    m_discord->setEnabled(Sagiri::Config::get().value("discord_on", true).toBool());
    QGuiApplication::setApplicationDisplayName("SagiriPrism");
    setWindowTitle("SagiriPrism");
    setWindowIcon(Sagiri::appIcon());
    qApp->setWindowIcon(Sagiri::appIcon());
    resize(1320, 820);

    auto* root = new Backdrop(this);
    root->setObjectName("root");
    setCentralWidget(root);
    auto* rv = new QVBoxLayout(root);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(0);

    // ---- barra superior: logo, atras/adelante, ruta de la pagina y estado
    auto* top = new QWidget(root);
    top->setObjectName("topbar");
    top->setAttribute(Qt::WA_StyledBackground, true);
    top->setFixedHeight(48);
    auto* th = new QHBoxLayout(top);
    th->setContentsMargins(14, 0, 14, 0);
    th->setSpacing(10);
    auto* logoIcon = new QLabel(top);
    logoIcon->setPixmap(Sagiri::appIcon().pixmap(26, 26));
    m_logo = new QLabel("SagiriPrism", top);
    m_logo->setStyleSheet("font-size:18px;font-weight:800;padding:0;");
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    m_logo->setToolTip(tr("SagiriPrism - Actualizacion 11 (compilado %1 %2)").arg(QString::fromLatin1(__DATE__), QString::fromLatin1(__TIME__)));
    th->addWidget(logoIcon);
    th->addWidget(m_logo);
    th->addSpacing(8);
    m_backBtn = new QPushButton(top);
    m_backBtn->setIcon(Sagiri::icon("chevl", Qt::white, 18));
    m_backBtn->setFixedSize(32, 32);
    m_backBtn->setStyleSheet("padding:0;border-radius:16px;");
    m_backBtn->setCursor(Qt::PointingHandCursor);
    connect(m_backBtn, &QPushButton::clicked, this, [this]() { goBack(); });
    m_fwdBtn = new QPushButton(top);
    m_fwdBtn->setIcon(Sagiri::icon("chevr", Qt::white, 18));
    m_fwdBtn->setFixedSize(32, 32);
    m_fwdBtn->setStyleSheet("padding:0;border-radius:16px;");
    m_fwdBtn->setCursor(Qt::PointingHandCursor);
    connect(m_fwdBtn, &QPushButton::clicked, this, [this]() { goForward(); });
    th->addWidget(m_backBtn);
    th->addWidget(m_fwdBtn);
    m_crumbIcon = new QLabel(top);
    m_crumbText = new QLabel(top);
    m_crumbText->setStyleSheet("font-weight:700;");
    th->addWidget(m_crumbIcon);
    th->addWidget(m_crumbText);
    th->addStretch(1);
    m_dlBtn = new QPushButton(top);
    m_dlBtn->setIcon(Sagiri::icon("download", Qt::white, 18));
    m_dlBtn->setFixedHeight(32);
    m_dlBtn->setMinimumWidth(36);
    m_dlBtn->setToolTip(tr("Descargas"));
    m_dlBtn->setStyleSheet("padding:0 10px;border-radius:16px;");
    m_dlBtn->setCursor(Qt::PointingHandCursor);
    connect(m_dlBtn, &QPushButton::clicked, this, [this]() { go(PageDownloads); });
    th->addWidget(m_dlBtn);
    m_status = new Sagiri::GlassLabel(top);
    m_status->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:14px;padding:6px 14px;");
    m_stopBtn = Sagiri::makeButton(top, tr("Detener"), false, [this]() { stopRunning(); }, "stop");
    m_stopBtn->setToolTip(tr("Cierra el juego que esta en ejecucion"));
    m_stopBtn->hide();
    th->addWidget(m_stopBtn);
    th->addWidget(m_status);
    rv->addWidget(top);

    auto* body = new QHBoxLayout();
    body->setSpacing(0);
    rv->addLayout(body, 1);

    // ---- barra lateral de iconos
    auto* rail = new QWidget(root);
    rail->setObjectName("side");
    rail->setAttribute(Qt::WA_StyledBackground, true);
    rail->setFixedWidth(68);
    auto* rl = new QVBoxLayout(rail);
    rl->setContentsMargins(14, 12, 14, 12);
    rl->setSpacing(8);
    m_rail = new QButtonGroup(this);
    m_rail->setExclusive(false);
    auto railBtn = [this, rail](const char* iconName, const QString& tip, int id) {
        auto* b = new Sagiri::RailButton(rail);
        b->setProperty("rail", true);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(tip);
        b->setIcon(Sagiri::icon(iconName, Qt::white, 22));
        b->setIconSize(QSize(22, 22));
        m_rail->addButton(b, id);
        connect(b, &QPushButton::clicked, this, [this, id]() { go(id); });
        return b;
    };
    rl->addWidget(railBtn("play", tr("Inicio"), PageLibrary));
    rl->addWidget(railBtn("store", tr("Descubrir contenido"), PageDiscover));
    rl->addWidget(railBtn("shirt", tr("Skins"), PageSkins));
    rl->addWidget(railBtn("camera", tr("Capturas"), PageShots));
    rl->addWidget(railBtn("news", tr("Noticias"), PageVideos));
    auto* sep = new QFrame(rail);
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("color:rgba(255,255,255,0.12);");
    rl->addWidget(sep);
    m_railInst = new QVBoxLayout();
    m_railInst->setSpacing(8);
    rl->addLayout(m_railInst);
    auto* plus = new QPushButton(rail);
    plus->setProperty("rail", true);
    plus->setCursor(Qt::PointingHandCursor);
    plus->setToolTip(tr("Crear instancia"));
    plus->setIcon(Sagiri::icon("plus", Qt::white, 22));
    plus->setIconSize(QSize(22, 22));
    connect(plus, &QPushButton::clicked, this, [this]() { createInstance(); });
    rl->addWidget(plus);
    rl->addStretch(1);
    auto* settingsBtn = new Sagiri::SettingsButton(rail);
    settingsBtn->setCheckable(true);
    settingsBtn->setFixedSize(40, 40);
    settingsBtn->setToolTip(tr("Configuracion"));
    m_rail->addButton(settingsBtn, PageSettings);
    connect(settingsBtn, &QPushButton::clicked, this, [this]() { go(PageSettings); });
    rl->addWidget(settingsBtn);
    m_avatarBtn = new Sagiri::RoundAvatarButton(rail);
    m_avatarBtn->setFixedSize(40, 40);
    m_avatarBtn->setIconSize(QSize(34, 34));
    connect(m_avatarBtn, &QPushButton::clicked, this, [this]() { showProfileMenu(); });
    rl->addWidget(m_avatarBtn);
    body->addWidget(rail);

    // ---- paginas
    auto* host = new QWidget(root);
    auto* hv = new QVBoxLayout(host);
    hv->setContentsMargins(26, 20, 26, 20);
    m_pages = new QStackedWidget(host);
    hv->addWidget(m_pages);
    body->addWidget(host, 1);
    m_pages->addWidget(makeLibrary());   // 0
    m_pages->addWidget(makeDiscover());  // 1
    m_skins = new SkinsPage();
    m_pages->addWidget(m_skins);         // 2
    m_pages->addWidget(makeVideos());    // 3
    m_pages->addWidget(makeAccount());   // 4
    m_pages->addWidget(makeSettings());  // 5
    m_instPage = new InstancePage();
    m_pages->addWidget(m_instPage);      // 6
    m_pages->addWidget(new DownloadsPage());  // 7
    m_others = new OtherLaunchersPage();
    m_pages->addWidget(m_others);  // 8
    m_shots = new SagiriShotsPage();
    m_pages->addWidget(m_shots);  // 9
    connect(m_shots, &SagiriShotsPage::toast, this, [this](const QString& t) { toast(t); });
    m_bedrock = new BedrockPage();
    m_pages->addWidget(m_bedrock);  // 10
    connect(m_bedrock, &BedrockPage::toast, this, [this](const QString& t) { toast(t); });
    m_bedrock->setLaunchHandler([this]() {
        for (const QVariantMap& m : m_games) {
            if (m.value("id").toString() != "bedrock")
                continue;
            Sagiri::MinecraftGame g;
            g.id = "bedrock";
            g.name = m.value("name").toString();
            g.launch = m.value("launch").toString();
            Sagiri::launchMinecraftGame(g);
            toast(tr("Abriendo Minecraft Bedrock..."));
        }
    });
    connect(m_others, &OtherLaunchersPage::toast, this, [this](const QString& t) { toast(t); });
    connect(m_others, &OtherLaunchersPage::changed, this, [this]() {
        refresh();
        QTimer::singleShot(600, this, [this]() { checkOthers(); });
    });
    QTimer::singleShot(1500, this, [this]() { checkOthers(); });  // busca instancias de otros launchers al iniciar
    QTimer::singleShot(1200, this, [this]() { detectGames(); });  // Minecraft Bedrock y Dungeons
    QTimer::singleShot(2600, this, [this]() { applyModpackIcons(); });  // icono de los modpacks de Modrinth ya instalados
    QTimer::singleShot(700, this, [this]() { showSetupIfNeeded(); });  // bienvenida con accesos directos (solo la primera vez)
    if (!Sagiri::Config::get().value("dl_tuned", false).toBool()) {  // descargas mas rapidas: 16 archivos a la vez en lugar de 6
        if (APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt() < 16)
            APPLICATION->settings()->set("NumberOfConcurrentDownloads", 16);
        Sagiri::Config::get().setValue("dl_tuned", true);
    }

    connect(m_instPage, &InstancePage::backRequested, this, [this]() { go(PageLibrary); });
    connect(m_instPage, &InstancePage::playRequested, this, [this](const QString& id) { launch(id); });
    connect(m_instPage, &InstancePage::exploreRequested, this, [this](const QString& id) {
        m_dInstId = id;
        if (auto* inst = APPLICATION->instances()->getInstanceById(id)) {
            m_dTargetLabel->setText(tr("Anadiendo contenido a: <b>%1</b>").arg(inst->name().toHtmlEscaped()));
            m_dTargetRow->show();
        }
        go(PageDiscover);
        loadDiscover(true);
    });
    connect(m_instPage, &InstancePage::advancedRequested, this, [this](const QString& id) {
        if (auto* inst = APPLICATION->instances()->getInstanceById(id))
            APPLICATION->showInstanceWindow(inst);
    });
    connect(m_instPage, &InstancePage::iconRequested, this, [this](const QString& id) { changeIcon(id); });
    connect(m_instPage, &InstancePage::deleteRequested, this, [this](const QString& id) { deleteInstance(id); });
    connect(m_instPage, &InstancePage::renameRequested, this, [this](const QString& id) { renameInstance(id); });
    connect(m_instPage, &InstancePage::duplicateRequested, this, [this](const QString& id) { duplicateInstance(id); });
    connect(m_instPage, &InstancePage::repairRequested, this, [this](const QString& id) { repairInstance(id); });
    connect(m_instPage, &InstancePage::worldsRequested, this, [this](const QString& id) { openWorlds(id); });
    connect(m_instPage, &InstancePage::logsRequested, this, [this](const QString& id) { openLogs(id); });
    connect(m_instPage, &InstancePage::settingsRequested, this, [this](const QString& id) { openInstanceSettings(id); });
    connect(m_instPage, &InstancePage::exportRequested, this, [this](const QString& id) { exportMrpack(id); });
    connect(m_instPage, &InstancePage::serversRequested, this, [this](const QString& id) { openServers(id); });
    connect(m_instPage, &InstancePage::depsRequested, this, [this](const QString& id) { checkDependencies(id); });
    connect(m_instPage, &InstancePage::versionsRequested, this, [this](const QString& id, const QString& path) { changeVersion(id, path); });
    connect(m_instPage, &InstancePage::toast, this, [this](const QString& t) { toast(t); });
    connect(m_skins, &SkinsPage::toast, this, [this](const QString& t) { toast(t); });
    connect(APPLICATION->instances(), &InstanceList::instancesChanged, this, [this]() { refresh(); });
    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, [this]() { updateAccount(); });
    connect(APPLICATION->accounts(), &AccountList::listChanged, this, [this]() { updateAccount(); });
    connect(&Sagiri::Config::get(), &Sagiri::Config::changed, this, [this]() { applyTheme(); });
    connect(&Sagiri::Downloads::get(), &Sagiri::Downloads::changed, this, [this]() { updateDownloadsButton(); });
    connect(&Sagiri::Downloads::get(), &Sagiri::Downloads::finishedItem, this, [this](const QString& title, bool ok, const QString& msg) {
        toast(ok ? tr("%1: listo").arg(title) : tr("No se pudo: %1 (%2)").arg(title, msg));
        m_installed.clear();  // lo instalado cambio: se vuelve a revisar
        if (m_pages->currentIndex() == PageDiscover && !m_dInstId.isEmpty())
            QTimer::singleShot(700, this, [this]() { loadInstalled(m_dInstId, [this]() { applyInstalledMarks(); }); });
        refresh();
    });

    m_statusTimer.setInterval(2000);
    connect(&m_statusTimer, &QTimer::timeout, this, [this]() { updateStatus(); });
    m_statusTimer.start();
    m_resizeTimer.setSingleShot(true);
    m_resizeTimer.setInterval(150);
    connect(&m_resizeTimer, &QTimer::timeout, this, [this]() {
        if (m_pages->currentIndex() == PageLibrary)
            rebuildLibrary();
    });
    qApp->installEventFilter(this);

    m_hist.append(QPair<int, QString>(PageLibrary, QString()));
    m_histPos = 0;
    applyTheme();
    refresh();
    updateAccount();
    go(Sagiri::Config::get().value("start_page", 0).toInt(), false);  // pagina de inicio elegida
}

void BloqueWindow::resizeEvent(QResizeEvent* e)
{
    QMainWindow::resizeEvent(e);
    m_resizeTimer.start();
}

// ------------------------------------------------------------- navegacion
void BloqueWindow::go(int page, bool record)
{
    if (page < 0 || page >= m_pages->count())
        return;
    if (record) {
        const QPair<int, QString> entry(page, page == PageInstance ? m_curInst : QString());
        if (m_histPos < 0 || m_hist.value(m_histPos) != entry) {
            m_hist = m_hist.mid(0, m_histPos + 1);
            m_hist.append(entry);
            m_histPos = int(m_hist.size()) - 1;
        }
    }
    const bool changed = page != m_pages->currentIndex();
    m_pages->setCurrentIndex(page);
    for (auto* b : m_rail->buttons())
        b->setChecked(m_rail->id(b) == page);
    updateCrumb();
    updateNavButtons();
    if (changed) {
        if (auto* w = m_pages->currentWidget()) {
            auto* eff = new QGraphicsOpacityEffect(w);
            w->setGraphicsEffect(eff);
            auto* a = new QPropertyAnimation(eff, "opacity", w);
            a->setDuration(220);
            a->setStartValue(0.0);
            a->setEndValue(1.0);
            connect(a, &QPropertyAnimation::finished, w, [w]() { w->setGraphicsEffect(nullptr); });
            a->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    if (page == PageSkins)
        m_skins->reload();
    if (page == PageVideos)
        loadFeed(2);
    if (page == PageLibrary)
        rebuildLibrary();
    if (page == PageOthers)
        m_others->rescan();
    if (page == PageShots)
        m_shots->reload();
    if (page == PageBedrock)
        m_bedrock->reload();
    rebuildRail();  // marca la instancia abierta
}

void BloqueWindow::restoreEntry(const QPair<int, QString>& e)
{
    if (e.first == PageInstance && !e.second.isEmpty()) {
        m_curInst = e.second;
        m_instPage->setInstance(e.second);
    }
    go(e.first, false);
}

void BloqueWindow::goBack()
{
    if (m_histPos <= 0)
        return;
    --m_histPos;
    restoreEntry(m_hist.at(m_histPos));
}

void BloqueWindow::goForward()
{
    if (m_histPos + 1 >= m_hist.size())
        return;
    ++m_histPos;
    restoreEntry(m_hist.at(m_histPos));
}

void BloqueWindow::updateNavButtons()
{
    m_backBtn->setEnabled(m_histPos > 0);
    m_fwdBtn->setEnabled(m_histPos + 1 < m_hist.size());
}

void BloqueWindow::updateCrumb()
{
    static const char* names[11] = { "Inicio", "Descubrir contenido", "Selector de skin", "Noticias", "Cuenta", "Configuracion", "", "Descargas", "Otros launchers", "Capturas", "Minecraft Bedrock" };
    static const char* icons[11] = { "play", "store", "shirt", "news", "user", "gear", "box", "download", "box", "camera", "box" };
    const int p = qBound(0, m_pages->currentIndex(), 10);
    QString text = tr(names[p]);
    if (p == PageInstance) {
        if (auto* inst = APPLICATION->instances()->getInstanceById(m_curInst))
            text = inst->name();
    }
    m_crumbText->setText(text);
    m_crumbIcon->setPixmap(Sagiri::icon(icons[p], Qt::white, 18).pixmap(18, 18));
    setWindowTitle(text);
}

void BloqueWindow::renameInstance(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Renombrar instancia"), tr("Nuevo nombre:"), QLineEdit::Normal, inst->name(), &ok).trimmed();
    if (!ok || name.isEmpty() || name == inst->name())
        return;
    inst->setName(name);
    refresh();
    if (m_curInst == id)
        m_instPage->setInstance(id);
    toast(tr("Instancia renombrada a \"%1\".").arg(name));
}

void BloqueWindow::showSetupIfNeeded()
{
    auto& cfg = Sagiri::Config::get();
    if (cfg.value("setup_done", false).toBool())
        return;
    cfg.setValue("setup_done", true);  // solo se muestra una vez; si algo falla, no vuelve a molestar
    SetupDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    QStringList done, failed;
    if (dlg.wantsDesktop())
        (Sagiri::createDesktopShortcut() ? done : failed) << tr("escritorio");
    if (dlg.wantsStartMenu())
        (Sagiri::createStartMenuShortcut() ? done : failed) << tr("menu Inicio");
    if (!done.isEmpty())
        toast(tr("Acceso directo creado: %1.").arg(done.join(", ")));
    if (!failed.isEmpty())
        toast(tr("No se pudo crear el acceso directo: %1.").arg(failed.join(", ")));
    refresh();
}

void BloqueWindow::checkOthers()
{
    if (!m_othersBanner)
        return;
    const Sagiri::ExternalScan sc = Sagiri::scanExternal();
    m_othersPending = sc.pending();
    const int dismissed = Sagiri::Config::get().value("others_dismissed", 0).toInt();
    QStringList src;
    if (!sc.prismDirs.isEmpty())
        src << "Prism Launcher / PolyMC";
    if (!sc.modrinth.isEmpty())
        src << "Modrinth App";
    if (m_othersPending > 0 && m_othersPending > dismissed) {
        m_othersText->setText(tr("Encontre %1 instancias en otros launchers (%2). Puedes usarlas aqui sin copiar archivos.").arg(m_othersPending).arg(src.join(", ")));
        m_othersBanner->show();
    } else {
        m_othersBanner->hide();
    }
}

void BloqueWindow::updateDownloadsButton()
{
    const int n = Sagiri::Downloads::get().runningCount();
    const QColor a = Sagiri::Config::get().theme().accent;
    m_dlBtn->setText(n > 0 ? QString::number(n) : QString());
    m_dlBtn->setStyleSheet(n > 0 ? QString("padding:0 12px;border-radius:16px;background:rgba(%1,%2,%3,0.25);border:1px solid %4;font-weight:700;")
                                       .arg(a.red()).arg(a.green()).arg(a.blue()).arg(a.name())
                                 : QString("padding:0 10px;border-radius:16px;"));
}

void BloqueWindow::updateStatus()
{
    QString running;
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        if (list->at(i)->isRunning()) {
            running = list->at(i)->name();
            break;
        }
    }
    m_status->setText(running.isEmpty() ? tr("No hay instancias en ejecucion") : tr("Jugando: %1").arg(running));
    {  // juegos en ejecucion: boton Detener, punto verde en la biblioteca y comportamiento de la ventana
        QStringList ids;
        auto* il = APPLICATION->instances();
        for (int i = 0; i < il->count(); ++i) {
            if (il->at(i)->isRunning())
                ids << il->at(i)->id();
        }
        const QString runKey = ids.join(",");
        if (m_stopBtn)
            m_stopBtn->setVisible(!ids.isEmpty());
        if (runKey != m_runningKey) {
            const bool wasRunning = !m_runningKey.isEmpty();
            m_runningKey = runKey;
            auto& cfgRun = Sagiri::Config::get();
            if (!ids.isEmpty() && !wasRunning && cfgRun.value("minimize_on_play", false).toBool())
                showMinimized();
            if (ids.isEmpty() && wasRunning && cfgRun.value("refocus_on_exit", false).toBool()) {
                showNormal();
                raise();
                activateWindow();
            }
            if (m_pages && m_pages->currentIndex() == PageLibrary)
                rebuildLibrary();
        }
    }
    if (m_discord)
        m_discord->setActivity(running.isEmpty() ? tr("Usando SagiriPrism") : tr("Jugando: %1").arg(running),
                               running.isEmpty() ? m_crumbText->text() : QString("Minecraft"), !running.isEmpty());
    m_status->setStyleSheet(running.isEmpty() ? "background:rgba(255,255,255,0.07);border-radius:14px;padding:6px 14px;"
                                              : "background:rgba(27,217,106,0.22);border:1px solid rgba(27,217,106,0.7);border-radius:14px;padding:6px 14px;");
}

void BloqueWindow::refresh()
{
    rebuildLibrary();
    rebuildRail();
    updateStatus();
    updateCrumb();
}

void BloqueWindow::openInstance(const QString& id)
{
    if (!APPLICATION->instances()->getInstanceById(id))
        return;
    m_curInst = id;
    m_instPage->setInstance(id);
    go(PageInstance);
}

QString BloqueWindow::pickInstance()
{
    const QList<InstInfo> all = collectInstances();
    if (all.isEmpty()) {
        toast(tr("No hay instancias: crea una primero."));
        return QString();
    }
    Sagiri::CardMenu menu(this);
    for (const auto& x : all) {
        QAction* a = menu.addAction(x.icon, x.name);
        a->setData(x.id);
    }
    QAction* chosen = menu.exec(QCursor::pos());
    return chosen ? chosen->data().toString() : QString();
}

void BloqueWindow::updateAccount()
{
    auto acc = APPLICATION->accounts()->defaultAccount();
    const QString name = acc ? acc->profileName() : tr("Sin cuenta");
    if (m_avatarBtn) {
        m_avatarBtn->setIcon(QIcon(avatar(34)));
        m_avatarBtn->setToolTip(name);
    }
    if (m_accAvatar) {
        m_accAvatar->setPixmap(avatar(72));
        m_accName->setText(QString("<h2>%1</h2>").arg(name.toHtmlEscaped()));
    }
    if (m_accounts) {
        m_accounts->clear();
        auto* list = APPLICATION->accounts();
        for (int i = 0; i < list->count(); ++i) {
            auto a = list->at(i);
            const bool def = (a.get() == acc.get());
            auto* it = new QListWidgetItem(QIcon(a->getFace(40, 40)), a->profileName() + (def ? tr("  (predeterminada)") : QString()), m_accounts);
            it->setData(Qt::UserRole, i);
        }
    }
}

void BloqueWindow::showProfileMenu()
{
    Sagiri::CardMenu menu(this);
    QAction* view = menu.addAction(Sagiri::icon("user", Qt::white, 18), tr("Ver perfil"));
    QAction* add = menu.addAction(Sagiri::icon("plus", Qt::white, 18), tr("Anadir cuenta de Microsoft"));
    auto* sw = new Sagiri::CardMenu(&menu);
    sw->setTitle(tr("Cambiar de cuenta"));
    sw->setIcon(Sagiri::icon("check", Qt::white, 18));
    menu.addMenu(sw);
    auto* accs = APPLICATION->accounts();
    for (int i = 0; i < accs->count(); ++i) {
        QAction* a = sw->addAction(QIcon(accs->at(i)->getFace(28, 28)), accs->at(i)->profileName());
        a->setData(i);
    }
    menu.addSeparator();
    QAction* out = menu.addAction(Sagiri::icon("trash", Qt::white, 18), tr("Quitar esta cuenta"));
    menu.setDanger(out);
    const QPoint where = m_avatarBtn->mapToGlobal(QPoint(m_avatarBtn->width() + 6, m_avatarBtn->height() - menu.sizeHint().height()));
    QAction* chosen = menu.exec(where);
    if (!chosen)
        return;
    if (chosen == view) {
        go(PageAccount);
    } else if (chosen == add) {
        auto account = MSALoginDialog::newAccount(this);
        if (account) {
            accs->addAccount(account);
            if (accs->count() == 1)
                accs->setDefaultAccount(account);
        }
    } else if (chosen == out) {
        auto def = accs->defaultAccount();
        if (!def)
            return;
        for (int i = 0; i < accs->count(); ++i) {
            if (accs->at(i).get() == def.get()) {
                if (QMessageBox::question(this, tr("Quitar cuenta"), tr("Quitar la cuenta \"%1\" de SagiriPrism?").arg(def->profileName())) == QMessageBox::Yes)
                    accs->removeAccount(accs->index(i));
                break;
            }
        }
    } else if (sw->actions().contains(chosen)) {
        accs->setDefaultAccount(accs->at(chosen->data().toInt()));
    }
}

void BloqueWindow::rebuildRail()
{
    clearLayout(m_railInst);
    QList<InstInfo> items = collectInstances();
    std::sort(items.begin(), items.end(), [](const InstInfo& a, const InstInfo& b) { return a.last > b.last; });
    int n = 0;
    for (const auto& x : items) {
        if (n++ >= 5)
            break;
        auto* b = new Sagiri::IconRailButton();
        b->setCheckable(true);
        b->setChecked(m_pages && m_pages->currentIndex() == PageInstance && x.id == m_curInst);
        b->setToolTip(x.name);
        b->setPixmapSource(x.icon.pixmap(256, 256));
        const QString id = x.id;
        connect(b, &QPushButton::clicked, this, [this, id]() { openInstance(id); });
        m_railInst->addWidget(b, 0, Qt::AlignHCenter);
    }
}

// ---------------------------------------------------------------- Biblioteca
QWidget* BloqueWindow::makeLibrary()
{
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(new QLabel(tr("<h1>Biblioteca</h1>")));
    auto* bar = new QHBoxLayout();
    m_libSearch = new QLineEdit(w);
    m_libSearch->setPlaceholderText(tr("Buscar"));
    m_libSearch->addAction(Sagiri::icon("search", Qt::white, 18), QLineEdit::LeadingPosition);
    bar->addWidget(m_libSearch, 1);
    bar->addWidget(action(w, tr("Importar"), false, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, tr("Importar modpack"), QString(), tr("Modpacks (*.mrpack *.zip)"));
        if (!f.isEmpty())
            importModpack(f, QFileInfo(f).completeBaseName());
    }, "download"));
    bar->addWidget(action(w, tr("Otros launchers"), false, [this]() { go(PageOthers); }, "box"));
    bar->addWidget(action(w, tr("Crear instancia"), true, [this]() { createInstance(); }, "plus"));
    v->addLayout(bar);
    m_othersBanner = new Sagiri::GlassFrame(w);
    m_othersBanner->setObjectName("card");
    auto* bh = new QHBoxLayout(m_othersBanner);
    bh->setContentsMargins(16, 10, 16, 10);
    m_othersText = new QLabel(m_othersBanner);
    m_othersText->setWordWrap(true);
    bh->addWidget(m_othersText, 1);
    bh->addWidget(action(m_othersBanner, tr("Ver y vincular"), true, [this]() { go(PageOthers); }, "box"));
    bh->addWidget(action(m_othersBanner, tr("Ahora no"), false, [this]() {
        Sagiri::Config::get().setValue("others_dismissed", m_othersPending);
        m_othersBanner->hide();
    }));
    m_othersBanner->hide();
    v->addWidget(m_othersBanner);
    auto* opts = new QHBoxLayout();
    m_libSort = new QComboBox(w);
    m_libSort->addItem(tr("Ultima vez jugado"));
    m_libSort->addItem(tr("Nombre (A-Z)"));
    m_libSort->addItem(tr("Tiempo jugado"));
    m_libGroup = new QComboBox(w);
    m_libGroup->addItem(tr("Sin grupo"));
    m_libGroup->addItem(tr("Por cargador"));
    m_libGroup->addItem(tr("Por version"));
    opts->addWidget(m_libSort);
    opts->addWidget(m_libGroup);
    opts->addStretch(1);
    v->addLayout(opts);
    m_libHost = new QWidget();
    m_libLayout = new QVBoxLayout(m_libHost);
    m_libLayout->setContentsMargins(0, 0, 0, 0);
    m_libLayout->setSpacing(14);
    v->addWidget(wrapScroll(m_libHost), 1);
    connect(m_libSearch, &QLineEdit::textChanged, this, [this]() { rebuildLibrary(); });
    connect(m_libSort, &QComboBox::activated, this, [this]() { rebuildLibrary(); });
    connect(m_libGroup, &QComboBox::activated, this, [this]() { rebuildLibrary(); });
    return w;
}

void BloqueWindow::rebuildLibrary()
{
    if (!m_libLayout)
        return;
    clearLayout(m_libLayout);
    const QList<InstInfo> all = collectInstances();
    const QString filter = m_libSearch->text().trimmed();
    QList<InstInfo> items;
    for (const auto& x : all) {
        if (filter.isEmpty() || x.name.contains(filter, Qt::CaseInsensitive))
            items << x;
    }
    const int sortMode = m_libSort->currentIndex();
    std::sort(items.begin(), items.end(), [sortMode](const InstInfo& a, const InstInfo& b) {
        if (sortMode == 1)
            return a.name.toLower() < b.name.toLower();
        if (sortMode == 2)
            return a.played > b.played;
        return a.last > b.last;
    });
    if (items.isEmpty()) {
        auto* empty = new QLabel(filter.isEmpty() ? tr("Todavia no tienes instancias. Crea una con el boton verde o instala un modpack desde Descubrir.") : tr("Ninguna instancia coincide con la busqueda."));
        empty->setStyleSheet("color:#9aa7c7;");
        m_libLayout->addWidget(empty);
        addGameCards();
        m_libLayout->addStretch(1);
        return;
    }
    const int groupMode = m_libGroup->currentIndex();
    QStringList keys;
    QHash<QString, QList<InstInfo>> groups;
    for (const auto& x : items) {
        QString k;
        if (groupMode == 1)
            k = x.loader.isEmpty() ? tr("Vanilla") : x.loader;
        else if (groupMode == 2)
            k = x.mc.isEmpty() ? tr("Otras") : x.mc;
        if (!groups.contains(k))
            keys << k;
        groups[k].append(x);
    }
    const int cols = qMax(1, (qMax(m_libHost->width(), 900) - 8) / 176);
    for (const QString& k : keys) {
        if (!k.isEmpty())
            m_libLayout->addWidget(new QLabel(QString("<h3>%1</h3>").arg(k.toHtmlEscaped())));
        auto* gw = new QWidget();
        auto* g = new QGridLayout(gw);
        g->setContentsMargins(0, 0, 0, 0);
        g->setSpacing(12);
        g->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        int n = 0;
        for (const auto& x : groups.value(k)) {
            auto* c = new Sagiri::LinkCard(gw);
            c->setObjectName("card");
            c->setProperty("frameAccent", true);  // al pasar el raton el marco es del color del launcher
            c->setProperty("instId", x.id);  // para saber en que instancia se suelta un archivo
            if (auto* runInst = APPLICATION->instances()->getInstanceById(x.id)) {
                if (runInst->isRunning()) {  // punto verde: la instancia esta en ejecucion
                    auto* dot = new QLabel(c);
                    dot->setFixedSize(14, 14);
                    dot->setStyleSheet("background:#22c55e;border-radius:7px;border:2px solid rgba(0,0,0,0.55);");
                    dot->move(164 - 28, 12);
                    dot->show();
                }
            }
            c->setFixedSize(164, 204);
            auto* cv = new QVBoxLayout(c);
            cv->setContentsMargins(10, 10, 10, 10);
            cv->setSpacing(4);
            auto* img = new QLabel(c);
            img->setFixedSize(144, 144);
            img->setPixmap(Sagiri::roundedPixmap(x.icon.pixmap(256, 256), 144, 144, 18));
            cv->addWidget(img);
            const QFontMetrics fm(c->font());
            auto* nm = new QLabel(QString("<b>%1</b>").arg(fm.elidedText(x.name, Qt::ElideRight, 140).toHtmlEscaped()), c);
            cv->addWidget(nm);
            auto* sub = new QLabel((x.loader + " " + x.mc).trimmed(), c);
            sub->setStyleSheet("color:#9aa7c7;");
            cv->addWidget(sub);
            const QString id = x.id;
            connect(c, &Sagiri::LinkCard::clicked, this, [this, id]() { openInstance(id); });
            c->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(c, &QWidget::customContextMenuRequested, this, [this, id, c](const QPoint& pos) {
                Sagiri::CardMenu menu(this);
                QAction* play = menu.addAction(Sagiri::icon("play", Qt::white, 18), tr("Jugar"));
                QAction* rename = menu.addAction(Sagiri::icon("edit", Qt::white, 18), tr("Renombrar"));
                QAction* dup = menu.addAction(Sagiri::icon("plus", Qt::white, 18), tr("Duplicar"));
                QAction* repair = menu.addAction(Sagiri::icon("refresh", Qt::white, 18), tr("Reparar"));
                QAction* worldsAct = menu.addAction(Sagiri::icon("folder", Qt::white, 18), tr("Mundos"));
                QAction* logsAct = menu.addAction(Sagiri::icon("news", Qt::white, 18), tr("Registro del juego"));
                QAction* serversAct = menu.addAction(Sagiri::icon("store", Qt::white, 18), tr("Servidores"));
                QAction* settingsAct = menu.addAction(Sagiri::icon("gear", Qt::white, 18), tr("Ajustes de la instancia"));
                QAction* exportAct = menu.addAction(Sagiri::icon("download", Qt::white, 18), tr("Exportar como modpack (.mrpack)"));
                QMenu* grpMenu = menu.addMenu(tr("Mover a grupo"));
                const QString curGroup = APPLICATION->instances()->getInstanceGroup(id);
                for (const QString& gname : APPLICATION->instances()->getGroups()) {
                    QAction* ga = grpMenu->addAction(gname);
                    ga->setCheckable(true);
                    ga->setChecked(gname == curGroup);
                    ga->setData("grp:" + gname);
                }
                grpMenu->addSeparator();
                grpMenu->addAction(tr("Nuevo grupo..."))->setData("grpnew:");
                grpMenu->addAction(tr("Quitar del grupo"))->setData("grp:");
                QAction* open = menu.addAction(Sagiri::icon("box", Qt::white, 18), tr("Abrir instancia"));
                QAction* folder = menu.addAction(Sagiri::icon("folder", Qt::white, 18), tr("Abrir carpeta"));
                QAction* icon = menu.addAction(Sagiri::icon("image", Qt::white, 18), tr("Cambiar icono"));
                menu.addSeparator();
                QAction* del = menu.addAction(Sagiri::icon("trash", Qt::white, 18), tr("Eliminar"));
                menu.setDanger(del);
                QAction* chosen = menu.exec(c->mapToGlobal(pos));
                if (chosen && chosen->data().toString().startsWith("grpnew:")) {
                    bool okGroup = false;
                    const QString newGroup = QInputDialog::getText(this, tr("Nuevo grupo"), tr("Nombre del grupo:"), QLineEdit::Normal, QString(), &okGroup).trimmed();
                    if (okGroup && !newGroup.isEmpty())
                        moveToGroup(id, newGroup);
                } else if (chosen && chosen->data().toString().startsWith("grp:"))
                    moveToGroup(id, chosen->data().toString().mid(4));
                else if (chosen == play)
                    launch(id);
                else if (chosen == rename)
                    renameInstance(id);
                else if (chosen == dup)
                    duplicateInstance(id);
                else if (chosen == repair)
                    repairInstance(id);
                else if (chosen == worldsAct)
                    openWorlds(id);
                else if (chosen == logsAct)
                    openLogs(id);
                else if (chosen == settingsAct)
                    openInstanceSettings(id);
                else if (chosen == exportAct)
                    exportMrpack(id);
                else if (chosen == open)
                    openInstance(id);
                else if (chosen == folder)
                    openFolder(id);
                else if (chosen == icon)
                    changeIcon(id);
                else if (chosen == del)
                    deleteInstance(id);
            });
            g->addWidget(c, n / cols, n % cols);
            Sagiri::fadeIn(c, qMin(n * 35, 420));
            ++n;
        }
        m_libLayout->addWidget(gw);
    }
    addGameCards();
    addLibraryFilters();
    addHomeSection();
    m_libLayout->addStretch(1);
}

// ------------------------------------------------------------------ Descubrir
QWidget* BloqueWindow::makeDiscover()
{
    auto* w = new QWidget();
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(16);
    auto* main = new QVBoxLayout();
    main->setSpacing(10);

    auto* tabs = new QHBoxLayout();
    auto* grp = new QButtonGroup(w);
    grp->setExclusive(true);
    const struct {
        const char* name;
        const char* type;
    } cats[] = { { "Modpacks", "modpack" }, { "Mods", "mod" }, { "Paquetes de Recursos", "resourcepack" }, { "Shaders", "shader" }, { "Data Packs", "datapack" } };
    int i = 0;
    for (const auto& c : cats) {
        auto* b = new QPushButton(tr(c.name), w);
        b->setCheckable(true);
        b->setProperty("seg", true);
        grp->addButton(b, i++);
        tabs->addWidget(b);
        const QString type = QString::fromLatin1(c.type);
        connect(b, &QPushButton::clicked, this, [this, type]() {
            m_dType = type;
            rebuildCategories();
            loadDiscover(true);
        });
    }
    grp->button(0)->setChecked(true);
    tabs->addStretch(1);
    auto* srcGrp = new QButtonGroup(w);
    srcGrp->setExclusive(true);
    m_srcMr = new QPushButton("Modrinth", w);
    m_srcCf = new QPushButton("CurseForge", w);
    for (auto* sb : { m_srcMr, m_srcCf }) {
        sb->setCheckable(true);
        sb->setProperty("seg", true);
        sb->setCursor(Qt::PointingHandCursor);
        srcGrp->addButton(sb);
        tabs->addWidget(sb);
    }
    m_srcMr->setChecked(true);
    connect(m_srcMr, &QPushButton::clicked, this, [this]() { setSource("modrinth"); });
    connect(m_srcCf, &QPushButton::clicked, this, [this]() { setSource("curseforge"); });
    main->addLayout(tabs);

    m_dTargetRow = new QWidget(w);
    auto* tr2 = new QHBoxLayout(m_dTargetRow);
    tr2->setContentsMargins(0, 0, 0, 0);
    m_dTargetLabel = new QLabel(m_dTargetRow);
    tr2->addWidget(m_dTargetLabel);
    tr2->addWidget(action(m_dTargetRow, tr("Quitar"), false, [this]() {
        m_dInstId.clear();
        m_dTargetRow->hide();
        loadDiscover(true);
    }));
    tr2->addStretch(1);
    m_dTargetRow->hide();
    main->addWidget(m_dTargetRow);

    m_dSearch = new QLineEdit(w);
    m_dSearch->setPlaceholderText(tr("Buscar en Modrinth..."));
    m_dSearch->addAction(Sagiri::icon("search", Qt::white, 18), QLineEdit::LeadingPosition);
    main->addWidget(m_dSearch);

    auto* opts = new QHBoxLayout();
    opts->addWidget(new QLabel(tr("Ordenar por:"), w));
    m_dSort = new QComboBox(w);
    m_dSort->addItem(tr("Relevancia"));
    m_dSort->addItem(tr("Descargas"));
    m_dSort->addItem(tr("Seguidores"));
    m_dSort->addItem(tr("Actualizados"));
    m_dSort->addItem(tr("Nuevos"));
    opts->addWidget(m_dSort);
    opts->addWidget(new QLabel(tr("Ver:"), w));
    m_dLimit = new QComboBox(w);
    m_dLimit->addItem("10", 10);
    m_dLimit->addItem("20", 20);
    m_dLimit->addItem("50", 50);
    m_dLimit->setCurrentIndex(1);
    opts->addWidget(m_dLimit);
    opts->addStretch(1);
    m_dPrev = action(w, QString(), false, [this]() {
        if (m_dPage > 0) {
            --m_dPage;
            loadDiscover(false);
        }
    }, "chevl");
    m_dPageLabel = new QLabel(w);
    m_dNext = action(w, QString(), false, [this]() {
        ++m_dPage;
        loadDiscover(false);
    }, "chevr");
    opts->addWidget(m_dPrev);
    opts->addWidget(m_dPageLabel);
    opts->addWidget(m_dNext);
    main->addLayout(opts);

    auto* rowsHost = new QWidget();
    m_dRows = new QVBoxLayout(rowsHost);
    m_dRows->setContentsMargins(0, 0, 0, 0);
    m_dRows->setSpacing(10);
    main->addWidget(wrapScroll(rowsHost), 1);
    h->addLayout(main, 1);

    auto* fp = new QFrame(w);
    fp->setObjectName("panel");
    fp->setFixedWidth(250);
    auto* fv = new QVBoxLayout(fp);
    auto* hideInst = new Sagiri::UiCheckBox(tr("Esconder ya instalados"), fp);
    hideInst->setToolTip(tr("Elige una instancia (Explorar contenido) y se esconde lo que ya tiene instalado"));
    connect(hideInst, &QCheckBox::toggled, this, [this](bool on) {
        m_hideInstalled = on;
        applyInstalledMarks();
    });
    fv->addWidget(hideInst);
    fv->addWidget(new QLabel(tr("<b>Version del juego</b>"), fp));
    m_dVer = new QComboBox(fp);
    m_dVer->addItem(tr("Cualquiera"), QString());
    fv->addWidget(m_dVer);
    fv->addWidget(new QLabel(tr("<b>Cargador</b>"), fp));
    m_dLoader = new QComboBox(fp);
    m_dLoader->addItem(tr("Cualquiera"), QString());
    m_dLoader->addItem("Fabric", "fabric");
    m_dLoader->addItem("Forge", "forge");
    m_dLoader->addItem("NeoForge", "neoforge");
    m_dLoader->addItem("Quilt", "quilt");
    fv->addWidget(m_dLoader);
    m_dCatLabel = new QLabel(tr("<b>Categoria</b>"), fp);
    fv->addWidget(m_dCatLabel);
    auto* catHost = new QWidget(fp);
    m_dCatHost = catHost;
    m_dCats = new QVBoxLayout(catHost);
    m_dCats->setContentsMargins(0, 0, 0, 0);
    fv->addWidget(catHost);
    fv->addStretch(1);
    h->addWidget(fp);

    m_dTimer.setSingleShot(true);
    m_dTimer.setInterval(400);
    connect(&m_dTimer, &QTimer::timeout, this, [this]() { loadDiscover(true); });
    connect(m_dSearch, &QLineEdit::textChanged, this, [this]() { m_dTimer.start(); });
    connect(m_dSort, &QComboBox::activated, this, [this]() { loadDiscover(true); });
    connect(m_dLimit, &QComboBox::activated, this, [this]() { loadDiscover(true); });
    connect(m_dVer, &QComboBox::activated, this, [this]() { loadDiscover(true); });
    connect(m_dLoader, &QComboBox::activated, this, [this]() { loadDiscover(true); });
    rebuildCategories();

    Http::get().json(QUrl("https://meta.prismlauncher.org/v1/net.minecraft/index.json"), this, [this](const QJsonDocument& d) {
        int n = 0;
        for (const auto& vv : d.object().value("versions").toArray()) {
            const QJsonObject v = vv.toObject();
            if (v.value("type").toString() != "release")
                continue;
            m_dVer->addItem(v.value("version").toString(), v.value("version").toString());
            if (++n >= 70)
                break;
        }
    });
    QTimer::singleShot(0, this, [this]() { loadDiscover(true); });
    return w;
}

void BloqueWindow::rebuildCategories()
{
    clearLayout(m_dCats);
    m_dCatBoxes.clear();
    const Cat* cats = kCatModpack;
    int n = int(sizeof(kCatModpack) / sizeof(Cat));
    if (m_dType == "mod") {
        cats = kCatMod;
        n = int(sizeof(kCatMod) / sizeof(Cat));
    } else if (m_dType == "resourcepack") {
        cats = kCatRes;
        n = int(sizeof(kCatRes) / sizeof(Cat));
    } else if (m_dType == "shader") {
        cats = kCatShader;
        n = int(sizeof(kCatShader) / sizeof(Cat));
    }
    for (int i = 0; i < n; ++i) {
        auto* cb = new QPushButton(tr(cats[i].label), m_dCats->parentWidget());
        cb->setCheckable(true);
        cb->setProperty("cat", true);
        cb->setCursor(Qt::PointingHandCursor);
        cb->setProperty("facet", QString::fromLatin1(cats[i].facet));
        connect(cb, &QPushButton::toggled, this, [this]() { m_dTimer.start(); });
        m_dCats->addWidget(cb);
        m_dCatBoxes.append(cb);
    }
    m_dLoader->setEnabled(m_dType == "mod" || m_dType == "modpack");
}

void BloqueWindow::loadDiscover(bool reset)
{
    if (reset)
        m_dPage = 0;
    const int token = ++m_dToken;
    if (!m_dInstId.isEmpty() && !m_installed.contains(m_dInstId))  // para marcar lo que ya esta instalado en la instancia elegida
        loadInstalled(m_dInstId, [this]() { applyInstalledMarks(); });
    if (m_dSource == "curseforge") {
        loadCurseForge(token);
        return;
    }
    QJsonArray facets;
    auto group = [&facets](const QString& f) {
        QJsonArray g;
        g.append(f);
        facets.append(g);
    };
    if (m_dType == "datapack") {  // los data packs de Modrinth son proyectos de tipo mod con la categoria datapack
        group("project_type:mod");
        group("categories:datapack");
    } else {
        group("project_type:" + m_dType);
    }
    const QString ver = m_dVer->currentData().toString();
    if (!ver.isEmpty())
        group("versions:" + ver);
    const QString loader = m_dLoader->currentData().toString();
    if (!loader.isEmpty() && (m_dType == "mod" || m_dType == "modpack"))
        group("categories:" + loader);
    for (auto* cb : m_dCatBoxes) {
        if (cb->isChecked())
            group("categories:" + cb->property("facet").toString());
    }
    static const char* kIndex[5] = { "relevance", "downloads", "follows", "updated", "newest" };
    const int limit = m_dLimit->currentData().toInt();
    QUrl url("https://api.modrinth.com/v2/search");
    QUrlQuery q;
    q.addQueryItem("query", m_dSearch->text().trimmed());
    q.addQueryItem("facets", QString::fromUtf8(QJsonDocument(facets).toJson(QJsonDocument::Compact)));
    q.addQueryItem("index", QString::fromLatin1(kIndex[qBound(0, m_dSort->currentIndex(), 4)]));
    q.addQueryItem("limit", QString::number(limit));
    q.addQueryItem("offset", QString::number(m_dPage * limit));
    url.setQuery(q);
    Http::get().json(url, this, [this, token, limit](const QJsonDocument& d) {
        if (token != m_dToken)
            return;
        const QJsonObject obj = d.object();
        const QJsonArray hits = obj.value("hits").toArray();
        m_dTotal = obj.value("total_hits").toInt();
        while (QLayoutItem* it = m_dRows->takeAt(0)) {
            delete it->widget();
            delete it;
        }
        QWidget* host = m_dRows->parentWidget();
        if (hits.isEmpty())
            m_dRows->addWidget(new QLabel(tr("No hay resultados (o no hay internet)."), host));
        int shownRows = 0;
        for (const auto& hv : hits) {
            const QJsonObject h = hv.toObject();
            const QString id = h.value("project_id").toString(), name = h.value("title").toString(), type = m_dType;
            const QString iconUrl = h.value("icon_url").toString();
            QString btn = tr("Instalar");
            if (type != "modpack")
                btn = m_dInstId.isEmpty() ? tr("Anadir a una instancia") : tr("Anadir a la instancia");
            auto* rowW = discoverRow(host, h, btn, [this, id, name, type, iconUrl]() {
                if (type == "modpack") {
                    installModpack(id, name, iconUrl);
                    return;
                }
                QString inst = m_dInstId;
                if (inst.isEmpty())
                    inst = pickInstance();
                if (inst.isEmpty())
                    return;
                checkThenInstall(inst, "mr:" + id, [this, id, type, inst, name]() {
                    if (type == "datapack")
                        installDatapack(id, inst, name);
                    else
                        installProject(id, type, inst, name);
                });
            });
            markInstalledRow(rowW, (m_dSource == "curseforge" ? QString("cf:") : QString("mr:")) + id, type, id);
            Sagiri::fadeIn(rowW, qMin(shownRows++ * 30, 360));
            m_dRows->addWidget(rowW);
        }
        m_dRows->addStretch(1);
        const int pages = qMax(1, (m_dTotal + limit - 1) / limit);
        m_dPageLabel->setText(tr("Pagina %1 de %2").arg(m_dPage + 1).arg(pages));
        m_dPrev->setEnabled(m_dPage > 0);
        m_dNext->setEnabled(m_dPage + 1 < pages);
    });
}

// ------------------------------------------------------------------ Modpacks
void BloqueWindow::importModpack(const QString& path, const QString& name, int hubId, const QString& iconKey)
{
    QString instDir = APPLICATION->settings()->get("InstanceDir").toString();
    if (QDir::isRelativePath(instDir))
        instDir = QDir(APPLICATION->dataRoot()).absoluteFilePath(instDir);
    auto* task = new InstanceImportTask(QUrl::fromLocalFile(path), true, this, QMap<QString, QString>());
    task->setName(name);
    task->setGroup(APPLICATION->settings()->get("LastUsedGroupForNewInstance").toString());
    task->setIcon(iconKey.isEmpty() ? QString("default") : iconKey);  // el icono del modpack
    task->setTargetDir(instDir);
    Task* t = APPLICATION->instances()->wrapInstanceTask(task);
    t->setParent(this);
    auto& hub = Sagiri::Downloads::get();
    const int id = hubId > 0 ? hubId : hub.begin(tr("Instalando %1").arg(name), tr("Preparando..."), {});
    QPointer<Task> guard(t);
    hub.setCancel(id, [guard]() {
        if (guard)
            guard->abort();
    });
    connect(t, &Task::progress, this, [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b); });
    connect(t, &Task::status, this, [id](const QString& s) { Sagiri::Downloads::get().update(id, -1, -1, s); });
    connect(t, &Task::succeeded, this, [this, id, t]() {
        Sagiri::Downloads::get().finish(id, true, t->warnings().isEmpty() ? tr("Instalado") : tr("Instalado (con avisos)"));
        refresh();
    });
    connect(t, &Task::failed, this, [id](const QString& reason) { Sagiri::Downloads::get().finish(id, false, reason); });
    connect(t, &Task::aborted, this, [id]() { Sagiri::Downloads::get().finish(id, false, QObject::tr("Cancelado")); });
    connect(t, &Task::finished, t, &QObject::deleteLater);
    t->start();
}

void BloqueWindow::installModpack(const QString& projectId, const QString& name, const QString& iconUrl)
{
    auto& hub = Sagiri::Downloads::get();
    auto iconKey = std::make_shared<QString>();
    fetchPackIcon(iconUrl, "modrinth-" + projectId, [iconKey](const QString& k) { *iconKey = k; });
    const int id = hub.begin(tr("Instalando %1").arg(name), tr("Buscando la ultima version..."), {});
    go(PageDownloads);
    Http::get().json(QUrl("https://api.modrinth.com/v2/project/" + projectId + "/version"), this, [this, name, id, iconKey](const QJsonDocument& d) {
        const QJsonArray versions = d.array();
        if (versions.isEmpty()) {
            Sagiri::Downloads::get().finish(id, false, tr("No pude obtener las versiones del modpack."));
            return;
        }
        QJsonObject file;
        for (const auto& fv : versions.first().toObject().value("files").toArray()) {
            const QJsonObject f = fv.toObject();
            if (f.value("filename").toString().endsWith(".mrpack") || f.value("primary").toBool()) {
                file = f;
                break;
            }
        }
        if (file.isEmpty()) {
            Sagiri::Downloads::get().finish(id, false, tr("No encontre el archivo del modpack."));
            return;
        }
        const QString fname = file.value("filename").toString();
        Http::get().download(
            QUrl(file.value("url").toString()), this,
            [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b, QObject::tr("Descargando el modpack...")); },
            [this, fname, name, id, iconKey](const QByteArray& b) {
                if (b.isEmpty()) {
                    Sagiri::Downloads::get().finish(id, false, tr("No pude descargar el modpack."));
                    return;
                }
                const QString path = QDir::temp().filePath("sagiri-" + fname);
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly)) {
                    Sagiri::Downloads::get().finish(id, false, tr("No pude guardar el modpack descargado."));
                    return;
                }
                f.write(b);
                f.close();
                Sagiri::Downloads::get().update(id, 0, 0, QObject::tr("Instalando (descargando Minecraft y los mods)..."));
                importModpack(path, name, id, *iconKey);
            });
    });
}

// ------------------------------------------------------------------ iconos de modpacks
// Descarga el icono de un modpack, lo guarda como icono de Prism y devuelve su clave (vacia si no se pudo).
void BloqueWindow::fetchPackIcon(const QString& url, const QString& key, const std::function<void(const QString&)>& done)
{
    if (url.isEmpty()) {
        done(QString());
        return;
    }
    Http::get().bytes(QUrl(url), this, [key, done](const QByteArray& bytes) {
        QImage img;
        if (bytes.isEmpty() || !img.loadFromData(bytes)) {
            done(QString());
            return;
        }
        QTemporaryDir tmp;
        const QString f = tmp.filePath(key + ".png");
        if (!tmp.isValid() || !img.save(f, "PNG")) {
            done(QString());
            return;
        }
        APPLICATION->icons()->installIcon(f, key + ".png");
        done(key);
    });
}

// Pone el icono del modpack a las instancias de Modrinth que siguen con el icono por defecto (una sola vez por instancia).
void BloqueWindow::applyModpackIcons()
{
    auto& cfg = Sagiri::Config::get();
    QStringList tried = cfg.value("icon_tried").toStringList();
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        auto* inst = list->at(i);
        if (!inst->isManagedPack() || inst->getManagedPackType() != "modrinth" || inst->iconKey() != "default")
            continue;
        const QString iid = inst->id();
        const QString pid = inst->getManagedPackID();
        if (pid.isEmpty() || tried.contains(iid))
            continue;
        tried << iid;
        Http::get().json(QUrl("https://api.modrinth.com/v2/project/" + pid), this, [this, iid, pid](const QJsonDocument& d) {
            fetchPackIcon(d.object().value("icon_url").toString(), "modrinth-" + pid, [this, iid](const QString& key) {
                if (key.isEmpty())
                    return;
                if (auto* in = APPLICATION->instances()->getInstanceById(iid))
                    in->setIconKey(key);
                QTimer::singleShot(900, this, [this]() {  // Prism tarda un momento en reconocer el icono nuevo
                    refresh();
                    if (m_pages->currentIndex() == PageInstance)
                        m_instPage->setInstance(m_curInst);
                });
            });
        });
    }
    cfg.setValue("icon_tried", tried);
}

// ------------------------------------------------------------------ CurseForge
namespace {
int cfLoaderType(const QString& loader)
{
    if (loader == "forge")
        return 1;
    if (loader == "fabric")
        return 4;
    if (loader == "quilt")
        return 5;
    if (loader == "neoforge")
        return 6;
    return 0;
}

int cfClassId(const QString& type)
{
    if (type == "mod")
        return 6;
    if (type == "resourcepack")
        return 12;
    if (type == "shader")
        return 6552;
    return 4471;  // modpacks
}

// Elige el archivo mas reciente que se pueda descargar (prefiere versiones estables).
QJsonObject cfPickFile(const QJsonArray& files, bool* blocked)
{
    QJsonObject pick;
    bool anyBlocked = false;
    for (const auto& fv : files) {
        const QJsonObject f = fv.toObject();
        if (f.value("isServerPack").toBool())
            continue;
        if (f.value("downloadUrl").toString().isEmpty()) {
            anyBlocked = true;
            continue;
        }
        if (pick.isEmpty() || (f.value("releaseType").toInt() == 1 && pick.value("releaseType").toInt() != 1))
            pick = f;
    }
    if (blocked)
        *blocked = pick.isEmpty() && anyBlocked;
    return pick;
}
}  // namespace

void BloqueWindow::setSource(const QString& src)
{
    m_dSource = src;
    const bool cf = (src == "curseforge");
    m_dSearch->setPlaceholderText(cf ? tr("Buscar en CurseForge...") : tr("Buscar en Modrinth..."));
    if (m_dCatLabel)
        m_dCatLabel->setVisible(!cf);
    if (m_dCatHost)
        m_dCatHost->setVisible(!cf);
    loadDiscover(true);
}

void BloqueWindow::loadCurseForge(int token)
{
    const QString key = APPLICATION->getFlameAPIKey();
    QWidget* host = m_dRows->parentWidget();
    auto clearRows = [this]() {
        while (QLayoutItem* it = m_dRows->takeAt(0)) {
            if (it->widget())
                it->widget()->deleteLater();
            delete it;
        }
    };
    if (key.isEmpty()) {  // sin clave no se puede buscar: se explica y se puede pegar aqui mismo
        clearRows();
        m_dPageLabel->setText(QString());
        m_dPrev->setEnabled(false);
        m_dNext->setEnabled(false);
        auto* f = new Sagiri::GlassFrame(host);
        f->setObjectName("card");
        auto* v = new QVBoxLayout(f);
        v->setContentsMargins(18, 16, 18, 16);
        v->setSpacing(10);
        auto* t = new QLabel(tr("<b>Para buscar en CurseForge hace falta una clave de API gratuita.</b><br>"
                                "Se saca en unos minutos en console.curseforge.com (inicia sesion, crea una clave y copiala). "
                                "Pegala aqui y listo: se guarda en tu launcher."),
                             f);
        t->setWordWrap(true);
        v->addWidget(t);
        auto* edit = new QLineEdit(f);
        edit->setPlaceholderText(tr("Clave de la API de CurseForge"));
        v->addWidget(edit);
        auto* row = new QHBoxLayout();
        row->addWidget(action(f, tr("Obtener clave gratis"), false, []() { QDesktopServices::openUrl(QUrl("https://console.curseforge.com/")); }, "store"));
        row->addWidget(action(f, tr("Guardar clave"), true, [this, edit]() {
            const QString k = edit->text().trimmed();
            if (k.isEmpty())
                return;
            APPLICATION->settings()->set("FlameKeyOverride", k);
            toast(tr("Clave guardada."));
            loadDiscover(true);
        }, "check"));
        row->addStretch(1);
        v->addLayout(row);
        m_dRows->addWidget(f);
        m_dRows->addStretch(1);
        return;
    }
    static const int kSort[5] = { 2, 6, 2, 3, 11 };  // popularidad, descargas, popularidad, actualizados, nuevos
    const int limit = m_dLimit->currentData().toInt();
    QUrl url("https://api.curseforge.com/v1/mods/search");
    QUrlQuery q;
    q.addQueryItem("gameId", "432");
    q.addQueryItem("classId", QString::number(cfClassId(m_dType)));
    if (!m_dSearch->text().trimmed().isEmpty())
        q.addQueryItem("searchFilter", m_dSearch->text().trimmed());
    q.addQueryItem("sortField", QString::number(kSort[qBound(0, m_dSort->currentIndex(), 4)]));
    q.addQueryItem("sortOrder", "desc");
    q.addQueryItem("pageSize", QString::number(limit));
    q.addQueryItem("index", QString::number(qMin(m_dPage * limit, 10000 - limit)));
    const QString ver = m_dVer->currentData().toString();
    if (!ver.isEmpty())
        q.addQueryItem("gameVersion", ver);
    const int lt = cfLoaderType(m_dLoader->currentData().toString());
    if (lt > 0 && (m_dType == "mod" || m_dType == "modpack"))
        q.addQueryItem("modLoaderType", QString::number(lt));
    url.setQuery(q);
    Http::get().jsonKeyed(url, key.toUtf8(), this, [this, token, limit](const QJsonDocument& d, int status) {
        if (token != m_dToken)
            return;
        while (QLayoutItem* it = m_dRows->takeAt(0)) {
            if (it->widget())
                it->widget()->deleteLater();
            delete it;
        }
        QWidget* host = m_dRows->parentWidget();
        const QJsonObject obj = d.object();
        const QJsonArray data = obj.value("data").toArray();
        m_dTotal = qMin(10000, obj.value("pagination").toObject().value("totalCount").toInt());
        if (status == 401 || status == 403)
            m_dRows->addWidget(new QLabel(tr("CurseForge rechazo la clave (error %1). Revisa que este bien copiada en Configuracion.").arg(status), host));
        else if (data.isEmpty())
            m_dRows->addWidget(new QLabel(status == 0 ? tr("No hay internet o CurseForge no responde.") : tr("No hay resultados."), host));
        int shownRows = 0;
        for (const auto& mv : data) {
            const QJsonObject m = mv.toObject();
            QJsonObject h;  // se adapta al mismo formato que los resultados de Modrinth
            h["title"] = m.value("name").toString();
            const QJsonArray au = m.value("authors").toArray();
            h["author"] = au.isEmpty() ? QString() : au.first().toObject().value("name").toString();
            h["description"] = m.value("summary").toString();
            const QJsonObject logo = m.value("logo").toObject();
            h["icon_url"] = logo.value("thumbnailUrl").toString().isEmpty() ? logo.value("url").toString() : logo.value("thumbnailUrl").toString();
            h["downloads"] = m.value("downloadCount").toDouble();
            h["follows"] = m.value("thumbsUpCount").toDouble();
            h["date_modified"] = m.value("dateModified").toString();
            QJsonArray cats;
            for (const auto& cv : m.value("categories").toArray())
                cats.append(cv.toObject().value("name").toString());
            h["display_categories"] = cats;
            const QString id = QString::number(m.value("id").toInt()), name = h.value("title").toString(), type = m_dType;
            const QString iconUrl = h.value("icon_url").toString(), website = m.value("links").toObject().value("websiteUrl").toString();
            QString btn = tr("Instalar");
            if (type != "modpack")
                btn = m_dInstId.isEmpty() ? tr("Anadir a una instancia") : tr("Anadir a la instancia");
            const QString author = h.value("author").toString();
            auto* rowW = discoverRow(host, h, btn, [this, id, name, type, iconUrl, website, author]() {
                if (type == "modpack") {
                    installCurseForgeModpack(id, name, iconUrl);
                    return;
                }
                QString inst = m_dInstId;
                if (inst.isEmpty())
                    inst = pickInstance();
                if (inst.isEmpty())
                    return;
                checkThenInstall(inst, "cf:" + id, [this, id, type, inst, name, website, author, iconUrl]() { installCurseForge(id, type, inst, name, website, author, iconUrl); });
            });
            markInstalledRow(rowW, (m_dSource == "curseforge" ? QString("cf:") : QString("mr:")) + id, type, id);
            Sagiri::fadeIn(rowW, qMin(shownRows++ * 30, 360));
            m_dRows->addWidget(rowW);
        }
        m_dRows->addStretch(1);
        const int pages = qMax(1, (m_dTotal + limit - 1) / limit);
        m_dPageLabel->setText(tr("Pagina %1 de %2").arg(m_dPage + 1).arg(pages));
        m_dPrev->setEnabled(m_dPage > 0);
        m_dNext->setEnabled(m_dPage + 1 < pages);
    });
}

void BloqueWindow::installCurseForge(const QString& modId, const QString& type, const QString& instId, const QString& name, const QString& website,
                                     const QString& author, const QString& iconUrl)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst) {
        toast(tr("No hay una instancia elegida: crea una primero."));
        return;
    }
    QString mc, loader;
    if (auto* pp = inst->getPackProfile()) {
        mc = pp->getComponentVersion("net.minecraft");
        loader = loaderName(pp).toLower();
    }
    const QString dir = type == "mod" ? inst->modsRoot() : (type == "resourcepack" ? inst->resourcePacksDir() : inst->shaderPacksDir());
    const QString metaDir = QDir(inst->instanceRoot()).filePath("sagiri-meta");
    QUrl url("https://api.curseforge.com/v1/mods/" + modId + "/files");
    QUrlQuery q;
    if (!mc.isEmpty())
        q.addQueryItem("gameVersion", mc);
    if (type == "mod" && cfLoaderType(loader) > 0)
        q.addQueryItem("modLoaderType", QString::number(cfLoaderType(loader)));
    q.addQueryItem("pageSize", "30");
    url.setQuery(q);
    Http::get().jsonKeyed(url, APPLICATION->getFlameAPIKey().toUtf8(), this, [this, dir, name, website, author, iconUrl, metaDir](const QJsonDocument& d, int) {
        const QJsonArray files = d.object().value("data").toArray();
        bool blocked = false;
        const QJsonObject pick = cfPickFile(files, &blocked);
        if (pick.isEmpty()) {
            if (blocked && !website.isEmpty()) {
                toast(tr("El autor de \"%1\" no permite bajarlo fuera de CurseForge: abro su pagina.").arg(name));
                QDesktopServices::openUrl(QUrl(website));
            } else {
                toast(tr("No encontre una version compatible de \"%1\".").arg(name));
            }
            return;
        }
        const QString fname = pick.value("fileName").toString();
        QString sha1;
        for (const auto& hv : pick.value("hashes").toArray()) {
            if (hv.toObject().value("algo").toInt() == 1)
                sha1 = hv.toObject().value("value").toString();
        }
        const int id = Sagiri::Downloads::get().begin(tr("Descargando %1").arg(fname), tr("Conectando..."), {});
        Http::get().download(
            QUrl(pick.value("downloadUrl").toString()), this,
            [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b, QObject::tr("Descargando...")); },
            [this, dir, fname, sha1, id, name, author, iconUrl, metaDir](const QByteArray& bytes) {
                auto& hub = Sagiri::Downloads::get();
                if (bytes.isEmpty()) {
                    hub.finish(id, false, tr("No pude descargar el archivo."));
                    return;
                }
                if (!sha1.isEmpty() && QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex() != sha1.toLatin1()) {
                    hub.finish(id, false, tr("La firma del archivo no coincide."));
                    return;
                }
                QDir().mkpath(dir);
                QFile f(QDir(dir).filePath(fname));
                if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) {
                    hub.finish(id, false, tr("No pude guardar %1").arg(fname));
                    return;
                }
                f.close();
                // datos del mod (nombre, autor e icono) para mostrarlos despues en la instancia, aunque el archivo no traiga icono
                QDir().mkpath(metaDir);
                QFile mf(QDir(metaDir).filePath(fname + ".json"));
                if (mf.open(QIODevice::WriteOnly)) {
                    QJsonObject meta;
                    meta["name"] = name;
                    meta["author"] = author;
                    meta["icon_url"] = iconUrl;
                    mf.write(QJsonDocument(meta).toJson(QJsonDocument::Compact));
                    mf.close();
                }
                hub.finish(id, true, tr("Guardado en la instancia"));
            });
    });
}

void BloqueWindow::installCurseForgeModpack(const QString& modId, const QString& name, const QString& iconUrl)
{
    auto& hub = Sagiri::Downloads::get();
    const int id = hub.begin(tr("Instalando %1").arg(name), tr("Buscando la ultima version..."), {});
    go(PageDownloads);
    auto iconKey = std::make_shared<QString>();
    fetchPackIcon(iconUrl, "curseforge-" + modId, [iconKey](const QString& k) { *iconKey = k; });
    QUrl url("https://api.curseforge.com/v1/mods/" + modId + "/files");
    QUrlQuery q;
    q.addQueryItem("pageSize", "20");
    url.setQuery(q);
    Http::get().jsonKeyed(url, APPLICATION->getFlameAPIKey().toUtf8(), this, [this, name, id, iconKey](const QJsonDocument& d, int status) {
        bool blocked = false;
        const QJsonObject pick = cfPickFile(d.object().value("data").toArray(), &blocked);
        if (pick.isEmpty()) {
            Sagiri::Downloads::get().finish(id, false, blocked ? tr("El autor no permite descargar este modpack fuera de CurseForge.") : tr("No pude obtener el modpack (error %1).").arg(status));
            return;
        }
        const QString fname = pick.value("fileName").toString();
        Http::get().download(
            QUrl(pick.value("downloadUrl").toString()), this,
            [id](qint64 a, qint64 b) { Sagiri::Downloads::get().update(id, a, b, QObject::tr("Descargando el modpack...")); },
            [this, fname, name, id, iconKey](const QByteArray& bytes) {
                if (bytes.isEmpty()) {
                    Sagiri::Downloads::get().finish(id, false, tr("No pude descargar el modpack."));
                    return;
                }
                const QString path = QDir::temp().filePath("sagiri-" + fname);
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) {
                    Sagiri::Downloads::get().finish(id, false, tr("No pude guardar el modpack descargado."));
                    return;
                }
                f.close();
                Sagiri::Downloads::get().update(id, 0, 0, QObject::tr("Instalando (Prism resuelve los mods con CurseForge)..."));
                importModpack(path, name, id, *iconKey);
            });
    });
}

// ------------------------------------------------------------------ arrastrar archivos a una instancia
namespace {
bool looksInstallable(const QString& f)
{
    const QString l = f.toLower();
    return l.endsWith(".jar") || l.endsWith(".zip") || l.endsWith(".mrpack");
}
}  // namespace

void BloqueWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls()) {
        for (const QUrl& u : e->mimeData()->urls()) {
            if (u.isLocalFile() && looksInstallable(u.toLocalFile())) {
                e->acceptProposedAction();
                return;
            }
        }
    }
    QMainWindow::dragEnterEvent(e);
}

void BloqueWindow::dropEvent(QDropEvent* e)
{
    QStringList files;
    for (const QUrl& u : e->mimeData()->urls()) {
        if (u.isLocalFile() && looksInstallable(u.toLocalFile()))
            files << u.toLocalFile();
    }
    if (files.isEmpty()) {
        QMainWindow::dropEvent(e);
        return;
    }
    e->acceptProposedAction();
    // instancia de destino: la que esta abierta, la tarjeta sobre la que se suelta o la que elijas
    QString inst;
    if (m_pages->currentIndex() == PageInstance) {
        inst = m_curInst;
    } else {
        for (QWidget* w = childAt(e->position().toPoint()); w && inst.isEmpty(); w = w->parentWidget())
            inst = w->property("instId").toString();
    }
    bool needsInstance = false;
    for (const QString& f : files) {
        if (!f.toLower().endsWith(".mrpack"))
            needsInstance = true;
    }
    if (inst.isEmpty() && needsInstance)
        inst = pickInstance();
    if (inst.isEmpty() && needsInstance)
        return;
    for (const QString& f : files)
        installLocalFile(f, inst);
}

// Identifica que es el archivo (mod, shader, texturas o modpack) y lo copia a su carpeta.
bool BloqueWindow::installLocalFile(const QString& path, const QString& instId)
{
    const QFileInfo fi(path);
    const QString lower = fi.fileName().toLower();
    if (lower.endsWith(".mrpack")) {
        importModpack(path, fi.completeBaseName());
        go(PageDownloads);
        return true;
    }
    QString kind;
    if (lower.endsWith(".jar")) {
        kind = "mod";
    } else {
        MMCZip::ArchiveReader zip(path);
        zip.collectFiles(false);
        const QStringList entries = zip.getFiles();
        bool shaders = false, mcmeta = false, assets = false, data = false, modpack = false, overrides = false;
        for (const QString& n : entries) {
            const QString l = n.toLower();
            if (l.startsWith("shaders/"))
                shaders = true;
            else if (l == "pack.mcmeta")
                mcmeta = true;
            else if (l.startsWith("assets/"))
                assets = true;
            else if (l.startsWith("data/"))
                data = true;
            else if (l == "modrinth.index.json")
                modpack = true;
            else if (l == "manifest.json")
                modpack = true;
            else if (l.startsWith("overrides/"))
                overrides = true;
        }
        if (modpack && (overrides || entries.contains("modrinth.index.json")))
            kind = "modpack";
        else if (shaders)
            kind = "shader";
        else if (mcmeta && assets)
            kind = "resourcepack";
        else if (mcmeta && data)
            kind = "datapack";
    }
    if (kind == "modpack") {
        importModpack(path, fi.completeBaseName());
        go(PageDownloads);
        return true;
    }
    if (kind == "datapack") {
        toast(tr("\"%1\" es un data pack: se instala dentro de un mundo (carpeta datapacks del mundo).").arg(fi.fileName()));
        return false;
    }
    if (kind.isEmpty()) {
        toast(tr("No pude saber que es \"%1\" (mod, shader o texturas).").arg(fi.fileName()));
        return false;
    }
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst) {
        toast(tr("No hay una instancia elegida."));
        return false;
    }
    const QString dir = kind == "mod" ? inst->modsRoot() : (kind == "resourcepack" ? inst->resourcePacksDir() : inst->shaderPacksDir());
    QDir().mkpath(dir);
    QString target = QDir(dir).filePath(fi.fileName());
    int n = 1;
    while (QFileInfo::exists(target))
        target = QDir(dir).filePath(fi.completeBaseName() + " (" + QString::number(n++) + ")." + fi.suffix());
    if (!QFile::copy(path, target)) {
        toast(tr("No pude copiar \"%1\" a la instancia.").arg(fi.fileName()));
        return false;
    }
    const QString label = kind == "mod" ? tr("mod") : (kind == "shader" ? tr("shader") : tr("texturas"));
    toast(tr("\"%1\" instalado como %2 en \"%3\".").arg(fi.fileName(), label, inst->name()));
    if (m_curInst == instId)
        m_instPage->setInstance(instId);  // actualiza la lista de contenido
    refresh();
    return true;
}

// ------------------------------------------------------------------ Bedrock y Dungeons en la biblioteca
void BloqueWindow::detectGames()
{
    auto* watcher = new QFutureWatcher<QList<Sagiri::MinecraftGame>>(this);
    connect(watcher, &QFutureWatcher<QList<Sagiri::MinecraftGame>>::finished, this, [this, watcher]() {
        m_games.clear();
        const QList<Sagiri::MinecraftGame> found = watcher->result();
        for (const auto& g : found) {
            QVariantMap m;
            m["id"] = g.id;
            m["name"] = g.name;
            m["launch"] = g.launch;
            m_games.append(m);
        }
        watcher->deleteLater();
        rebuildLibrary();
    });
    watcher->setFuture(QtConcurrent::run([]() { return Sagiri::detectMinecraftGames(); }));
}

void BloqueWindow::addGameCards()
{
    if (m_games.isEmpty() || !m_libLayout)
        return;
    m_libLayout->addWidget(new QLabel(tr("<h3>Otros juegos de Minecraft</h3>")));
    auto* gw = new QWidget();
    auto* g = new QGridLayout(gw);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(12);
    g->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    int n = 0;
    for (const QVariantMap& m : m_games) {
        const QString id = m.value("id").toString(), name = m.value("name").toString(), launch = m.value("launch").toString();
        auto* c = new Sagiri::LinkCard(gw);
        c->setObjectName("card");
        c->setProperty("frameAccent", true);
        c->setFixedSize(164, 204);
        auto* cv = new QVBoxLayout(c);
        cv->setContentsMargins(10, 10, 10, 10);
        cv->setSpacing(4);
        auto* img = new QLabel(c);
        img->setFixedSize(144, 144);
        img->setPixmap(Sagiri::roundedPixmap(Sagiri::gameIcon(id == "bedrock" ? 0 : 1), 144, 144, 18));
        cv->addWidget(img);
        const QFontMetrics fm(c->font());
        cv->addWidget(new QLabel(QString("<b>%1</b>").arg(fm.elidedText(name, Qt::ElideRight, 140).toHtmlEscaped()), c));
        auto* sub = new QLabel(id == "bedrock" ? tr("Texturas y complementos") : tr("Toca para jugar"), c);
        sub->setStyleSheet("color:#9aa7c7;");
        cv->addWidget(sub);
        connect(c, &Sagiri::LinkCard::clicked, this, [this, id, name, launch]() {
            if (id == "bedrock") {
                go(PageBedrock);
                return;
            }
            Sagiri::MinecraftGame gm;
            gm.id = id;
            gm.name = name;
            gm.launch = launch;
            Sagiri::launchMinecraftGame(gm);
            toast(tr("Abriendo %1...").arg(name));
        });
        Sagiri::fadeIn(c, qMin(n * 35, 300));
        g->addWidget(c, 0, n++);
    }
    m_libLayout->addWidget(gw);
}

// ------------------------------------------------------------------ marcas de "Instalado"
namespace {
quint32 flameFingerprintLocal(const QByteArray& data)
{
    QByteArray b;
    b.reserve(data.size());
    for (char ch : data) {
        const uchar u = uchar(ch);
        if (u != 9 && u != 10 && u != 13 && u != 32)
            b.append(ch);
    }
    const quint32 m = 0x5bd1e995;
    quint32 len = quint32(b.size());
    quint32 h = 1u ^ len;
    const uchar* p = reinterpret_cast<const uchar*>(b.constData());
    while (len >= 4) {
        quint32 k = quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
        k *= m;
        k ^= k >> 24;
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

struct FileHash {
    QString sha1;
    quint32 fp = 0;
};
}  // namespace

// Averigua que hay ya instalado en una instancia (mods, texturas y shaders) preguntando a Modrinth y CurseForge por las firmas de los archivos.
void BloqueWindow::loadInstalled(const QString& instId, const std::function<void()>& done)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst) {
        m_installed[instId] = QSet<QString>();
        done();
        return;
    }
    QStringList files;
    for (const QString& dir : { inst->modsRoot(), inst->resourcePacksDir(), inst->shaderPacksDir() }) {
        const QFileInfoList list = QDir(dir).entryInfoList(QDir::Files);
        for (const QFileInfo& fi : list)
            files << fi.absoluteFilePath();
    }
    const QString cfKey = APPLICATION->getFlameAPIKey();
    auto* watcher = new QFutureWatcher<QList<FileHash>>(this);
    connect(watcher, &QFutureWatcher<QList<FileHash>>::finished, this, [this, watcher, instId, cfKey, done]() {
        const QList<FileHash> hashes = watcher->result();
        watcher->deleteLater();
        auto set = std::make_shared<QSet<QString>>();
        if (hashes.isEmpty()) {
            m_installed[instId] = *set;
            done();
            return;
        }
        QJsonArray hs;
        for (const FileHash& h : hashes)
            hs.append(h.sha1);
        QJsonObject body;
        body["hashes"] = hs;
        body["algorithm"] = "sha1";
        Http::get().post(QUrl("https://api.modrinth.com/v2/version_files"), QJsonDocument(body).toJson(QJsonDocument::Compact), this,
                         [this, instId, set, hashes, cfKey, done](const QJsonDocument& d) {
                             const QJsonObject map = d.object();
                             for (auto it = map.begin(); it != map.end(); ++it)
                                 set->insert("mr:" + it.value().toObject().value("project_id").toString());
                             auto finish = [this, instId, set, done]() {
                                 m_installed[instId] = *set;
                                 done();
                             };
                             if (cfKey.isEmpty()) {
                                 finish();
                                 return;
                             }
                             QJsonArray fps;
                             for (const FileHash& h : hashes)
                                 fps.append(double(h.fp));
                             QJsonObject b2;
                             b2["fingerprints"] = fps;
                             Http::get().postKeyed(QUrl("https://api.curseforge.com/v1/fingerprints/432"), QJsonDocument(b2).toJson(QJsonDocument::Compact), cfKey.toUtf8(), this,
                                                   [set, finish](const QJsonDocument& d2, int) {
                                                       for (const auto& mv : d2.object().value("data").toObject().value("exactMatches").toArray()) {
                                                           const QJsonObject m = mv.toObject();
                                                           const int cid = m.value("id").toInt() ? m.value("id").toInt() : m.value("file").toObject().value("modId").toInt();
                                                           set->insert("cf:" + QString::number(cid));
                                                       }
                                                       finish();
                                                   });
                         });
    });
    watcher->setFuture(QtConcurrent::run([files]() {
        QList<FileHash> out;
        for (const QString& p : files) {
            QFile f(p);
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QByteArray data = f.readAll();
            FileHash h;
            h.sha1 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
            h.fp = flameFingerprintLocal(data);
            out << h;
        }
        return out;
    }));
}

void BloqueWindow::applyInstalledMarks()
{
    if (!m_dRows || m_dInstId.isEmpty())
        return;
    const QSet<QString> set = m_installed.value(m_dInstId);
    QWidget* host = m_dRows->parentWidget();
    const QList<QFrame*> rows = host->findChildren<QFrame*>(QString(), Qt::FindDirectChildrenOnly);
    for (QFrame* f : rows) {
        const QString key = f->property("pkey").toString();
        if (key.isEmpty() || f->property("ptype").toString() == "modpack")
            continue;
        auto* btn = f->findChild<QPushButton*>();
        if (!btn)
            continue;
        f->setVisible(!(m_hideInstalled && set.contains(key)));
        if (set.contains(key)) {
            btn->setText(tr("Instalado"));
            btn->setIcon(Sagiri::icon("check", Qt::white, 18));
            btn->setEnabled(false);
        }
    }
}

void BloqueWindow::markInstalledRow(QFrame* row, const QString& key, const QString& type, const QString& id)
{
    row->setProperty("pkey", key);
    row->setProperty("ptype", type);
    row->setProperty("pid", id);  // al tocar el resultado se abre su pagina de detalle
    row->setProperty("psrc", m_dSource);
    row->setCursor(Qt::PointingHandCursor);
    if (type == "modpack") {  // ya hay una instancia de este modpack: se avisa, pero se puede instalar otra copia
        auto* list = APPLICATION->instances();
        for (int i = 0; i < list->count(); ++i) {
            auto* in = list->at(i);
            if (in->isManagedPack() && in->getManagedPackID() == id) {
                if (auto* btn = row->findChild<QPushButton*>()) {
                    btn->setText(tr("Instalar otra copia"));
                    btn->setToolTip(tr("Ya tienes este modpack en \"%1\".").arg(in->name()));
                }
                break;
            }
        }
        return;
    }
    applyInstalledMarks();
}

// Si ya esta instalado en la instancia no se vuelve a descargar.
void BloqueWindow::checkThenInstall(const QString& instId, const QString& key, const std::function<void()>& install)
{
    auto proceed = [this, instId, key, install]() {
        if (m_installed.value(instId).contains(key)) {
            auto* inst = APPLICATION->instances()->getInstanceById(instId);
            toast(tr("Ya esta instalado en \"%1\".").arg(inst ? inst->name() : QString()));
            applyInstalledMarks();
            return;
        }
        install();
    };
    if (m_installed.contains(instId)) {
        proceed();
        return;
    }
    toast(tr("Revisando lo que ya tienes instalado..."));
    loadInstalled(instId, proceed);
}

// ------------------------------------------------------------------ detener, duplicar y reparar instancias
void BloqueWindow::stopRunning()
{
    auto* il = APPLICATION->instances();
    int stopped = 0;
    for (int i = 0; i < il->count(); ++i) {
        if (il->at(i)->isRunning() && APPLICATION->kill(il->at(i)))
            ++stopped;
    }
    toast(stopped > 0 ? tr("Juego detenido.") : tr("No hay ningun juego en ejecucion."));
}

namespace {
// Copia una carpeta completa (se ejecuta en un hilo aparte)
bool copyInstanceTree(const QString& from, const QString& to)
{
    if (!QDir().mkpath(to))
        return false;
    const QFileInfoList list = QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& fi : list) {
        const QString dst = QDir(to).filePath(fi.fileName());
        if (fi.isDir()) {
            if (!copyInstanceTree(fi.absoluteFilePath(), dst))
                return false;
        } else if (!QFile::copy(fi.absoluteFilePath(), dst)) {
            return false;
        }
    }
    return true;
}
}  // namespace

void BloqueWindow::duplicateInstance(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    if (inst->isRunning()) {
        toast(tr("Cierra el juego antes de duplicar la instancia."));
        return;
    }
    const QString root = inst->instanceRoot();
    if (QFileInfo::exists(QDir(root).filePath("sagiri-link.txt"))) {
        toast(tr("Esta instancia esta vinculada a otro launcher: no se puede duplicar."));
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Duplicar instancia"), tr("Nombre de la copia:"), QLineEdit::Normal, inst->name() + " (copia)", &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    // la copia se guarda junto a las demas instancias
    const QString base = QFileInfo(root).absoluteDir().absolutePath();
    QString folder = name;
    folder.replace(QRegularExpression("[^A-Za-z0-9._ -]"), "_");
    folder = folder.trimmed();
    if (folder.isEmpty())
        folder = "copia";
    QString target = QDir(base).filePath(folder);
    int n = 2;
    while (QFileInfo::exists(target))
        target = QDir(base).filePath(folder + "-" + QString::number(n++));
    auto& hub = Sagiri::Downloads::get();
    const int hubId = hub.begin(tr("Duplicando %1").arg(inst->name()), tr("Copiando archivos..."));
    go(PageDownloads);
    auto* watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, target, name, hubId]() {
        const bool copied = watcher->result();
        watcher->deleteLater();
        auto& h = Sagiri::Downloads::get();
        if (!copied) {
            QDir(target).removeRecursively();
            h.finish(hubId, false, tr("No pude copiar todos los archivos."));
            return;
        }
        // nombre nuevo y estadisticas a cero
        QFile cfg(QDir(target).filePath("instance.cfg"));
        if (cfg.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString text = QString::fromUtf8(cfg.readAll());
            cfg.close();
            QStringList lines;
            for (const QString& l : text.split('\n')) {
                const QString t = l.trimmed();
                if (t.startsWith("name=") || t.startsWith("lastLaunchTime=") || t.startsWith("totalTimePlayed=") || t.startsWith("lastTimePlayed="))
                    continue;
                lines << l;
            }
            int idx = -1;
            for (int i = 0; i < lines.size(); ++i) {
                if (lines.at(i).trimmed() == "[General]") {
                    idx = i;
                    break;
                }
            }
            if (idx < 0) {
                lines.prepend("[General]");
                idx = 0;
            }
            lines.insert(idx + 1, "name=" + name);
            if (cfg.open(QIODevice::WriteOnly | QIODevice::Text)) {
                cfg.write(lines.join("\n").toUtf8());
                cfg.close();
            }
        }
        APPLICATION->instances()->loadList();
        h.finish(hubId, true, tr("Copia creada"));
        refresh();
    });
    watcher->setFuture(QtConcurrent::run([root, target]() { return copyInstanceTree(root, target); }));
}

// Reparar: borra los archivos temporales del juego y vuelve a revisar librerias y recursos (descarga lo que falte).
void BloqueWindow::repairInstance(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    if (inst->isRunning()) {
        toast(tr("Cierra el juego antes de reparar la instancia."));
        return;
    }
    QDir(QDir(inst->instanceRoot()).filePath("natives")).removeRecursively();
    auto tasks = inst->createUpdateTask();
    auto list = std::make_shared<decltype(tasks)>(tasks);
    auto& hub = Sagiri::Downloads::get();
    const int hubId = hub.begin(tr("Reparando %1").arg(inst->name()), tr("Revisando archivos del juego..."));
    go(PageDownloads);
    auto step = std::make_shared<std::function<void(int)>>();
    *step = [this, list, step, hubId](int i) {
        auto& h = Sagiri::Downloads::get();
        if (i >= list->size()) {
            h.finish(hubId, true, tr("Instancia reparada"));
            return;
        }
        Task* t = list->at(i).get();
        connect(t, &Task::status, this, [hubId](const QString& s) { Sagiri::Downloads::get().update(hubId, -1, -1, s); });
        connect(t, &Task::progress, this, [hubId](qint64 a, qint64 b) { Sagiri::Downloads::get().update(hubId, a, b); });
        connect(t, &Task::succeeded, this, [step, i]() { (*step)(i + 1); });
        connect(t, &Task::failed, this, [hubId](const QString& reason) { Sagiri::Downloads::get().finish(hubId, false, reason); });
        t->start();
    };
    (*step)(0);
}

// ------------------------------------------------------------------ mundos, registro del juego, filtros e inicio
namespace {

QString loaderOfInstance(MinecraftInstance* inst)
{
    auto* pp = inst ? inst->getPackProfile() : nullptr;
    if (!pp)
        return "vanilla";
    if (!pp->getComponentVersion("net.fabricmc.fabric-loader").isEmpty())
        return "fabric";
    if (!pp->getComponentVersion("org.quiltmc.quilt-loader").isEmpty())
        return "quilt";
    if (!pp->getComponentVersion("net.neoforged").isEmpty())
        return "neoforge";
    if (!pp->getComponentVersion("net.minecraftforge").isEmpty())
        return "forge";
    return "vanilla";
}

QString mcVersionOfInstance(MinecraftInstance* inst)
{
    auto* pp = inst ? inst->getPackProfile() : nullptr;
    return pp ? pp->getComponentVersion("net.minecraft") : QString();
}

QString agoText(qint64 ms)
{
    if (ms <= 0)
        return QObject::tr("nunca");
    const qint64 s = (QDateTime::currentMSecsSinceEpoch() - ms) / 1000;
    if (s < 90)
        return QObject::tr("hace un momento");
    if (s < 3600)
        return QObject::tr("hace %1 min").arg(s / 60);
    if (s < 86400)
        return QObject::tr("hace %1 h").arg(s / 3600);
    return QObject::tr("hace %1 dias").arg(s / 86400);
}

qint64 folderBytes(const QString& dir)
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

QString sizeText(qint64 b)
{
    if (b < 1024 * 1024)
        return QString("%1 KB").arg(b / 1024);
    if (b < qint64(1024) * 1024 * 1024)
        return QString("%1 MB").arg(b / (1024 * 1024));
    return QString::number(double(b) / (1024.0 * 1024.0 * 1024.0), 'f', 1) + " GB";
}

// ---- Mundos de una instancia: entrar, renombrar, copia de seguridad, carpeta y borrar
class WorldsDialog : public QDialog {
   public:
    WorldsDialog(const QString& instId, QWidget* parent, std::function<void(const QString&, const QString&)> join)
        : QDialog(parent), m_instId(instId), m_join(std::move(join))
    {
        auto* inst = APPLICATION->instances()->getInstanceById(instId);
        m_saves = inst ? QDir(inst->gameRoot()).filePath("saves") : QString();
        m_backups = inst ? QDir(inst->instanceRoot()).filePath("backups") : QString();
        setWindowTitle(QObject::tr("Mundos de %1").arg(inst ? inst->name() : QString()));
        resize(760, 560);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(10);
        auto* top = new QHBoxLayout();
        auto* title = new QLabel(QObject::tr("<h2>Mundos</h2>"), this);
        top->addWidget(title, 1);
        top->addWidget(Sagiri::makeButton(this, QObject::tr("Abrir copias de seguridad"), false, [this]() {
            QDir().mkpath(m_backups);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_backups));
        }, "folder"));
        top->addWidget(Sagiri::makeButton(this, QObject::tr("Cerrar"), false, [this]() { accept(); }));
        root->addLayout(top);
        m_status = new QLabel(this);
        m_status->setStyleSheet("color:#9aa7c7;");
        root->addWidget(m_status);
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* host = new QWidget();
        m_list = new QVBoxLayout(host);
        m_list->setContentsMargins(0, 0, 4, 0);
        m_list->setSpacing(8);
        scroll->setWidget(host);
        root->addWidget(scroll, 1);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
        rebuild();
    }

   private:
    void rebuild()
    {
        Sagiri::clearLayout(m_list);
        const QFileInfoList dirs = QDir(m_saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        QList<QPair<QString, QPointer<QLabel>>> sizeLabels;
        int shown = 0;
        for (const QFileInfo& fi : dirs) {
            if (!QFileInfo::exists(QDir(fi.absoluteFilePath()).filePath("level.dat")))
                continue;
            World w(fi);
            w.loadMetadata();
            const QString folder = fi.fileName();
            const QString name = w.name().isEmpty() ? folder : w.name();
            auto* f = new Sagiri::GlassFrame();
            f->setObjectName("card");
            auto* h = new QHBoxLayout(f);
            h->setContentsMargins(12, 10, 12, 10);
            h->setSpacing(12);
            auto* ic = new QLabel(f);
            ic->setFixedSize(64, 64);
            ic->setAlignment(Qt::AlignCenter);
            ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
            const QPixmap pm(w.iconFile());
            if (!w.iconFile().isEmpty() && !pm.isNull())
                ic->setPixmap(Sagiri::roundedPixmap(pm, 64, 64, 10));
            else
                ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 28).pixmap(28, 28));
            h->addWidget(ic);
            auto* col = new QVBoxLayout();
            col->setSpacing(3);
            auto* nl = new QLabel(QString("<b>%1</b>").arg(name.toHtmlEscaped()), f);
            col->addWidget(nl);
            auto* sub = new QLabel(f);
            sub->setStyleSheet("color:#9aa7c7;");
            sub->setText(QObject::tr("Carpeta: %1  ·  Jugado: %2").arg(folder.toHtmlEscaped(), w.lastPlayed().isValid() ? w.lastPlayed().toString("dd/MM/yyyy HH:mm") : QObject::tr("nunca")));
            col->addWidget(sub);
            auto* sz = new QLabel(QObject::tr("Calculando tamano..."), f);
            sz->setStyleSheet("color:#9aa7c7;");
            col->addWidget(sz);
            sizeLabels.append(qMakePair(fi.absoluteFilePath(), QPointer<QLabel>(sz)));
            h->addLayout(col, 1);
            auto* btns = new QVBoxLayout();
            btns->setSpacing(4);
            auto* row1 = new QHBoxLayout();
            row1->addWidget(Sagiri::makeButton(f, QObject::tr("Jugar"), true, [this, folder]() {
                if (m_join)
                    m_join(m_instId, folder);
                accept();
            }, "play"));
            row1->addWidget(Sagiri::makeButton(f, QObject::tr("Renombrar"), false, [this, fi]() {
                bool ok = false;
                World cur(fi);
                cur.loadMetadata();
                const QString nn = QInputDialog::getText(this, QObject::tr("Renombrar mundo"), QObject::tr("Nombre nuevo:"), QLineEdit::Normal, cur.name(), &ok).trimmed();
                if (!ok || nn.isEmpty())
                    return;
                if (!cur.rename(nn))
                    QMessageBox::warning(this, QObject::tr("Renombrar"), QObject::tr("No pude cambiar el nombre del mundo."));
                rebuild();
            }));
            btns->addLayout(row1);
            auto* row2 = new QHBoxLayout();
            row2->addWidget(Sagiri::makeButton(f, QObject::tr("Copia"), false, [this, fi, folder]() { backup(fi.absoluteFilePath(), folder); }));
            row2->addWidget(Sagiri::makeButton(f, QObject::tr("Carpeta"), false, [fi]() { QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absoluteFilePath())); }));
            row2->addWidget(Sagiri::makeButton(f, QObject::tr("Borrar"), false, [this, fi, name]() {
                if (QMessageBox::question(this, QObject::tr("Borrar mundo"), QObject::tr("¿Borrar el mundo \"%1\"? Se movera a la papelera.").arg(name)) != QMessageBox::Yes)
                    return;
                World cur(fi);
                if (!cur.destroy())
                    QMessageBox::warning(this, QObject::tr("Borrar"), QObject::tr("No pude borrar el mundo."));
                rebuild();
            }));
            btns->addLayout(row2);
            h->addLayout(btns);
            m_list->addWidget(f);
            ++shown;
        }
        if (shown == 0) {
            auto* none = new QLabel(QObject::tr("Esta instancia todavia no tiene mundos."));
            none->setStyleSheet("color:#9aa7c7;");
            m_list->addWidget(none);
        }
        m_list->addStretch(1);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
        // los tamanos se calculan aparte para no trabar la ventana
        auto* watcher = new QFutureWatcher<QList<qint64>>(this);
        connect(watcher, &QFutureWatcher<QList<qint64>>::finished, this, [watcher, sizeLabels]() {
            const QList<qint64> sizes = watcher->result();
            watcher->deleteLater();
            for (int i = 0; i < sizeLabels.size() && i < sizes.size(); ++i) {
                if (sizeLabels.at(i).second)
                    sizeLabels.at(i).second->setText(QObject::tr("Tamano: %1").arg(sizeText(sizes.at(i))));
            }
        });
        QStringList paths;
        for (const auto& p : sizeLabels)
            paths << p.first;
        watcher->setFuture(QtConcurrent::run([paths]() {
            QList<qint64> out;
            for (const QString& p : paths)
                out << folderBytes(p);
            return out;
        }));
    }

    void backup(const QString& src, const QString& folder)
    {
        QDir().mkpath(m_backups);
        const QString dst = QDir(m_backups).filePath(folder + "-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
        m_status->setText(QObject::tr("Copiando \"%1\"...").arg(folder));
        auto* watcher = new QFutureWatcher<bool>(this);
        connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, dst]() {
            const bool ok = watcher->result();
            watcher->deleteLater();
            m_status->setText(ok ? QObject::tr("Copia de seguridad guardada en: %1").arg(QDir::toNativeSeparators(dst)) : QObject::tr("No pude hacer la copia de seguridad."));
        });
        watcher->setFuture(QtConcurrent::run([src, dst]() { return copyInstanceTree(src, dst); }));
    }

    QString m_instId, m_saves, m_backups;
    std::function<void(const QString&, const QString&)> m_join;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_status = nullptr;
};

// ---- Registro del juego en vivo (latest.log) con filtros
class LogDialog : public QDialog {
   public:
    LogDialog(const QString& logPath, const QString& name, QWidget* parent) : QDialog(parent), m_path(logPath)
    {
        setWindowTitle(QObject::tr("Registro de %1").arg(name));
        resize(980, 640);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(16, 14, 16, 12);
        root->setSpacing(8);
        auto* bar = new QHBoxLayout();
        bar->setSpacing(10);
        const struct {
            const char* text;
            int level;
        } levels[] = { { "Info", 0 }, { "Avisos", 1 }, { "Errores", 2 }, { "Debug", 3 } };
        for (const auto& lv : levels) {
            auto* cb = new Sagiri::UiCheckBox(QObject::tr(lv.text), this);
            cb->setChecked(lv.level != 3);
            const int level = lv.level;
            m_show[level] = cb->isChecked();
            connect(cb, &QCheckBox::toggled, this, [this, level](bool on) {
                m_show[level] = on;
                render();
            });
            bar->addWidget(cb);
        }
        m_search = new QLineEdit(this);
        m_search->setPlaceholderText(QObject::tr("Buscar en el registro..."));
        connect(m_search, &QLineEdit::textChanged, this, [this]() { render(); });
        bar->addWidget(m_search, 1);
        auto* follow = new Sagiri::UiCheckBox(QObject::tr("Seguir"), this);
        follow->setChecked(true);
        connect(follow, &QCheckBox::toggled, this, [this](bool on) { m_follow = on; });
        bar->addWidget(follow);
        root->addLayout(bar);
        m_view = new QTextEdit(this);
        m_view->setReadOnly(true);
        m_view->setLineWrapMode(QTextEdit::NoWrap);
        m_view->setStyleSheet("font-family:Consolas,'Courier New',monospace;font-size:12px;");
        root->addWidget(m_view, 1);
        auto* foot = new QHBoxLayout();
        m_status = new QLabel(this);
        m_status->setStyleSheet("color:#9aa7c7;");
        m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        foot->addWidget(m_status, 1);
        foot->addWidget(Sagiri::makeButton(this, QObject::tr("Copiar todo"), false, [this]() {
            QGuiApplication::clipboard()->setText(m_lines.join("\n"));
            m_status->setText(QObject::tr("Registro copiado."));
        }));
        foot->addWidget(Sagiri::makeButton(this, QObject::tr("Subir a mclo.gs"), false, [this]() { upload(); }));
        foot->addWidget(Sagiri::makeButton(this, QObject::tr("Abrir archivo"), false, [this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(m_path)); }));
        root->addLayout(foot);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
        auto* timer = new QTimer(this);
        timer->setInterval(800);
        connect(timer, &QTimer::timeout, this, [this]() { poll(); });
        timer->start();
        poll();
    }

   private:
    static int levelOf(const QString& l, int last)
    {
        if (l.startsWith('\t') || l.startsWith("at ") || l.startsWith("Caused by") || l.startsWith("... "))
            return last;  // continuacion de un error: mismo nivel que la linea anterior
        if (l.contains("/ERROR]") || l.contains("/FATAL]") || l.contains("Exception") || l.contains("[ERROR]"))
            return 2;
        if (l.contains("/WARN]") || l.contains("[WARN]"))
            return 1;
        if (l.contains("/DEBUG]") || l.contains("/TRACE]"))
            return 3;
        return 0;
    }

    void poll()
    {
        QFile f(m_path);
        if (!f.exists()) {
            m_status->setText(QObject::tr("Todavia no hay registro: abre el juego una vez."));
            return;
        }
        if (!f.open(QIODevice::ReadOnly))
            return;
        if (f.size() < m_pos) {  // el juego se abrio de nuevo: el archivo empezo otra vez
            m_pos = 0;
            m_lines.clear();
            m_lvl.clear();
            m_rest.clear();
        }
        if (f.size() == m_pos)
            return;
        f.seek(m_pos);
        const QByteArray data = f.readAll();
        m_pos = f.size();
        QString text = m_rest + QString::fromUtf8(data);
        QStringList parts = text.split('\n');
        m_rest = parts.takeLast();  // la ultima linea puede estar incompleta
        for (QString l : parts) {
            if (l.endsWith('\r'))
                l.chop(1);
            const int lv = levelOf(l, m_lvl.isEmpty() ? 0 : m_lvl.last());
            m_lines << l;
            m_lvl << lv;
        }
        while (m_lines.size() > 30000) {
            m_lines.removeFirst();
            m_lvl.removeFirst();
        }
        render();
    }

    void render()
    {
        const QString q = m_search->text().trimmed();
        QStringList spans;
        for (int i = m_lines.size() - 1; i >= 0 && spans.size() < 4000; --i) {
            const int lv = m_lvl.at(i);
            if (!m_show[lv] || (!q.isEmpty() && !m_lines.at(i).contains(q, Qt::CaseInsensitive)))
                continue;
            const char* color = lv == 2 ? "#ff6b6b" : (lv == 1 ? "#ffd166" : (lv == 3 ? "#7b8499" : "#d7dcea"));
            spans << QString("<span style='color:%1'>%2</span>").arg(QString::fromLatin1(color), m_lines.at(i).toHtmlEscaped());
        }
        std::reverse(spans.begin(), spans.end());
        auto* sb = m_view->verticalScrollBar();
        const bool atEnd = m_follow || sb->value() >= sb->maximum() - 4;
        m_view->setHtml("<pre style='margin:0'>" + spans.join("\n") + "</pre>");
        if (atEnd)
            sb->setValue(sb->maximum());
        m_status->setText(QObject::tr("%1 lineas en total, mostrando %2").arg(m_lines.size()).arg(spans.size()));
    }

    void upload()
    {
        if (m_lines.isEmpty())
            return;
        if (QMessageBox::question(this, QObject::tr("Subir registro"),
                                  QObject::tr("Se subira el registro a mclo.gs para compartir un enlace. Puede incluir tu nombre de usuario y rutas. ¿Seguir?")) != QMessageBox::Yes)
            return;
        m_status->setText(QObject::tr("Subiendo..."));
        auto* nam = new QNetworkAccessManager(this);
        QNetworkRequest req(QUrl("https://api.mclo.gs/1/log"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
        QStringList tail = m_lines.mid(qMax(0, int(m_lines.size()) - 20000));
        const QByteArray body = "content=" + QUrl::toPercentEncoding(tail.join("\n"));
        auto* reply = nam->post(req, body);
        connect(reply, &QNetworkReply::finished, this, [this, reply, nam]() {
            const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
            reply->deleteLater();
            nam->deleteLater();
            if (o.value("success").toBool()) {
                const QString url = o.value("url").toString();
                QGuiApplication::clipboard()->setText(url);
                m_status->setText(QObject::tr("Enlace copiado: %1").arg(url));
            } else {
                m_status->setText(QObject::tr("No pude subir el registro."));
            }
        });
    }

    QString m_path, m_rest;
    qint64 m_pos = 0;
    QStringList m_lines;
    QList<int> m_lvl;
    bool m_show[4] = { true, true, true, false };
    bool m_follow = true;
    QLineEdit* m_search = nullptr;
    QTextEdit* m_view = nullptr;
    QLabel* m_status = nullptr;
};

}  // namespace

void BloqueWindow::openWorlds(const QString& id)
{
    if (!APPLICATION->instances()->getInstanceById(id))
        return;
    WorldsDialog dlg(id, this, [this](const QString& instId, const QString& folder) {
        QTimer::singleShot(0, this, [this, instId, folder]() { joinWorld(instId, folder); });
    });
    dlg.exec();
}

void BloqueWindow::openLogs(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    auto* d = new LogDialog(QDir(inst->gameRoot()).filePath("logs/latest.log"), inst->name(), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

// Entrar directo a un mundo (necesita una version de Minecraft que lo permita: 1.20 o mas nueva).
void BloqueWindow::joinWorld(const QString& instId, const QString& folder)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return;
    if (inst->isRunning()) {
        toast(tr("Esa instancia ya esta abierta."));
        return;
    }
    auto target = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(folder, true));
    APPLICATION->launch(inst, LaunchMode::Normal, target);
    toast(tr("Entrando al mundo \"%1\"...").arg(folder));
}

bool BloqueWindow::libraryMatches(const QString& instId) const
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return true;
    if (!m_fLoader.isEmpty() && loaderOfInstance(inst) != m_fLoader)
        return false;
    if (!m_fVersion.isEmpty() && mcVersionOfInstance(inst) != m_fVersion)
        return false;
    if (m_fModpack == 1 && !inst->isManagedPack())
        return false;
    if (m_fModpack == 2 && inst->isManagedPack())
        return false;
    return true;
}

// Muestra solo las tarjetas que cumplen los filtros y las vuelve a acomodar sin huecos.
void BloqueWindow::applyLibraryFilters()
{
    if (!m_libLayout)
        return;
    for (int i = 0; i < m_libLayout->count(); ++i) {
        QWidget* host = m_libLayout->itemAt(i)->widget();
        if (!host)
            continue;
        auto* g = qobject_cast<QGridLayout*>(host->layout());
        if (!g)
            continue;
        QList<QWidget*> cards;
        const QList<QWidget*> kids = host->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        for (QWidget* c : kids) {
            if (!c->property("instId").toString().isEmpty())
                cards << c;
        }
        if (cards.isEmpty())
            continue;
        int cols = host->property("cols").toInt();
        if (cols <= 0) {
            cols = qMax(1, g->columnCount());
            host->setProperty("cols", cols);
        }
        for (QWidget* c : cards)
            g->removeWidget(c);
        int visible = 0;
        for (QWidget* c : cards) {
            const bool ok = libraryMatches(c->property("instId").toString());
            c->setVisible(ok);
            if (ok) {
                g->addWidget(c, visible / cols, visible % cols);
                ++visible;
            }
        }
        if (i > 0) {  // el titulo del grupo (la etiqueta de arriba) se esconde si no queda nada
            if (auto* lab = qobject_cast<QLabel*>(m_libLayout->itemAt(i - 1)->widget()))
                lab->setVisible(visible > 0);
        }
    }
}

void BloqueWindow::addLibraryFilters()
{
    if (!m_libLayout)
        return;
    auto* il = APPLICATION->instances();
    if (il->count() < 2) {
        m_fLoader.clear();
        m_fVersion.clear();
        m_fModpack = 0;
        return;
    }
    QSet<QString> versions;
    for (int i = 0; i < il->count(); ++i) {
        const QString v = mcVersionOfInstance(il->at(i));
        if (!v.isEmpty())
            versions.insert(v);
    }
    QStringList vs = versions.values();
    std::sort(vs.begin(), vs.end(), [](const QString& a, const QString& b) { return QVersionNumber::fromString(a) > QVersionNumber::fromString(b); });
    auto* bar = new QWidget();
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    h->addWidget(new QLabel(tr("Filtrar:"), bar));
    auto* cl = new QComboBox(bar);
    cl->addItem(tr("Todos los cargadores"), QString());
    cl->addItem("Vanilla", "vanilla");
    cl->addItem("Fabric", "fabric");
    cl->addItem("Quilt", "quilt");
    cl->addItem("Forge", "forge");
    cl->addItem("NeoForge", "neoforge");
    cl->setCurrentIndex(qMax(0, cl->findData(m_fLoader)));
    auto* cv = new QComboBox(bar);
    cv->addItem(tr("Todas las versiones"), QString());
    for (const QString& v : vs)
        cv->addItem(v, v);
    cv->setCurrentIndex(qMax(0, cv->findData(m_fVersion)));
    auto* cm = new QComboBox(bar);
    cm->addItem(tr("Con y sin modpack"), 0);
    cm->addItem(tr("Solo modpacks"), 1);
    cm->addItem(tr("Sin modpack"), 2);
    cm->setCurrentIndex(qMax(0, cm->findData(m_fModpack)));
    connect(cl, &QComboBox::activated, this, [this, cl]() {
        m_fLoader = cl->currentData().toString();
        applyLibraryFilters();
    });
    connect(cv, &QComboBox::activated, this, [this, cv]() {
        m_fVersion = cv->currentData().toString();
        applyLibraryFilters();
    });
    connect(cm, &QComboBox::activated, this, [this, cm]() {
        m_fModpack = cm->currentData().toInt();
        applyLibraryFilters();
    });
    h->addWidget(cl);
    h->addWidget(cv);
    h->addWidget(cm);
    auto* cg = new QComboBox(bar);
    cg->addItem(tr("Agrupar: como estaba"), false);
    cg->addItem(tr("Agrupar: mis grupos"), true);
    cg->setCurrentIndex(Sagiri::Config::get().value("custom_groups", false).toBool() ? 1 : 0);
    connect(cg, &QComboBox::activated, this, [this, cg]() {
        Sagiri::Config::get().setValueQuiet("custom_groups", cg->currentData().toBool());
        rebuildLibrary();
    });
    h->addWidget(cg);
    h->addWidget(Sagiri::makeButton(bar, tr("Limpiar"), false, [this]() {
        m_fLoader.clear();
        m_fVersion.clear();
        m_fModpack = 0;
        rebuildLibrary();
    }));
    h->addStretch(1);
    applyCustomGroups();
    m_libLayout->insertWidget(0, bar);
    applyLibraryFilters();
}

// "Volver a jugar": las instancias y los mundos que jugaste hace poco, con boton de jugar.
void BloqueWindow::addHomeSection()
{
    if (!m_libLayout)
        return;
    auto& cfg = Sagiri::Config::get();
    auto* il = APPLICATION->instances();
    QList<QPair<qint64, QString>> recents;
    for (int i = 0; i < il->count(); ++i) {
        const qint64 t = il->at(i)->lastLaunch();
        if (t > 0)
            recents.append(qMakePair(t, il->at(i)->id()));
    }
    if (recents.isEmpty())
        return;
    std::sort(recents.begin(), recents.end(), [](const QPair<qint64, QString>& a, const QPair<qint64, QString>& b) { return a.first > b.first; });
    auto* box = new QWidget();
    auto* v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 6);
    v->setSpacing(8);
    auto* head = new QHBoxLayout();
    head->addWidget(new QLabel(tr("<h3>Volver a jugar</h3>"), box), 1);
    const bool hidden = cfg.value("home_hide", false).toBool();
    head->addWidget(Sagiri::makeButton(box, hidden ? tr("Mostrar") : tr("Ocultar"), false, [this, hidden]() {
        Sagiri::Config::get().setValueQuiet("home_hide", !hidden);
        rebuildLibrary();
    }));
    v->addLayout(head);
    if (!hidden) {
        auto* row = new QHBoxLayout();
        row->setSpacing(10);
        int n = 0;
        for (const auto& r : recents) {
            if (n >= 4)
                break;
            auto* inst = il->getInstanceById(r.second);
            if (!inst)
                continue;
            auto* c = new Sagiri::GlassFrame(box);
            c->setObjectName("card");
            c->setProperty("frameAccent", true);
            c->setFixedHeight(76);
            auto* ch = new QHBoxLayout(c);
            ch->setContentsMargins(10, 8, 10, 8);
            ch->setSpacing(10);
            auto* ic = new QLabel(c);
            ic->setFixedSize(52, 52);
            ic->setPixmap(Sagiri::roundedPixmap(APPLICATION->icons()->getIcon(inst->iconKey()).pixmap(256, 256), 52, 52, 10));
            ch->addWidget(ic);
            auto* col = new QVBoxLayout();
            col->setSpacing(2);
            const QFontMetrics fm(c->font());
            col->addWidget(new QLabel(QString("<b>%1</b>").arg(fm.elidedText(inst->name(), Qt::ElideRight, 130).toHtmlEscaped()), c));
            auto* ago = new QLabel(agoText(r.first), c);
            ago->setStyleSheet("color:#9aa7c7;");
            col->addWidget(ago);
            ch->addLayout(col, 1);
            const QString iid = r.second;
            ch->addWidget(Sagiri::makeButton(c, tr("Jugar"), true, [this, iid]() { launch(iid); }, "play"));
            row->addWidget(c, 1);
            ++n;
        }
        v->addLayout(row);
        // mundos recientes de las instancias que mas jugaste
        struct W {
            QString inst, folder, name, instName;
            qint64 t;
            QString icon;
        };
        QList<W> worlds;
        for (int k = 0; k < recents.size() && k < 3; ++k) {
            auto* inst = il->getInstanceById(recents.at(k).second);
            if (!inst)
                continue;
            const QFileInfoList dirs = QDir(QDir(inst->gameRoot()).filePath("saves")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo& fi : dirs) {
                const QFileInfo lvl(QDir(fi.absoluteFilePath()).filePath("level.dat"));
                if (!lvl.exists())
                    continue;
                W w;
                w.inst = inst->id();
                w.instName = inst->name();
                w.folder = fi.fileName();
                w.t = lvl.lastModified().toMSecsSinceEpoch();
                const QString ico = QDir(fi.absoluteFilePath()).filePath("icon.png");
                w.icon = QFileInfo::exists(ico) ? ico : QString();
                worlds.append(w);
            }
        }
        std::sort(worlds.begin(), worlds.end(), [](const W& a, const W& b) { return a.t > b.t; });
        if (!worlds.isEmpty()) {
            auto* wrow = new QHBoxLayout();
            wrow->setSpacing(10);
            int wn = 0;
            for (const W& w : worlds) {
                if (wn >= 4)
                    break;
                auto* c = new Sagiri::GlassFrame(box);
                c->setObjectName("card");
                c->setFixedHeight(76);
                auto* ch = new QHBoxLayout(c);
                ch->setContentsMargins(10, 8, 10, 8);
                ch->setSpacing(10);
                auto* ic = new QLabel(c);
                ic->setFixedSize(52, 52);
                ic->setAlignment(Qt::AlignCenter);
                ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
                const QPixmap pm(w.icon);
                if (!w.icon.isEmpty() && !pm.isNull())
                    ic->setPixmap(Sagiri::roundedPixmap(pm, 52, 52, 10));
                else
                    ic->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 24).pixmap(24, 24));
                ch->addWidget(ic);
                auto* col = new QVBoxLayout();
                col->setSpacing(2);
                const QFontMetrics fm(c->font());
                col->addWidget(new QLabel(QString("<b>%1</b>").arg(fm.elidedText(w.folder, Qt::ElideRight, 130).toHtmlEscaped()), c));
                auto* sub = new QLabel(fm.elidedText(w.instName + " · " + agoText(w.t), Qt::ElideRight, 150), c);
                sub->setStyleSheet("color:#9aa7c7;");
                col->addWidget(sub);
                ch->addLayout(col, 1);
                const QString iid = w.inst, fol = w.folder;
                ch->addWidget(Sagiri::makeButton(c, tr("Jugar"), false, [this, iid, fol]() { joinWorld(iid, fol); }));
                wrow->addWidget(c, 1);
                ++wn;
            }
            while (wn < 4) {  // relleno para que las tarjetas mantengan el mismo ancho
                wrow->addStretch(1);
                ++wn;
            }
            v->addLayout(wrow);
        }
    }
    m_libLayout->insertWidget(0, box);
}

// ------------------------------------------------------------------ ajustes de la instancia (y globales), grupos y exportar
namespace {

// Ajustes de Java, memoria, ventana y comandos. Con una instancia: se pueden sobrescribir los ajustes globales.
// Sin instancia (id vacio): son los ajustes globales.
class InstanceSettingsDialog : public QDialog {
   public:
    InstanceSettingsDialog(const QString& instId, QWidget* parent) : QDialog(parent), m_id(instId)
    {
        m_inst = instId.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(instId);
        if (m_inst) {
            auto sp = m_inst->settings();
            m_get = [sp](const QString& k) { return sp->get(k); };
            m_set = [sp](const QString& k, const QVariant& v) { sp->set(k, v); };
        } else {
            auto sp = APPLICATION->settings();
            m_get = [sp](const QString& k) { return sp->get(k); };
            m_set = [sp](const QString& k, const QVariant& v) { sp->set(k, v); };
        }
        const bool inst = m_inst != nullptr;
        setWindowTitle(inst ? QObject::tr("Ajustes de %1").arg(m_inst->name()) : QObject::tr("Ajustes globales de Java y juego"));
        resize(780, 620);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(10);
        auto* tabsRow = new QHBoxLayout();
        auto* group = new QButtonGroup(this);
        group->setExclusive(true);
        auto* stack = new QStackedWidget(this);
        auto addPage = [&](const QString& title) {
            auto* page = new QWidget();
            auto* v = new QVBoxLayout(page);
            v->setContentsMargins(0, 8, 0, 0);
            v->setSpacing(10);
            const int index = stack->addWidget(page);
            auto* b = new QPushButton(title, this);
            b->setCheckable(true);
            b->setProperty("seg", true);
            group->addButton(b);
            tabsRow->addWidget(b);
            connect(b, &QPushButton::clicked, this, [stack, index]() { stack->setCurrentIndex(index); });
            if (index == 0)
                b->setChecked(true);
            return v;
        };
        // guarda un grupo de controles con su casilla "usar ajustes propios" (solo en instancias)
        auto overrideBox = [&](QVBoxLayout* v, const QString& text, const QString& key, const QList<QWidget*>& controls) -> QCheckBox* {
            if (!inst) {
                for (QWidget* w : controls)
                    w->setEnabled(true);
                return nullptr;
            }
            auto* cb = new Sagiri::UiCheckBox(text, this);
            cb->setChecked(m_get(key).toBool());
            for (QWidget* w : controls)
                w->setEnabled(cb->isChecked());
            connect(cb, &QCheckBox::toggled, this, [controls](bool on) {
                for (QWidget* w : controls)
                    w->setEnabled(on);
            });
            v->addWidget(cb);
            return cb;
        };
        auto note = [&](QVBoxLayout* v, const QString& text) {
            auto* l = new QLabel(text, this);
            l->setWordWrap(true);
            l->setStyleSheet("color:#9aa7c7;");
            v->addWidget(l);
        };

        // ---- General (solo instancias)
        if (inst) {
            auto* v = addPage(QObject::tr("General"));
            auto* form = new QFormLayout();
            form->setSpacing(10);
            m_name = new QLineEdit(m_inst->name(), this);
            form->addRow(QObject::tr("Nombre"), m_name);
            m_group = new QComboBox(this);
            m_group->setEditable(true);
            m_group->addItem(QString());
            m_group->addItems(APPLICATION->instances()->getGroups());
            m_group->setCurrentText(APPLICATION->instances()->getInstanceGroup(m_id));
            form->addRow(QObject::tr("Grupo"), m_group);
            auto* iconBtn = Sagiri::makeButton(this, QObject::tr("Cambiar icono..."), false, [this]() {
                IconPickerDialog dlg(this);
                dlg.execWithSelection(m_inst->iconKey());
                if (dlg.result() == QDialog::Accepted)
                    m_inst->setIconKey(dlg.selectedIconKey);
            });
            form->addRow(QObject::tr("Icono"), iconBtn);
            v->addLayout(form);
            // versiones
            auto* pp = m_inst->getPackProfile();
            const QString curMc = pp ? pp->getComponentVersion("net.minecraft") : QString();
            m_loaderUid = QString();
            for (const char* uid : { "net.fabricmc.fabric-loader", "org.quiltmc.quilt-loader", "net.neoforged", "net.minecraftforge" }) {
                if (pp && !pp->getComponentVersion(uid).isEmpty()) {
                    m_loaderUid = QString::fromLatin1(uid);
                    break;
                }
            }
            m_curLoaderVersion = m_loaderUid.isEmpty() ? QString() : pp->getComponentVersion(m_loaderUid);
            m_curMc = curMc;
            auto* vform = new QFormLayout();
            vform->setSpacing(10);
            m_mc = new QComboBox(this);
            m_mc->setMinimumWidth(260);
            m_snap = new Sagiri::UiCheckBox(QObject::tr("Incluir snapshots"), this);
            auto* mcRow = new QHBoxLayout();
            mcRow->addWidget(m_mc, 1);
            mcRow->addWidget(m_snap);
            vform->addRow(QObject::tr("Version de Minecraft"), mcRow);
            if (!m_loaderUid.isEmpty()) {
                m_loader = new QComboBox(this);
                vform->addRow(QObject::tr("Version del cargador"), m_loader);
            }
            v->addLayout(vform);
            note(v, QObject::tr("Cambiar la version puede romper mods y mundos: haz antes una copia (menu de la instancia > Duplicar). Se aplica la proxima vez que abras el juego."));
            v->addStretch(1);
            auto refillMc = [this]() {
                fillVersions("net.minecraft", m_mc, m_curMc, [this](const BaseVersion::Ptr& bv) { return m_snap->isChecked() || bv->typeString() == "release"; });
            };
            auto refillLoader = [this]() {
                if (!m_loader)
                    return;
                const QString mcSel = m_mc->currentData().toString();
                const QString uid = m_loaderUid;
                fillVersions(uid, m_loader, m_curLoaderVersion, [uid, mcSel](const BaseVersion::Ptr& bv) {
                    if (uid != "net.minecraftforge" && uid != "net.neoforged")
                        return true;
                    auto mv = std::dynamic_pointer_cast<Meta::Version>(bv);
                    if (!mv)
                        return true;
                    for (const auto& r : mv->requiredSet()) {
                        if (r.uid == "net.minecraft")
                            return r.equalsVersion == mcSel;
                    }
                    return true;
                });
            };
            connect(m_snap, &QCheckBox::toggled, this, [refillMc]() { refillMc(); });
            connect(m_mc, &QComboBox::activated, this, [refillLoader]() { refillLoader(); });
            refillMc();
            refillLoader();
        }

        // ---- Java y memoria
        {
            auto* v = addPage(QObject::tr("Java y memoria"));
            if (!inst)
                note(v, QObject::tr("Estos ajustes valen para todas las instancias que no tengan los suyos propios."));
            auto* javaBox = new QWidget(this);
            auto* jf = new QFormLayout(javaBox);
            jf->setContentsMargins(0, 0, 0, 0);
            m_javaPath = new QLineEdit(m_get("JavaPath").toString(), this);
            m_javaPath->setPlaceholderText(QObject::tr("Vacio = Java automatico"));
            auto* pathRow = new QHBoxLayout();
            pathRow->addWidget(m_javaPath, 1);
            auto* browse = Sagiri::makeButton(this, QObject::tr("Buscar..."), false, [this]() {
                const QString f = QFileDialog::getOpenFileName(this, QObject::tr("Elegir Java"), QString(), QObject::tr("Java") + " (java.exe javaw.exe java);;" + QObject::tr("Todos") + " (*)");
                if (!f.isEmpty())
                    m_javaPath->setText(f);
            });
            pathRow->addWidget(browse);
            jf->addRow(QObject::tr("Ruta de Java"), pathRow);
            m_ovJava = overrideBox(v, QObject::tr("Usar otra ruta de Java en esta instancia"), "OverrideJavaLocation", { m_javaPath, browse });
            v->addWidget(javaBox);
            auto* argsBox = new QWidget(this);
            auto* af = new QFormLayout(argsBox);
            af->setContentsMargins(0, 0, 0, 0);
            m_jvmArgs = new QLineEdit(m_get("JvmArgs").toString(), this);
            af->addRow(QObject::tr("Argumentos de Java"), m_jvmArgs);
            m_ovArgs = overrideBox(v, QObject::tr("Usar argumentos de Java propios en esta instancia"), "OverrideJavaArgs", { m_jvmArgs });
            v->addWidget(argsBox);
            auto* memBox = new QWidget(this);
            auto* mf = new QFormLayout(memBox);
            mf->setContentsMargins(0, 0, 0, 0);
            m_minMem = new QSpinBox(this);
            m_minMem->setRange(128, 131072);
            m_minMem->setSingleStep(256);
            m_minMem->setSuffix(" MB");
            m_minMem->setValue(m_get("MinMemAlloc").toInt());
            m_maxMem = new QSpinBox(this);
            m_maxMem->setRange(256, 131072);
            m_maxMem->setSingleStep(256);
            m_maxMem->setSuffix(" MB");
            m_maxMem->setValue(m_get("MaxMemAlloc").toInt());
            mf->addRow(QObject::tr("Memoria minima"), m_minMem);
            mf->addRow(QObject::tr("Memoria maxima"), m_maxMem);
            m_ovMem = overrideBox(v, QObject::tr("Usar memoria propia en esta instancia"), "OverrideMemory", { m_minMem, m_maxMem });
            v->addWidget(memBox);
            v->addStretch(1);
        }

        // ---- Ventana
        {
            auto* v = addPage(QObject::tr("Ventana"));
            auto* winBox = new QWidget(this);
            auto* wf = new QFormLayout(winBox);
            wf->setContentsMargins(0, 0, 0, 0);
            m_maximized = new Sagiri::UiCheckBox(QObject::tr("Abrir el juego maximizado"), this);
            m_maximized->setChecked(m_get("LaunchMaximized").toBool());
            m_winW = new QSpinBox(this);
            m_winW->setRange(320, 16384);
            m_winW->setValue(m_get("MinecraftWinWidth").toInt());
            m_winH = new QSpinBox(this);
            m_winH->setRange(240, 16384);
            m_winH->setValue(m_get("MinecraftWinHeight").toInt());
            wf->addRow(m_maximized);
            wf->addRow(QObject::tr("Ancho"), m_winW);
            wf->addRow(QObject::tr("Alto"), m_winH);
            m_ovWin = overrideBox(v, QObject::tr("Usar tamano de ventana propio en esta instancia"), "OverrideWindow", { m_maximized, m_winW, m_winH });
            v->addWidget(winBox);
            v->addStretch(1);
        }

        // ---- Comandos
        {
            auto* v = addPage(QObject::tr("Comandos"));
            note(v, QObject::tr("Programas que se ejecutan antes de abrir el juego, alrededor de Java o al cerrar. Solo si sabes lo que haces."));
            auto* cmdBox = new QWidget(this);
            auto* cf = new QFormLayout(cmdBox);
            cf->setContentsMargins(0, 0, 0, 0);
            m_pre = new QLineEdit(m_get("PreLaunchCommand").toString(), this);
            m_wrap = new QLineEdit(m_get("WrapperCommand").toString(), this);
            m_post = new QLineEdit(m_get("PostExitCommand").toString(), this);
            cf->addRow(QObject::tr("Antes de jugar"), m_pre);
            cf->addRow(QObject::tr("Comando envoltorio"), m_wrap);
            cf->addRow(QObject::tr("Despues de cerrar"), m_post);
            m_ovCmd = overrideBox(v, QObject::tr("Usar comandos propios en esta instancia"), "OverrideCommands", { m_pre, m_wrap, m_post });
            v->addWidget(cmdBox);
            v->addStretch(1);
        }

        tabsRow->addStretch(1);
        root->addLayout(tabsRow);
        root->addWidget(stack, 1);
        auto* bottom = new QHBoxLayout();
        bottom->addStretch(1);
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Cancelar"), false, [this]() { reject(); }));
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Guardar"), true, [this]() {
            if (save())
                accept();
        }, "check"));
        root->addLayout(bottom);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
    }

   private:
    // llena una lista de versiones desde los metadatos de Prism (se descargan si hace falta)
    void fillVersions(const QString& uid, QComboBox* combo, const QString& current, const std::function<bool(const BaseVersion::Ptr&)>& accept)
    {
        auto list = APPLICATION->metadataIndex()->get(uid);
        if (!list) {
            combo->clear();
            if (!current.isEmpty())
                combo->addItem(current, current);
            return;
        }
        auto fill = [list, combo, current, accept]() {
            QPointer<QComboBox> guard(combo);
            if (!guard)
                return;
            guard->clear();
            for (int i = 0; i < list->count(); ++i) {
                const BaseVersion::Ptr bv = list->at(i);
                if (!accept(bv))
                    continue;
                const QString d = bv->descriptor();
                const QString t = bv->typeString();
                guard->addItem(t.isEmpty() || t == "release" ? d : d + " (" + t + ")", d);
            }
            int idx = guard->findData(current);
            if (idx < 0 && !current.isEmpty()) {
                guard->insertItem(0, current + " (actual)", current);
                idx = 0;
            }
            guard->setCurrentIndex(qMax(0, idx));
        };
        if (list->isLoaded()) {
            fill();
            return;
        }
        auto task = list->getLoadTask();
        if (!task) {
            fill();
            return;
        }
        QObject::connect(task.get(), &Task::succeeded, combo, [fill, task]() { fill(); });
        QObject::connect(task.get(), &Task::failed, combo, [fill, task](const QString&) { fill(); });
        task->start();
    }

    bool save()
    {
        const bool inst = m_inst != nullptr;
        if (inst) {
            const QString newMc = m_mc ? m_mc->currentData().toString() : m_curMc;
            const QString newLoader = m_loader ? m_loader->currentData().toString() : m_curLoaderVersion;
            const bool versionChanged = (newMc != m_curMc && !newMc.isEmpty()) || (newLoader != m_curLoaderVersion && !newLoader.isEmpty());
            if (versionChanged) {
                if (m_inst->isRunning()) {
                    QMessageBox::warning(this, QObject::tr("Ajustes"), QObject::tr("Cierra el juego antes de cambiar la version."));
                    return false;
                }
                if (QMessageBox::question(this, QObject::tr("Cambiar version"), QObject::tr("Vas a cambiar la version del juego o del cargador. Los mods y mundos pueden dejar de funcionar. ¿Seguir?")) != QMessageBox::Yes)
                    return false;
                if (auto* pp = m_inst->getPackProfile()) {
                    if (!newMc.isEmpty() && newMc != m_curMc)
                        pp->setComponentVersion("net.minecraft", newMc);
                    if (!m_loaderUid.isEmpty() && !newLoader.isEmpty() && newLoader != m_curLoaderVersion)
                        pp->setComponentVersion(m_loaderUid, newLoader);
                    pp->resolve(Net::Mode::Online);
                }
            }
            const QString name = m_name->text().trimmed();
            if (!name.isEmpty() && name != m_inst->name())
                m_inst->setName(name);
            APPLICATION->instances()->setInstanceGroup(m_id, m_group->currentText().trimmed());
        }
        auto put = [&](QCheckBox* ov, const QString& ovKey, const std::function<void()>& writeValues) {
            if (inst) {
                m_set(ovKey, ov && ov->isChecked());
                if (ov && ov->isChecked())
                    writeValues();
            } else {
                writeValues();
            }
        };
        put(m_ovJava, "OverrideJavaLocation", [&]() { m_set("JavaPath", m_javaPath->text().trimmed()); });
        put(m_ovArgs, "OverrideJavaArgs", [&]() { m_set("JvmArgs", m_jvmArgs->text()); });
        put(m_ovMem, "OverrideMemory", [&]() {
            const int mn = qMin(m_minMem->value(), m_maxMem->value());
            m_set("MinMemAlloc", mn);
            m_set("MaxMemAlloc", m_maxMem->value());
        });
        put(m_ovWin, "OverrideWindow", [&]() {
            m_set("LaunchMaximized", m_maximized->isChecked());
            m_set("MinecraftWinWidth", m_winW->value());
            m_set("MinecraftWinHeight", m_winH->value());
        });
        put(m_ovCmd, "OverrideCommands", [&]() {
            m_set("PreLaunchCommand", m_pre->text());
            m_set("WrapperCommand", m_wrap->text());
            m_set("PostExitCommand", m_post->text());
        });
        return true;
    }

    QString m_id, m_loaderUid, m_curMc, m_curLoaderVersion;
    MinecraftInstance* m_inst = nullptr;
    std::function<QVariant(const QString&)> m_get;
    std::function<void(const QString&, const QVariant&)> m_set;
    QLineEdit *m_name = nullptr, *m_javaPath = nullptr, *m_jvmArgs = nullptr, *m_pre = nullptr, *m_wrap = nullptr, *m_post = nullptr;
    QComboBox *m_group = nullptr, *m_mc = nullptr, *m_loader = nullptr;
    QCheckBox *m_snap = nullptr, *m_maximized = nullptr, *m_ovJava = nullptr, *m_ovArgs = nullptr, *m_ovMem = nullptr, *m_ovWin = nullptr, *m_ovCmd = nullptr;
    QSpinBox *m_minMem = nullptr, *m_maxMem = nullptr, *m_winW = nullptr, *m_winH = nullptr;
};

}  // namespace

void BloqueWindow::openInstanceSettings(const QString& id)
{
    if (!id.isEmpty() && !APPLICATION->instances()->getInstanceById(id))
        return;
    InstanceSettingsDialog dlg(id, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    refresh();
    if (!id.isEmpty() && m_curInst == id)
        m_instPage->setInstance(id);
    toast(id.isEmpty() ? tr("Ajustes globales guardados.") : tr("Ajustes de la instancia guardados."));
}

void BloqueWindow::moveToGroup(const QString& id, const QString& group)
{
    APPLICATION->instances()->setInstanceGroup(id, group);
    rebuildLibrary();
    toast(group.isEmpty() ? tr("Instancia fuera de grupos.") : tr("Movida al grupo \"%1\".").arg(group));
}

// Con "Agrupar: mis grupos" las tarjetas se ordenan en secciones segun el grupo de cada instancia.
void BloqueWindow::applyCustomGroups()
{
    if (!m_libLayout || !Sagiri::Config::get().value("custom_groups", false).toBool())
        return;
    QList<QWidget*> cards, hosts, titles;
    int firstIdx = -1, cols = 4;
    for (int i = 0; i < m_libLayout->count(); ++i) {
        QWidget* host = m_libLayout->itemAt(i)->widget();
        auto* g = host ? qobject_cast<QGridLayout*>(host->layout()) : nullptr;
        if (!g)
            continue;
        bool has = false;
        const QList<QWidget*> kids = host->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        for (QWidget* c : kids) {
            if (!c->property("instId").toString().isEmpty()) {
                cards << c;
                has = true;
            }
        }
        if (!has)
            continue;
        hosts << host;
        cols = qMax(cols, g->columnCount());
        int start = i;
        if (i > 0) {
            if (auto* lab = qobject_cast<QLabel*>(m_libLayout->itemAt(i - 1)->widget())) {
                titles << lab;
                start = i - 1;
            }
        }
        if (firstIdx < 0)
            firstIdx = start;
    }
    if (cards.isEmpty() || firstIdx < 0)
        return;
    auto* il = APPLICATION->instances();
    QMap<QString, QList<QWidget*>> byGroup;
    for (QWidget* c : cards)
        byGroup[il->getInstanceGroup(c->property("instId").toString())].append(c);
    for (QWidget* w : hosts)
        m_libLayout->removeWidget(w);
    for (QWidget* w : titles)
        m_libLayout->removeWidget(w);
    QStringList order = byGroup.keys();
    order.removeAll(QString());
    std::sort(order.begin(), order.end(), [](const QString& a, const QString& b) { return a.toLower() < b.toLower(); });
    if (byGroup.contains(QString()))
        order << QString();  // "Sin grupo" al final
    int at = firstIdx;
    for (const QString& gname : order) {
        const QList<QWidget*> list = byGroup.value(gname);
        auto* header = new QWidget();
        auto* hl = new QHBoxLayout(header);
        hl->setContentsMargins(0, 6, 0, 0);
        hl->addWidget(new QLabel(QString("<h3>%1 <span style='color:#9aa7c7'>(%2)</span></h3>").arg(gname.isEmpty() ? tr("Sin grupo") : gname.toHtmlEscaped()).arg(list.size()), header), 1);
        if (!gname.isEmpty()) {
            hl->addWidget(Sagiri::makeButton(header, tr("Renombrar"), false, [this, gname]() {
                bool ok = false;
                const QString nn = QInputDialog::getText(this, tr("Renombrar grupo"), tr("Nombre nuevo:"), QLineEdit::Normal, gname, &ok).trimmed();
                if (ok && !nn.isEmpty() && nn != gname) {
                    APPLICATION->instances()->renameGroup(gname, nn);
                    rebuildLibrary();
                }
            }));
            hl->addWidget(Sagiri::makeButton(header, tr("Quitar grupo"), false, [this, gname]() {
                APPLICATION->instances()->deleteGroup(gname);
                rebuildLibrary();
            }));
        }
        auto* host = new QWidget();
        auto* grid = new QGridLayout(host);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(12);
        grid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        host->setProperty("cols", cols);
        int n = 0;
        for (QWidget* c : list) {
            c->setParent(host);
            grid->addWidget(c, n / cols, n % cols);
            c->show();
            ++n;
        }
        m_libLayout->insertWidget(at++, header);
        m_libLayout->insertWidget(at++, host);
    }
    for (QWidget* w : hosts)
        w->deleteLater();
    for (QWidget* w : titles)
        w->deleteLater();
}

// Exportar la instancia como modpack de Modrinth (.mrpack)
void BloqueWindow::exportMrpack(const QString& id)
{
    auto* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;
    auto sp = inst->settings();
    QDialog d(this);
    d.setWindowTitle(tr("Exportar %1").arg(inst->name()));
    d.resize(520, 330);
    auto* v = new QVBoxLayout(&d);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);
    v->addWidget(new QLabel(tr("<h3>Exportar como modpack (.mrpack)</h3>"), &d));
    auto* form = new QFormLayout();
    form->setSpacing(10);
    const QString savedName = sp->get("ExportName").toString();
    auto* name = new QLineEdit(savedName.isEmpty() ? inst->name() : savedName, &d);
    auto* version = new QLineEdit(sp->get("ExportVersion").toString(), &d);
    auto* summary = new QLineEdit(sp->get("ExportSummary").toString(), &d);
    form->addRow(tr("Nombre"), name);
    form->addRow(tr("Version del pack"), version);
    form->addRow(tr("Descripcion"), summary);
    v->addLayout(form);
    auto* optional = new Sagiri::UiCheckBox(tr("Incluir los mods desactivados como opcionales"), &d);
    optional->setChecked(sp->get("ExportOptionalFiles").toBool());
    v->addWidget(optional);
    auto* info = new QLabel(tr("Se incluyen mods, configuraciones, texturas, shaders y opciones. No se incluyen mundos, registros ni capturas."), &d);
    info->setWordWrap(true);
    info->setStyleSheet("color:#9aa7c7;");
    v->addWidget(info);
    v->addStretch(1);
    auto* bottom = new QHBoxLayout();
    bottom->addStretch(1);
    bottom->addWidget(Sagiri::makeButton(&d, tr("Cancelar"), false, [&d]() { d.reject(); }));
    bottom->addWidget(Sagiri::makeButton(&d, tr("Exportar"), true, [&d, name]() {
        if (!name->text().trimmed().isEmpty())
            d.accept();
    }, "download"));
    v->addLayout(bottom);
    for (auto* b : d.findChildren<QPushButton*>()) {
        b->setAutoDefault(false);
        b->setDefault(false);
    }
    if (d.exec() != QDialog::Accepted)
        return;
    const QString packName = name->text().trimmed();
    const QString packVersion = version->text().trimmed().isEmpty() ? QString("1.0.0") : version->text().trimmed();
    sp->set("ExportName", packName);
    sp->set("ExportVersion", packVersion);
    sp->set("ExportSummary", summary->text());
    sp->set("ExportOptionalFiles", optional->isChecked());
    QString safe = packName;
    safe.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString out = QFileDialog::getSaveFileName(this, tr("Guardar modpack"), QDir(docs).filePath(safe + ".mrpack"), tr("Modpack de Modrinth") + " (*.mrpack)");
    if (out.isEmpty())
        return;
    if (!out.endsWith(".mrpack", Qt::CaseInsensitive))
        out += ".mrpack";
    // solo se incluyen las carpetas utiles; todo lo demas (mundos, registros, capturas...) se deja fuera
    const QString root = QDir(inst->gameRoot()).absolutePath() + "/";
    auto filter = [root](const QFileInfo& fi) {
        QString rel = fi.absoluteFilePath();
        if (rel.startsWith(root))
            rel = rel.mid(root.size());
        if (rel.isEmpty())
            return false;
        static const QStringList allowed = { "mods", "config", "resourcepacks", "shaderpacks", "scripts", "kubejs", "defaultconfigs", "datapacks", "options.txt", "optionsof.txt", "servers.dat" };
        return !allowed.contains(rel.section('/', 0, 0));
    };
    auto* task = new ModrinthPackExportTask(packName, packVersion, summary->text(), optional->isChecked(), inst, out, filter);
    auto& hub = Sagiri::Downloads::get();
    const int hubId = hub.begin(tr("Exportando %1").arg(packName), tr("Creando el modpack..."));
    go(PageDownloads);
    connect(task, &Task::progress, this, [hubId](qint64 a, qint64 b) { Sagiri::Downloads::get().update(hubId, a, b); });
    connect(task, &Task::status, this, [hubId](const QString& s) { Sagiri::Downloads::get().update(hubId, -1, -1, s); });
    connect(task, &Task::succeeded, this, [hubId, out]() { Sagiri::Downloads::get().finish(hubId, true, tr("Guardado en %1").arg(QDir::toNativeSeparators(out))); });
    connect(task, &Task::failed, this, [hubId](const QString& reason) { Sagiri::Downloads::get().finish(hubId, false, reason); });
    connect(task, &Task::succeeded, task, &QObject::deleteLater);
    connect(task, &Task::failed, task, &QObject::deleteLater);
    connect(task, &Task::aborted, task, &QObject::deleteLater);
    task->start();
}

// ------------------------------------------------------------------ tanda 4: detalle de proyectos, servidores y dependencias
namespace {

QString mdBody(QString body)  // las imagenes del markdown no se pueden mostrar: se quitan y se dejan los enlaces
{
    body.replace(QRegularExpression("!\\[[^\\]]*\\]\\([^)]*\\)"), QString());
    body.replace(QRegularExpression("<img[^>]*>"), QString());
    return body;
}

// ---- Pagina de detalle de un proyecto (completa con Modrinth, basica con CurseForge) y selector de versiones
class ProjectDialog : public QDialog {
   public:
    struct Options {
        QString source, id, type, mc, loader, currentVersionId;
        bool replaceMode = false;
        std::function<void(const QJsonObject&, const std::function<void(bool)>&)> installVersion;
        std::function<void(const QString&)> installLatest;
        std::function<void(const QString&, const QString&)> openOther;
    };

    ProjectDialog(const Options& o, QWidget* parent) : QDialog(parent), m_o(o)
    {
        setWindowTitle(QObject::tr("Proyecto"));
        resize(920, 700);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(10);
        auto* head = new QHBoxLayout();
        head->setSpacing(14);
        m_icon = new QLabel(this);
        m_icon->setFixedSize(84, 84);
        m_icon->setAlignment(Qt::AlignCenter);
        m_icon->setPixmap(Sagiri::icon("box", QColor(255, 255, 255, 150), 40).pixmap(40, 40));
        m_icon->setStyleSheet("background:rgba(255,255,255,0.06);border-radius:16px;");
        head->addWidget(m_icon, 0, Qt::AlignTop);
        auto* col = new QVBoxLayout();
        m_title = new QLabel(QObject::tr("Cargando..."), this);
        m_title->setStyleSheet("font-size:20px;font-weight:700;");
        m_title->setWordWrap(true);
        m_desc = new QLabel(this);
        m_desc->setWordWrap(true);
        m_desc->setStyleSheet("color:#b9c2da;");
        m_stats = new QLabel(this);
        m_stats->setStyleSheet("color:#9aa7c7;");
        m_stats->setWordWrap(true);
        col->addWidget(m_title);
        col->addWidget(m_desc);
        col->addWidget(m_stats);
        head->addLayout(col, 1);
        auto* btns = new QVBoxLayout();
        if (!m_o.replaceMode && m_o.installLatest)
            btns->addWidget(Sagiri::makeButton(this, QObject::tr("Instalar"), true, [this]() { m_o.installLatest(m_titleText); }, "download"));
        btns->addWidget(Sagiri::makeButton(this, QObject::tr("Abrir en la web"), false, [this]() {
            if (!m_webUrl.isEmpty())
                QDesktopServices::openUrl(QUrl(m_webUrl));
        }, "store"));
        btns->addStretch(1);
        head->addLayout(btns);
        root->addLayout(head);

        auto* tabsRow = new QHBoxLayout();
        auto* group = new QButtonGroup(this);
        group->setExclusive(true);
        m_stack = new QStackedWidget(this);
        auto addTab = [&](const QString& title, QWidget* page) {
            const int index = m_stack->addWidget(page);
            auto* b = new QPushButton(title, this);
            b->setCheckable(true);
            b->setProperty("seg", true);
            group->addButton(b);
            tabsRow->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, index]() { m_stack->setCurrentIndex(index); });
            m_tabButtons << b;
            return b;
        };
        m_body = new QTextBrowser(this);
        m_body->setOpenExternalLinks(true);
        addTab(QObject::tr("Descripcion"), m_body)->setChecked(true);
        auto* galleryHost = new QWidget();
        m_gallery = new QGridLayout(galleryHost);
        m_gallery->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_gallery->setSpacing(10);
        auto* gScroll = new QScrollArea(this);
        gScroll->setWidgetResizable(true);
        gScroll->setFrameShape(QFrame::NoFrame);
        gScroll->setWidget(galleryHost);
        addTab(QObject::tr("Galeria"), gScroll);
        auto* verPage = new QWidget();
        auto* vv = new QVBoxLayout(verPage);
        vv->setContentsMargins(0, 8, 0, 0);
        auto* filterRow = new QHBoxLayout();
        m_compat = new Sagiri::UiCheckBox(QObject::tr("Solo las compatibles con mi instancia"), this);
        m_compat->setChecked(!m_o.mc.isEmpty());
        m_compat->setVisible(!m_o.mc.isEmpty());
        connect(m_compat, &QCheckBox::toggled, this, [this]() { fillVersions(); });
        filterRow->addWidget(m_compat);
        filterRow->addStretch(1);
        vv->addLayout(filterRow);
        auto* verHost = new QWidget();
        m_verList = new QVBoxLayout(verHost);
        m_verList->setContentsMargins(0, 0, 4, 0);
        m_verList->setSpacing(8);
        auto* vScroll = new QScrollArea(this);
        vScroll->setWidgetResizable(true);
        vScroll->setFrameShape(QFrame::NoFrame);
        vScroll->setWidget(verHost);
        vv->addWidget(vScroll, 1);
        addTab(QObject::tr("Versiones"), verPage);
        auto* depHost = new QWidget();
        m_depList = new QVBoxLayout(depHost);
        m_depList->setContentsMargins(0, 8, 4, 0);
        m_depList->setSpacing(8);
        auto* dScroll = new QScrollArea(this);
        dScroll->setWidgetResizable(true);
        dScroll->setFrameShape(QFrame::NoFrame);
        dScroll->setWidget(depHost);
        addTab(QObject::tr("Dependencias"), dScroll);
        tabsRow->addStretch(1);
        auto* bottom = new QHBoxLayout();
        bottom->addStretch(1);
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Cerrar"), false, [this]() { accept(); }));
        if (!m_o.replaceMode)
            root->addLayout(tabsRow);
        root->addWidget(m_stack, 1);
        root->addLayout(bottom);
        if (m_o.replaceMode) {
            m_stack->setCurrentIndex(2);
            setWindowTitle(QObject::tr("Elegir otra version"));
        }
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
        if (m_o.source == "curseforge")
            loadCurseForge();
        else
            loadModrinth();
    }

   private:
    // ---- Modrinth
    void loadModrinth()
    {
        Http::get().json(QUrl("https://api.modrinth.com/v2/project/" + m_o.id), this, [this](const QJsonDocument& d) {
            const QJsonObject p = d.object();
            if (p.isEmpty()) {
                m_title->setText(QObject::tr("No pude cargar el proyecto (revisa tu conexion)."));
                return;
            }
            m_titleText = p.value("title").toString();
            m_title->setText(m_titleText);
            m_desc->setText(p.value("description").toString());
            QString lic = p.value("license").toObject().value("name").toString();
            m_stats->setText(QObject::tr("%1 descargas  -  %2 seguidores  -  Licencia: %3")
                                 .arg(shortNum(qint64(p.value("downloads").toDouble())), shortNum(qint64(p.value("followers").toDouble())), lic.isEmpty() ? QObject::tr("no indicada") : lic));
            m_webUrl = "https://modrinth.com/" + p.value("project_type").toString("mod") + "/" + p.value("slug").toString();
            const QString iconUrl = p.value("icon_url").toString();
            if (!iconUrl.isEmpty())
                Http::get().pixmap(QUrl(iconUrl), m_icon, [this](const QPixmap& pm) { m_icon->setPixmap(Sagiri::roundedPixmap(pm, 84, 84, 16)); });
            m_body->setMarkdown(mdBody(p.value("body").toString()));
            fillGallery(p.value("gallery").toArray());
        });
        Http::get().json(QUrl("https://api.modrinth.com/v2/project/" + m_o.id + "/version"), this, [this](const QJsonDocument& d) {
            m_versions = d.array();
            fillVersions();
        });
    }

    bool isCompatible(const QJsonObject& v) const
    {
        bool okMc = m_o.mc.isEmpty(), okLoader = m_o.loader.isEmpty() || m_o.type != "mod";
        for (const QJsonValue& g : v.value("game_versions").toArray()) {
            if (g.toString() == m_o.mc)
                okMc = true;
        }
        for (const QJsonValue& l : v.value("loaders").toArray()) {
            const QString ls = l.toString();
            if (ls == m_o.loader || (m_o.loader == "quilt" && ls == "fabric"))
                okLoader = true;
        }
        return okMc && okLoader;
    }

    void fillGallery(const QJsonArray& gallery)
    {
        int n = 0;
        for (const QJsonValue& gv : gallery) {
            if (n >= 12)
                break;
            const QJsonObject g = gv.toObject();
            const QString url = g.value("url").toString();
            if (url.isEmpty())
                continue;
            auto* b = new QPushButton();
            b->setFixedSize(212, 124);
            b->setIconSize(QSize(200, 112));
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(g.value("title").toString());
            connect(b, &QPushButton::clicked, this, [url]() { QDesktopServices::openUrl(QUrl(url)); });
            Http::get().pixmap(QUrl(url), b, [b](const QPixmap& pm) { b->setIcon(QIcon(pm.scaled(400, 224, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation))); });
            m_gallery->addWidget(b, n / 3, n % 3);
            ++n;
        }
        if (n == 0)
            m_gallery->addWidget(new QLabel(QObject::tr("Este proyecto no tiene imagenes.")), 0, 0);
    }

    void fillVersions()
    {
        Sagiri::clearLayout(m_verList);
        const bool onlyCompat = m_compat && m_compat->isChecked();
        int shown = 0;
        QJsonObject firstCompat;
        for (const QJsonValue& vv : m_versions) {
            const QJsonObject v = vv.toObject();
            const bool compat = isCompatible(v);
            if (compat && firstCompat.isEmpty())
                firstCompat = v;
            if ((onlyCompat && !compat) || shown >= 60)
                continue;
            auto* f = new Sagiri::GlassFrame();
            f->setObjectName("card");
            auto* h = new QHBoxLayout(f);
            h->setContentsMargins(12, 10, 12, 10);
            h->setSpacing(12);
            auto* col = new QVBoxLayout();
            col->setSpacing(4);
            col->addWidget(new QLabel(QString("<b>%1</b>  <span style='color:#9aa7c7'>%2</span>").arg(v.value("version_number").toString().toHtmlEscaped(), v.value("name").toString().toHtmlEscaped()), f));
            auto* chips = new QHBoxLayout();
            chips->setSpacing(6);
            const QString vt = v.value("version_type").toString();
            auto* typeChip = new QLabel(vt == "release" ? QObject::tr("Estable") : (vt == "beta" ? QObject::tr("Beta") : QObject::tr("Alpha")), f);
            typeChip->setProperty("chip", true);
            chips->addWidget(typeChip);
            QStringList lds, gvs;
            for (const QJsonValue& l : v.value("loaders").toArray())
                lds << l.toString();
            const QJsonArray gva = v.value("game_versions").toArray();
            for (int i = 0; i < gva.size() && i < 4; ++i)
                gvs << gva.at(i).toString();
            auto* ldChip = new QLabel(lds.join(", "), f);
            ldChip->setProperty("chip", true);
            chips->addWidget(ldChip);
            auto* gvChip = new QLabel(gvs.join(", ") + (gva.size() > 4 ? QString(" +%1").arg(gva.size() - 4) : QString()), f);
            gvChip->setProperty("chip", true);
            chips->addWidget(gvChip);
            if (!compat && !m_o.mc.isEmpty()) {
                auto* inc = new QLabel(QObject::tr("No compatible"), f);
                inc->setStyleSheet("color:#ff8a80;");
                chips->addWidget(inc);
            }
            chips->addStretch(1);
            col->addLayout(chips);
            h->addLayout(col, 1);
            auto* meta = new QLabel(QObject::tr("%1  -  %2 descargas").arg(agoText(v.value("date_published").toString()), shortNum(qint64(v.value("downloads").toDouble()))), f);
            meta->setStyleSheet("color:#9aa7c7;");
            h->addWidget(meta);
            h->addWidget(Sagiri::makeButton(f, QObject::tr("Cambios"), false, [this, v]() { showChangelog(v); }));
            if (m_o.installVersion) {
                const bool current = !m_o.currentVersionId.isEmpty() && v.value("id").toString() == m_o.currentVersionId;
                auto* ib = Sagiri::makeButton(f, current ? QObject::tr("Instalada") : (m_o.replaceMode ? QObject::tr("Usar esta") : QObject::tr("Instalar")), !current, []() {}, "download");
                ib->setEnabled(!current);
                QPointer<QPushButton> guard(ib);
                connect(ib, &QPushButton::clicked, this, [this, v, guard]() {
                    if (!guard)
                        return;
                    guard->setEnabled(false);
                    guard->setText(QObject::tr("Instalando..."));
                    m_o.installVersion(v, [this, guard](bool ok) {
                        if (!guard)
                            return;
                        guard->setText(ok ? QObject::tr("Instalada") : QObject::tr("Reintentar"));
                        guard->setEnabled(!ok);
                        if (ok && m_o.replaceMode)
                            accept();
                    });
                });
                h->addWidget(ib);
            }
            m_verList->addWidget(f);
            ++shown;
        }
        if (shown == 0) {
            auto* none = new QLabel(m_versions.isEmpty() ? QObject::tr("Cargando versiones...") : QObject::tr("No hay versiones compatibles con tu instancia (prueba a quitar el filtro)."));
            none->setStyleSheet("color:#9aa7c7;");
            m_verList->addWidget(none);
        }
        m_verList->addStretch(1);
        if (!m_depsBuilt && !m_versions.isEmpty()) {
            m_depsBuilt = true;
            buildDeps(firstCompat.isEmpty() ? m_versions.first().toObject() : firstCompat);
        }
    }

    void showChangelog(const QJsonObject& v)
    {
        QDialog d(this);
        d.setWindowTitle(QObject::tr("Cambios de %1").arg(v.value("version_number").toString()));
        d.resize(640, 460);
        auto* l = new QVBoxLayout(&d);
        auto* tb = new QTextBrowser(&d);
        tb->setOpenExternalLinks(true);
        const QString log = v.value("changelog").toString();
        tb->setMarkdown(log.isEmpty() ? QObject::tr("Esta version no tiene notas.") : mdBody(log));
        l->addWidget(tb, 1);
        l->addWidget(Sagiri::makeButton(&d, QObject::tr("Cerrar"), false, [&d]() { d.accept(); }), 0, Qt::AlignRight);
        d.exec();
    }

    void buildDeps(const QJsonObject& v)
    {
        QStringList ids;
        QHash<QString, QString> types;
        for (const QJsonValue& dv : v.value("dependencies").toArray()) {
            const QJsonObject d = dv.toObject();
            const QString pid = d.value("project_id").toString();
            if (pid.isEmpty())
                continue;
            ids << pid;
            types[pid] = d.value("dependency_type").toString();
        }
        if (ids.isEmpty()) {
            auto* none = new QLabel(QObject::tr("La version mas reciente compatible no necesita otros proyectos."));
            none->setStyleSheet("color:#9aa7c7;");
            m_depList->addWidget(none);
            m_depList->addStretch(1);
            return;
        }
        QJsonArray arr;
        for (const QString& i : ids)
            arr.append(i);
        QUrl url("https://api.modrinth.com/v2/projects");
        QUrlQuery q;
        q.addQueryItem("ids", QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
        url.setQuery(q);
        Http::get().json(url, this, [this, types](const QJsonDocument& d) {
            for (const QJsonValue& pv : d.array()) {
                const QJsonObject p = pv.toObject();
                const QString pid = p.value("id").toString(), t = types.value(pid);
                auto* f = new Sagiri::GlassFrame();
                f->setObjectName("card");
                auto* h = new QHBoxLayout(f);
                h->setContentsMargins(12, 10, 12, 10);
                auto* ic = new QLabel(f);
                ic->setFixedSize(44, 44);
                ic->setStyleSheet("background:rgba(255,255,255,0.06);border-radius:10px;");
                const QString iu = p.value("icon_url").toString();
                if (!iu.isEmpty())
                    Http::get().pixmap(QUrl(iu), ic, [ic](const QPixmap& pm) { ic->setPixmap(Sagiri::roundedPixmap(pm, 44, 44, 10)); });
                h->addWidget(ic);
                auto* col = new QVBoxLayout();
                col->addWidget(new QLabel(QString("<b>%1</b>").arg(p.value("title").toString().toHtmlEscaped()), f));
                auto* tl = new QLabel(t == "required" ? QObject::tr("Obligatoria") : (t == "optional" ? QObject::tr("Opcional") : (t == "incompatible" ? QObject::tr("Incompatible") : t)), f);
                tl->setStyleSheet(t == "required" ? "color:#ffd166;" : (t == "incompatible" ? "color:#ff8a80;" : "color:#9aa7c7;"));
                col->addWidget(tl);
                h->addLayout(col, 1);
                if (m_o.openOther)
                    h->addWidget(Sagiri::makeButton(f, QObject::tr("Ver"), false, [this, pid]() { m_o.openOther("modrinth", pid); }));
                m_depList->addWidget(f);
            }
            m_depList->addStretch(1);
        });
    }

    // ---- CurseForge (basico: descripcion corta, imagenes y lista de archivos)
    void cfGet(const QString& path, const std::function<void(const QJsonObject&)>& cb)
    {
        QNetworkRequest req(QUrl("https://api.curseforge.com" + path));
        req.setRawHeader("x-api-key", APPLICATION->getFlameAPIKey().toUtf8());
        req.setRawHeader("Accept", "application/json");
        auto* reply = m_nam.get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
            cb(QJsonDocument::fromJson(reply->readAll()).object());
            reply->deleteLater();
        });
    }

    void loadCurseForge()
    {
        cfGet("/v1/mods/" + m_o.id, [this](const QJsonObject& o) {
            const QJsonObject p = o.value("data").toObject();
            if (p.isEmpty()) {
                m_title->setText(QObject::tr("No pude cargar el proyecto (hace falta la clave de CurseForge)."));
                return;
            }
            m_titleText = p.value("name").toString();
            m_title->setText(m_titleText);
            m_desc->setText(p.value("summary").toString());
            m_stats->setText(QObject::tr("%1 descargas  -  CurseForge").arg(shortNum(qint64(p.value("downloadCount").toDouble()))));
            m_webUrl = p.value("links").toObject().value("websiteUrl").toString();
            const QString iconUrl = p.value("logo").toObject().value("url").toString();
            if (!iconUrl.isEmpty())
                Http::get().pixmap(QUrl(iconUrl), m_icon, [this](const QPixmap& pm) { m_icon->setPixmap(Sagiri::roundedPixmap(pm, 84, 84, 16)); });
            m_body->setPlainText(p.value("summary").toString() + "\n\n" + QObject::tr("La descripcion completa esta en la pagina web del proyecto."));
            QJsonArray shots;
            for (const QJsonValue& sv : p.value("screenshots").toArray()) {
                QJsonObject g;
                g["url"] = sv.toObject().value("url").toString();
                g["title"] = sv.toObject().value("title").toString();
                shots.append(g);
            }
            fillGallery(shots);
        });
        cfGet("/v1/mods/" + m_o.id + "/files?pageSize=40", [this](const QJsonObject& o) {
            Sagiri::clearLayout(m_verList);
            for (const QJsonValue& fv : o.value("data").toArray()) {
                const QJsonObject f = fv.toObject();
                auto* card = new Sagiri::GlassFrame();
                card->setObjectName("card");
                auto* h = new QHBoxLayout(card);
                h->setContentsMargins(12, 10, 12, 10);
                QStringList gv;
                for (const QJsonValue& g : f.value("gameVersions").toArray())
                    gv << g.toString();
                h->addWidget(new QLabel(QString("<b>%1</b><br><span style='color:#9aa7c7'>%2</span>").arg(f.value("displayName").toString().toHtmlEscaped(), gv.join(", ").toHtmlEscaped()), card), 1);
                h->addWidget(new QLabel(agoText(f.value("fileDate").toString()), card));
                m_verList->addWidget(card);
            }
            auto* note = new QLabel(QObject::tr("Con CurseForge se instala siempre la version mas reciente compatible (boton Instalar)."));
            note->setStyleSheet("color:#9aa7c7;");
            m_verList->addWidget(note);
            m_verList->addStretch(1);
        });
    }

    Options m_o;
    QLabel *m_icon = nullptr, *m_title = nullptr, *m_desc = nullptr, *m_stats = nullptr;
    QStackedWidget* m_stack = nullptr;
    QTextBrowser* m_body = nullptr;
    QGridLayout* m_gallery = nullptr;
    QVBoxLayout *m_verList = nullptr, *m_depList = nullptr;
    QCheckBox* m_compat = nullptr;
    QList<QPushButton*> m_tabButtons;
    QJsonArray m_versions;
    QString m_titleText, m_webUrl;
    bool m_depsBuilt = false;
    QNetworkAccessManager m_nam;
};

// ---- servers.dat (NBT sin comprimir): lectura y escritura minimas, sin librerias extra
struct ServerEntry {
    QString name, ip, icon;
    bool hasAccept = false;
    qint8 accept = 0;
};

QString nbtString(QDataStream& in)
{
    quint16 n = 0;
    in >> n;
    QByteArray b(n, 0);
    if (n)
        in.readRawData(b.data(), n);
    return QString::fromUtf8(b);
}

void nbtSkip(QDataStream& in, int type)
{
    switch (type) {
        case 1:
            in.skipRawData(1);
            break;
        case 2:
            in.skipRawData(2);
            break;
        case 3:
        case 5:
            in.skipRawData(4);
            break;
        case 4:
        case 6:
            in.skipRawData(8);
            break;
        case 7: {
            qint32 n = 0;
            in >> n;
            in.skipRawData(n);
            break;
        }
        case 8: {
            quint16 n = 0;
            in >> n;
            in.skipRawData(n);
            break;
        }
        case 9: {
            qint8 t = 0;
            qint32 n = 0;
            in >> t >> n;
            for (int i = 0; i < n && in.status() == QDataStream::Ok; ++i)
                nbtSkip(in, t);
            break;
        }
        case 10: {
            while (in.status() == QDataStream::Ok) {
                qint8 t = 0;
                in >> t;
                if (t == 0)
                    break;
                nbtString(in);
                nbtSkip(in, t);
            }
            break;
        }
        case 11: {
            qint32 n = 0;
            in >> n;
            in.skipRawData(n * 4);
            break;
        }
        case 12: {
            qint32 n = 0;
            in >> n;
            in.skipRawData(n * 8);
            break;
        }
        default:
            break;
    }
}

QList<ServerEntry> readServersDat(const QString& path)
{
    QList<ServerEntry> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QByteArray data = f.readAll();
    QDataStream in(data);
    in.setByteOrder(QDataStream::BigEndian);
    qint8 t = 0;
    in >> t;
    if (t != 10)
        return out;
    nbtString(in);
    while (in.status() == QDataStream::Ok) {
        in >> t;
        if (t == 0)
            break;
        const QString key = nbtString(in);
        if (key == "servers" && t == 9) {
            qint8 et = 0;
            qint32 n = 0;
            in >> et >> n;
            for (int i = 0; i < n && in.status() == QDataStream::Ok; ++i) {
                if (et != 10) {
                    nbtSkip(in, et);
                    continue;
                }
                ServerEntry e;
                while (in.status() == QDataStream::Ok) {
                    qint8 ft = 0;
                    in >> ft;
                    if (ft == 0)
                        break;
                    const QString fk = nbtString(in);
                    if (ft == 8 && fk == "name")
                        e.name = nbtString(in);
                    else if (ft == 8 && fk == "ip")
                        e.ip = nbtString(in);
                    else if (ft == 8 && fk == "icon")
                        e.icon = nbtString(in);
                    else if (ft == 1 && fk == "acceptTextures") {
                        qint8 b = 0;
                        in >> b;
                        e.accept = b;
                        e.hasAccept = true;
                    } else
                        nbtSkip(in, ft);
                }
                out << e;
            }
        } else {
            nbtSkip(in, t);
        }
    }
    return out;
}

bool writeServersDat(const QString& path, const QList<ServerEntry>& list)
{
    QByteArray out;
    QDataStream o(&out, QIODevice::WriteOnly);
    o.setByteOrder(QDataStream::BigEndian);
    auto wstr = [&o](const QString& s) {
        const QByteArray b = s.toUtf8();
        o << quint16(b.size());
        o.writeRawData(b.constData(), b.size());
    };
    o << qint8(10);
    wstr(QString());
    o << qint8(9);
    wstr("servers");
    o << qint8(10) << qint32(list.size());
    for (const ServerEntry& e : list) {
        o << qint8(8);
        wstr("name");
        wstr(e.name);
        o << qint8(8);
        wstr("ip");
        wstr(e.ip);
        if (!e.icon.isEmpty()) {
            o << qint8(8);
            wstr("icon");
            wstr(e.icon);
        }
        if (e.hasAccept) {
            o << qint8(1);
            wstr("acceptTextures");
            o << qint8(e.accept);
        }
        o << qint8(0);
    }
    o << qint8(0);
    if (QFileInfo::exists(path)) {
        QFile::remove(path + "_old");
        QFile::copy(path, path + "_old");  // copia de seguridad como hace el juego
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(out);
    return true;
}

// ---- Servidores de una instancia: lista, estado en vivo, entrar con un clic, anadir y borrar
class ServersDialog : public QDialog {
   public:
    ServersDialog(const QString& instId, QWidget* parent, std::function<void(const QString&, const QString&)> join) : QDialog(parent), m_instId(instId), m_join(std::move(join))
    {
        auto* inst = APPLICATION->instances()->getInstanceById(instId);
        m_path = inst ? QDir(inst->gameRoot()).filePath("servers.dat") : QString();
        m_running = inst && inst->isRunning();
        setWindowTitle(QObject::tr("Servidores de %1").arg(inst ? inst->name() : QString()));
        resize(760, 560);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(10);
        auto* top = new QHBoxLayout();
        top->addWidget(new QLabel(QObject::tr("<h2>Servidores</h2>"), this), 1);
        top->addWidget(Sagiri::makeButton(this, QObject::tr("Anadir servidor"), true, [this]() { addServer(); }, "plus"));
        top->addWidget(Sagiri::makeButton(this, QObject::tr("Actualizar estado"), false, [this]() { rebuild(); }, "refresh"));
        top->addWidget(Sagiri::makeButton(this, QObject::tr("Cerrar"), false, [this]() { accept(); }));
        root->addLayout(top);
        m_note = new QLabel(this);
        m_note->setStyleSheet("color:#9aa7c7;");
        m_note->setWordWrap(true);
        root->addWidget(m_note);
        auto* host = new QWidget();
        m_list = new QVBoxLayout(host);
        m_list->setContentsMargins(0, 0, 4, 0);
        m_list->setSpacing(8);
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(host);
        root->addWidget(scroll, 1);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
        m_servers = readServersDat(m_path);
        rebuild();
    }

   private:
    void save()
    {
        if (m_running) {
            QMessageBox::warning(this, QObject::tr("Servidores"), QObject::tr("Cierra el juego antes de cambiar la lista: lo sobrescribiria al salir."));
            return;
        }
        if (!writeServersDat(m_path, m_servers))
            QMessageBox::warning(this, QObject::tr("Servidores"), QObject::tr("No pude guardar servers.dat."));
    }

    void addServer()
    {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QObject::tr("Anadir servidor"), QObject::tr("Nombre:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
        const QString ip = QInputDialog::getText(this, QObject::tr("Anadir servidor"), QObject::tr("Direccion (ejemplo: mc.ejemplo.com):"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || ip.isEmpty())
            return;
        ServerEntry e;
        e.name = name;
        e.ip = ip;
        m_servers << e;
        save();
        rebuild();
    }

    void rebuild()
    {
        Sagiri::clearLayout(m_list);
        m_note->setText(m_running ? QObject::tr("El juego esta abierto: puedes ver y entrar, pero no cambiar la lista hasta cerrarlo.")
                                  : QObject::tr("El estado se consulta en mcsrvstat.us (servicio publico). Entrar a un servidor necesita Minecraft 1.20 o mas nuevo."));
        for (int i = 0; i < m_servers.size(); ++i) {
            const ServerEntry e = m_servers.at(i);
            auto* f = new Sagiri::GlassFrame();
            f->setObjectName("card");
            auto* h = new QHBoxLayout(f);
            h->setContentsMargins(12, 10, 12, 10);
            h->setSpacing(12);
            auto* ic = new QLabel(f);
            ic->setFixedSize(56, 56);
            ic->setAlignment(Qt::AlignCenter);
            ic->setStyleSheet("background:rgba(255,255,255,0.07);border-radius:10px;");
            QPixmap pm;
            if (!e.icon.isEmpty() && pm.loadFromData(QByteArray::fromBase64(e.icon.toLatin1())))
                ic->setPixmap(Sagiri::roundedPixmap(pm, 56, 56, 10));
            else
                ic->setPixmap(Sagiri::icon("store", QColor(255, 255, 255, 150), 26).pixmap(26, 26));
            h->addWidget(ic);
            auto* col = new QVBoxLayout();
            col->setSpacing(3);
            col->addWidget(new QLabel(QString("<b>%1</b>  <span style='color:#9aa7c7'>%2</span>").arg(e.name.toHtmlEscaped(), e.ip.toHtmlEscaped()), f));
            auto* status = new QLabel(QObject::tr("Consultando..."), f);
            status->setStyleSheet("color:#9aa7c7;");
            status->setWordWrap(true);
            col->addWidget(status);
            h->addLayout(col, 1);
            QPointer<QLabel> sg(status), icg(ic);
            Http::get().json(QUrl("https://api.mcsrvstat.us/3/" + QString::fromLatin1(QUrl::toPercentEncoding(e.ip))), this, [sg, icg](const QJsonDocument& d) {
                if (!sg)
                    return;
                const QJsonObject o = d.object();
                if (o.isEmpty()) {
                    sg->setText(QObject::tr("No pude consultar el estado."));
                    return;
                }
                if (!o.value("online").toBool()) {
                    sg->setText("<span style='color:#ff8a80'>" + QObject::tr("Apagado o inaccesible") + "</span>");
                    return;
                }
                const QJsonObject pl = o.value("players").toObject();
                const QJsonArray clean = o.value("motd").toObject().value("clean").toArray();
                const QString motd = clean.isEmpty() ? QString() : clean.at(0).toString().trimmed();
                sg->setText(QString("<span style='color:#22c55e'>%1</span>  -  %2/%3  -  %4  -  %5")
                                .arg(QObject::tr("En linea"), QString::number(pl.value("online").toInt()), QString::number(pl.value("max").toInt()),
                                     o.value("version").toString().toHtmlEscaped(), motd.toHtmlEscaped()));
                const QString icon = o.value("icon").toString();
                if (icg && icon.startsWith("data:image")) {
                    QPixmap p2;
                    if (p2.loadFromData(QByteArray::fromBase64(icon.mid(icon.indexOf(',') + 1).toLatin1())))
                        icg->setPixmap(Sagiri::roundedPixmap(p2, 56, 56, 10));
                }
            });
            const QString ip = e.ip;
            h->addWidget(Sagiri::makeButton(f, QObject::tr("Jugar"), true, [this, ip]() {
                if (m_join)
                    m_join(m_instId, ip);
                accept();
            }, "play"));
            h->addWidget(Sagiri::makeButton(f, QObject::tr("Borrar"), false, [this, i]() {
                if (QMessageBox::question(this, QObject::tr("Borrar servidor"), QObject::tr("¿Quitar \"%1\" de la lista?").arg(m_servers.at(i).name)) != QMessageBox::Yes)
                    return;
                m_servers.removeAt(i);
                save();
                rebuild();
            }));
            m_list->addWidget(f);
        }
        if (m_servers.isEmpty()) {
            auto* none = new QLabel(QObject::tr("Esta instancia no tiene servidores guardados."));
            none->setStyleSheet("color:#9aa7c7;");
            m_list->addWidget(none);
        }
        m_list->addStretch(1);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
    }

    QString m_instId, m_path;
    bool m_running = false;
    std::function<void(const QString&, const QString&)> m_join;
    QList<ServerEntry> m_servers;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_note = nullptr;
};

// ---- Dependencias de los mods (lee fabric.mod.json, quilt.mod.json y mods.toml)
struct ModInfo {
    QString file, id;
    QStringList provides, required, breaks;
};

struct DepIssue {
    QString mod, dep;
    bool conflict = false;
};

ModInfo readModInfo(const QString& path)
{
    ModInfo m;
    m.file = QFileInfo(path).fileName();
    MMCZip::ArchiveReader zip(path);
    auto idOf = [](const QJsonValue& v) { return v.isString() ? v.toString() : v.toObject().value("id").toString(); };
    if (auto fab = zip.readFile("fabric.mod.json")) {
        const QJsonObject o = QJsonDocument::fromJson(*fab).object();
        m.id = o.value("id").toString();
        for (const QJsonValue& v : o.value("provides").toArray())
            m.provides << idOf(v);
        const QJsonObject dep = o.value("depends").toObject();
        for (auto it = dep.begin(); it != dep.end(); ++it)
            m.required << it.key();
        const QJsonObject br = o.value("breaks").toObject();
        for (auto it = br.begin(); it != br.end(); ++it)
            m.breaks << it.key();
        return m;
    }
    if (auto qd = zip.readFile("quilt.mod.json")) {
        const QJsonObject q = QJsonDocument::fromJson(*qd).object().value("quilt_loader").toObject();
        m.id = q.value("id").toString();
        for (const QJsonValue& v : q.value("provides").toArray())
            m.provides << idOf(v);
        for (const QJsonValue& v : q.value("depends").toArray()) {
            if (v.isObject() && v.toObject().value("optional").toBool())
                continue;
            m.required << idOf(v);
        }
        for (const QJsonValue& v : q.value("breaks").toArray())
            m.breaks << idOf(v);
        return m;
    }
    for (const char* name : { "META-INF/neoforge.mods.toml", "META-INF/mods.toml" }) {
        auto t = zip.readFile(name);
        if (!t)
            continue;
        QString sec, depId, depType;
        bool depMandatory = false, haveMandatory = false;
        auto flushDep = [&]() {
            if (sec.startsWith("dependencies") && !depId.isEmpty()) {
                const bool req = haveMandatory ? depMandatory : (depType.isEmpty() || depType == "required");
                if (req)
                    m.required << depId;
            }
            depId.clear();
            depType.clear();
            depMandatory = false;
            haveMandatory = false;
        };
        for (QString l : QString::fromUtf8(*t).split('\n')) {
            l = l.trimmed();
            if (l.isEmpty() || l.startsWith('#'))
                continue;
            if (l.startsWith('[')) {
                flushDep();
                const bool dbl = l.startsWith("[[");
                sec = l.mid(dbl ? 2 : 1, l.indexOf(']') - (dbl ? 2 : 1)).trimmed();
                continue;
            }
            const int eq = l.indexOf('=');
            if (eq < 0)
                continue;
            const QString k = l.left(eq).trimmed();
            QString v = l.mid(eq + 1).trimmed();
            if (v.startsWith('"')) {
                v = v.mid(1);
                const int q = v.indexOf('"');
                if (q >= 0)
                    v = v.left(q);
            }
            if (sec == "mods") {
                if (k == "modId") {
                    if (m.id.isEmpty())
                        m.id = v;
                    else
                        m.provides << v;
                }
            } else if (sec.startsWith("dependencies")) {
                if (k == "modId")
                    depId = v;
                else if (k == "mandatory") {
                    haveMandatory = true;
                    depMandatory = (v == "true");
                } else if (k == "type")
                    depType = v;
            }
        }
        flushDep();
        break;
    }
    return m;
}

QList<DepIssue> analyzeMods(const QList<ModInfo>& mods)
{
    QSet<QString> have;
    for (const ModInfo& m : mods) {
        if (!m.id.isEmpty())
            have.insert(m.id);
        for (const QString& p : m.provides)
            have.insert(p);
    }
    static const QSet<QString> builtin = { "minecraft", "java", "fabricloader", "fabric-loader", "forge", "neoforge", "neoforged", "quilt_loader",
                                           "quilt-loader", "javafml", "lowcodefml", "mixinextras", "quilt_base" };
    const bool fabricApi = have.contains("fabric-api") || have.contains("fabric");
    QList<DepIssue> out;
    for (const ModInfo& m : mods) {
        for (const QString& d : m.required) {
            if (d.isEmpty() || builtin.contains(d) || have.contains(d))
                continue;
            if (fabricApi && d.startsWith("fabric"))
                continue;  // los modulos de Fabric API vienen dentro de fabric-api
            out.append(DepIssue{ m.file, d, false });
        }
        for (const QString& b : m.breaks) {
            if (have.contains(b))
                out.append(DepIssue{ m.file, b, true });
        }
    }
    return out;
}

class DepsDialog : public QDialog {
   public:
    DepsDialog(int total, const QList<DepIssue>& issues, QWidget* parent, std::function<void(const QString&)> install) : QDialog(parent), m_install(std::move(install))
    {
        setWindowTitle(QObject::tr("Dependencias de los mods"));
        resize(720, 520);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 14);
        root->setSpacing(10);
        int missing = 0, conflicts = 0;
        for (const DepIssue& i : issues) {
            if (i.conflict)
                ++conflicts;
            else
                ++missing;
        }
        root->addWidget(new QLabel(QObject::tr("<h2>Revision de dependencias</h2>"), this));
        auto* sum = new QLabel(issues.isEmpty() ? QObject::tr("Revise %1 mods: no encontre problemas.").arg(total)
                                                : QObject::tr("Revise %1 mods: faltan %2 dependencias y hay %3 choques.").arg(total).arg(missing).arg(conflicts),
                               this);
        sum->setStyleSheet(issues.isEmpty() ? "color:#22c55e;" : "color:#ffd166;");
        root->addWidget(sum);
        auto* note = new QLabel(QObject::tr("Es una revision aproximada: algunos mods traen sus librerias adentro y pueden salir como falsos avisos."), this);
        note->setStyleSheet("color:#9aa7c7;");
        note->setWordWrap(true);
        root->addWidget(note);
        auto* host = new QWidget();
        auto* list = new QVBoxLayout(host);
        list->setContentsMargins(0, 0, 4, 0);
        list->setSpacing(8);
        for (const DepIssue& i : issues) {
            auto* f = new Sagiri::GlassFrame();
            f->setObjectName("card");
            auto* h = new QHBoxLayout(f);
            h->setContentsMargins(12, 10, 12, 10);
            h->addWidget(new QLabel(i.conflict ? QObject::tr("<b>%1</b><br><span style='color:#ff8a80'>choca con \"%2\", que tambien esta instalado</span>").arg(i.mod.toHtmlEscaped(), i.dep.toHtmlEscaped())
                                               : QObject::tr("<b>%1</b><br><span style='color:#ffd166'>necesita \"%2\", que no esta instalado</span>").arg(i.mod.toHtmlEscaped(), i.dep.toHtmlEscaped()),
                                    f),
                         1);
            if (!i.conflict && m_install) {
                const QString dep = i.dep;
                h->addWidget(Sagiri::makeButton(f, QObject::tr("Buscar e instalar"), true, [this, dep]() { m_install(dep); }, "download"));
            }
            list->addWidget(f);
        }
        list->addStretch(1);
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(host);
        root->addWidget(scroll, 1);
        auto* bottom = new QHBoxLayout();
        bottom->addStretch(1);
        bottom->addWidget(Sagiri::makeButton(this, QObject::tr("Cerrar"), false, [this]() { accept(); }));
        root->addLayout(bottom);
        for (auto* b : findChildren<QPushButton*>()) {
            b->setAutoDefault(false);
            b->setDefault(false);
        }
    }

   private:
    std::function<void(const QString&)> m_install;
};

}  // namespace

void BloqueWindow::openProjectDetail(const QString& source, const QString& id, const QString& type)
{
    ProjectDialog::Options o;
    o.source = source.isEmpty() ? QString("modrinth") : source;
    o.id = id;
    o.type = type;
    const QString inst = m_dInstId;
    if (!inst.isEmpty()) {
        if (auto* in = APPLICATION->instances()->getInstanceById(inst)) {
            o.mc = mcVersionOfInstance(in);
            o.loader = loaderOfInstance(in);
        }
    }
    const bool cf = o.source == "curseforge";
    if (!cf && (type == "mod" || type == "resourcepack" || type == "shader")) {
        o.installVersion = [this, type, inst](const QJsonObject& v, const std::function<void(bool)>& done) {
            QString target = inst;
            if (target.isEmpty())
                target = pickInstance();
            auto* in = target.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(target);
            if (!in) {
                done(false);
                return;
            }
            const QString dir = type == "mod" ? in->modsRoot() : (type == "resourcepack" ? in->resourcePacksDir() : in->shaderPacksDir());
            downloadVersionFile(v, dir, [this, done](bool ok, const QString& msg) {
                toast(ok ? tr("Version instalada.") : msg);
                if (ok)
                    m_installed.clear();
                done(ok);
            });
        };
    }
    o.installLatest = [this, id, type, inst, cf](const QString& title) {
        if (type == "modpack") {
            if (cf)
                installCurseForgeModpack(id, title, QString());
            else
                installModpack(id, title);
            return;
        }
        QString target = inst;
        if (target.isEmpty())
            target = pickInstance();
        if (target.isEmpty())
            return;
        if (type == "datapack") {
            installDatapack(id, target, title);
            return;
        }
        if (cf)
            installCurseForge(id, type, target, title, QString(), QString(), QString());
        else
            checkThenInstall(target, "mr:" + id, [this, id, type, target, title]() { installProject(id, type, target, title); });
    };
    o.openOther = [this, type](const QString& src, const QString& pid) { QTimer::singleShot(0, this, [this, src, pid, type]() { openProjectDetail(src, pid, "mod"); }); };
    ProjectDialog dlg(o, this);
    dlg.exec();
}

// Cambiar un archivo (mod, textura o shader) por otra version del mismo proyecto de Modrinth.
void BloqueWindow::changeVersion(const QString& instId, const QString& path)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        toast(tr("No pude leer el archivo."));
        return;
    }
    const QString sha1 = QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha1).toHex());
    f.close();
    QJsonObject body;
    body["hashes"] = QJsonArray{ sha1 };
    body["algorithm"] = "sha1";
    toast(tr("Buscando este archivo en Modrinth..."));
    Http::get().post(QUrl("https://api.modrinth.com/v2/version_files"), QJsonDocument(body).toJson(QJsonDocument::Compact), this, [this, instId, path, sha1](const QJsonDocument& d) {
        const QJsonObject ver = d.object().value(sha1).toObject();
        if (ver.isEmpty()) {
            toast(tr("Modrinth no reconoce este archivo: no puedo ofrecer otras versiones."));
            return;
        }
        auto* in = APPLICATION->instances()->getInstanceById(instId);
        if (!in)
            return;
        ProjectDialog::Options o;
        o.source = "modrinth";
        o.id = ver.value("project_id").toString();
        o.type = path.contains("shaderpacks", Qt::CaseInsensitive) ? "shader" : (path.contains("resourcepacks", Qt::CaseInsensitive) ? "resourcepack" : "mod");
        o.mc = mcVersionOfInstance(in);
        o.loader = loaderOfInstance(in);
        o.currentVersionId = ver.value("id").toString();
        o.replaceMode = true;
        o.installVersion = [this, instId, path](const QJsonObject& v, const std::function<void(bool)>& done) {
            QString newName;
            for (const QJsonValue& fv : v.value("files").toArray()) {
                const QJsonObject fo = fv.toObject();
                if (newName.isEmpty() || fo.value("primary").toBool())
                    newName = fo.value("filename").toString();
            }
            const QString dir = QFileInfo(path).absolutePath();
            downloadVersionFile(v, dir, [this, instId, path, newName, done](bool ok, const QString& msg) {
                if (ok) {
                    if (newName != QFileInfo(path).fileName() && !QFile::moveToTrash(path))
                        QFile::remove(path);  // la version anterior se quita para que no queden las dos
                    m_installed.clear();
                    m_instPage->setInstance(instId);
                    toast(tr("Version cambiada."));
                } else {
                    toast(msg);
                }
                done(ok);
            });
        };
        ProjectDialog dlg(o, this);
        dlg.exec();
    });
}

void BloqueWindow::checkDependencies(const QString& instId)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return;
    QStringList jars;
    const QFileInfoList list = QDir(inst->modsRoot()).entryInfoList(QStringList() << "*.jar", QDir::Files);
    for (const QFileInfo& fi : list)
        jars << fi.absoluteFilePath();
    if (jars.isEmpty()) {
        toast(tr("Esta instancia no tiene mods."));
        return;
    }
    toast(tr("Revisando %1 mods...").arg(jars.size()));
    auto* watcher = new QFutureWatcher<QList<ModInfo>>(this);
    connect(watcher, &QFutureWatcher<QList<ModInfo>>::finished, this, [this, watcher, instId, total = int(jars.size())]() {
        const QList<ModInfo> mods = watcher->result();
        watcher->deleteLater();
        const QList<DepIssue> issues = analyzeMods(mods);
        DepsDialog dlg(total, issues, this, [this, instId](const QString& dep) {
            Http::get().json(QUrl("https://api.modrinth.com/v2/project/" + QString::fromLatin1(QUrl::toPercentEncoding(dep))), this, [this, instId, dep](const QJsonDocument& d) {
                const QJsonObject p = d.object();
                if (p.value("id").toString().isEmpty()) {  // no se encontro por nombre: se abre la busqueda
                    toast(tr("No lo encuentro por nombre: lo busco en Descubrir."));
                    m_dInstId = instId;
                    if (auto* in = APPLICATION->instances()->getInstanceById(instId)) {
                        m_dTargetLabel->setText(tr("Anadiendo contenido a: <b>%1</b>").arg(in->name().toHtmlEscaped()));
                        m_dTargetRow->show();
                    }
                    m_dSearch->setText(dep);
                    go(PageDiscover);
                    loadDiscover(true);
                    return;
                }
                installProject(p.value("id").toString(), "mod", instId, p.value("title").toString());
            });
        });
        dlg.exec();
    });
    watcher->setFuture(QtConcurrent::run([jars]() {
        QList<ModInfo> out;
        for (const QString& j : jars)
            out << readModInfo(j);
        return out;
    }));
}

void BloqueWindow::openServers(const QString& id)
{
    if (!APPLICATION->instances()->getInstanceById(id))
        return;
    ServersDialog dlg(id, this, [this](const QString& instId, const QString& address) {
        QTimer::singleShot(0, this, [this, instId, address]() { joinServer(instId, address); });
    });
    dlg.exec();
}

void BloqueWindow::joinServer(const QString& instId, const QString& address)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return;
    if (inst->isRunning()) {
        toast(tr("Esa instancia ya esta abierta."));
        return;
    }
    auto target = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(address, false));
    APPLICATION->launch(inst, LaunchMode::Normal, target);
    toast(tr("Entrando a %1...").arg(address));
}

// Data packs de Modrinth: se instalan dentro de un mundo (carpeta datapacks del mundo)
void BloqueWindow::installDatapack(const QString& projectId, const QString& instId, const QString& name)
{
    auto* inst = APPLICATION->instances()->getInstanceById(instId);
    if (!inst)
        return;
    const QString saves = QDir(inst->gameRoot()).filePath("saves");
    QStringList worlds;
    const QFileInfoList dirs = QDir(saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo& fi : dirs) {
        if (QFileInfo::exists(QDir(fi.absoluteFilePath()).filePath("level.dat")))
            worlds << fi.fileName();
    }
    if (worlds.isEmpty()) {
        toast(tr("Esta instancia no tiene mundos: crea uno y vuelve a intentarlo."));
        return;
    }
    QString world = worlds.first();
    if (worlds.size() > 1) {
        QMenu menu(this);
        for (const QString& w : worlds)
            menu.addAction(w)->setData(w);
        QAction* a = menu.exec(QCursor::pos());
        if (!a)
            return;
        world = a->data().toString();
    }
    const QString dir = QDir(saves).filePath(world + "/datapacks");
    const QString mc = mcVersionOfInstance(inst);
    QUrl url("https://api.modrinth.com/v2/project/" + projectId + "/version");
    QUrlQuery q;
    q.addQueryItem("loaders", "[\"datapack\"]");
    if (!mc.isEmpty())
        q.addQueryItem("game_versions", "[\"" + mc + "\"]");
    url.setQuery(q);
    toast(tr("Descargando \"%1\"...").arg(name));
    Http::get().json(url, this, [this, dir, name, world](const QJsonDocument& d) {
        const QJsonArray arr = d.array();
        if (arr.isEmpty()) {
            toast(tr("No hay una version de \"%1\" para esa version de Minecraft.").arg(name));
            return;
        }
        downloadVersionFile(arr.first().toObject(), dir, [this, name, world](bool ok, const QString& msg) {
            toast(ok ? tr("\"%1\" instalado en el mundo \"%2\".").arg(name, world) : msg);
        });
    });
}
