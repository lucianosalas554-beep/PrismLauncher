// SPDX-License-Identifier: GPL-3.0-only
#include "SagiriCore.h"

#include <QLinearGradient>
#include <QEnterEvent>
#include <QCheckBox>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QVariantAnimation>
#include <QRadialGradient>
#include <QEasingCurve>
#include <vector>
#include <QMenu>
#include <QFontMetricsF>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QFile>
#include <QGraphicsOpacityEffect>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QSettings>
#include <QProcess>
#include <QJsonObject>
#include <QJsonDocument>
#include <QUuid>
#include <QLocalSocket>
#include <QMainWindow>
#include <QDialog>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTimer>
#include <QWheelEvent>
#include <QDir>
#include <QPolygonF>
#include <algorithm>

#include <QBuffer>
#include <QDataStream>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <cmath>

#include "Application.h"
#include "SagiriIcon.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Sagiri {

// ------------------------------------------------------------------ Config
Config& Config::get()
{
    static Config c;
    return c;
}

Config::Config() : m_s(APPLICATION->dataRoot() + "/sagiriprism.ini", QSettings::IniFormat) {}

QVariant Config::value(const QString& key, const QVariant& def) const
{
    return m_s.value(key, def);
}

void Config::setValue(const QString& key, const QVariant& v)
{
    m_s.setValue(key, v);
    emit changed();
}

void Config::setValueQuiet(const QString& key, const QVariant& v)
{
    m_s.setValue(key, v);
}

QString Config::themeId() const
{
    const QString id = m_s.value("theme", "modern").toString();
    if (id == "glass" || id == "steam" || id == "minecraft")  // temas eliminados
        return "modern";
    return id;
}

void Config::setThemeId(const QString& id)
{
    setValue("theme", id);
}

static Theme preset(const QString& id);

Theme presetOf(const QString& id)
{
    return preset(id);
}

static Theme preset(const QString& id)
{
    Theme t;
    t.id = id;
    if (id == "glass") {
        t.name = "iOS 26 Cristal";
        t.bg = QColor("#1b1f3a");
        t.panel = QColor(255, 255, 255);
        t.panel2 = QColor(255, 255, 255);
        t.text = QColor("#ffffff");
        t.muted = QColor("#d3d9f4");
        t.accent = QColor("#0a84ff");
        t.onAccent = QColor("#ffffff");
        t.radius = 22;
        t.glass = true;
    } else if (id == "steam") {
        t.name = "Steam";
        t.bg = QColor("#171a21");
        t.panel = QColor("#1b2838");
        t.panel2 = QColor("#2a475e");
        t.text = QColor("#c6d4df");
        t.muted = QColor("#8f98a0");
        t.accent = QColor("#66c0f4");
        t.onAccent = QColor("#0e1722");
        t.font = "Arial";
        t.radius = 3;
    } else if (id == "minecraft") {
        t.name = "Minecraft";
        t.bg = QColor("#2a1c11");
        t.panel = QColor("#3a3a3a");
        t.panel2 = QColor("#5a5a5a");
        t.text = QColor("#ffffff");
        t.muted = QColor("#c4c4c4");
        t.accent = QColor("#5bb037");
        t.onAccent = QColor("#ffffff");
        t.radius = 0;
    } else {
        t.id = "modern";
        t.name = "Moderno";
        t.bg = QColor("#0b1322");
        t.panel = QColor("#131e33");
        t.panel2 = QColor("#1c2a45");
        t.text = QColor("#eaf0fb");
        t.muted = QColor("#8d9bb8");
        t.accent = QColor("#3b82f6");
        t.onAccent = QColor("#ffffff");
        t.radius = 14;
    }
    return t;
}

Theme Config::theme() const
{
    if (themeId() == "black") {  // tema negro total con el azul de siempre
        Theme b = presetOf("modern");
        b.name = "Negro total";
        b.bg = QColor("#000000");
        b.panel = QColor("#0a0b10");
        b.panel2 = QColor("#14161f");
        b.text = QColor("#f2f5ff");
        b.muted = QColor("#8b93a7");
        b.accent = QColor("#3b82f6");
        b.onAccent = QColor("#ffffff");
        return b;
    }
    const QString id = themeId();
    if (id != "custom")
        return preset(id);
    Theme t = preset("modern");
    t.id = "custom";
    t.name = "Personalizado";
    auto col = [this](const char* k, const QColor& d) {
        const QColor c(m_s.value(k).toString());
        return c.isValid() ? c : d;
    };
    t.bg = col("c_bg", t.bg);
    t.panel = col("c_panel", t.panel);
    t.panel2 = t.panel.lighter(130);
    t.text = col("c_text", t.text);
    t.accent = col("c_accent", t.accent);
    t.muted = t.text.darker(160);
    return t;
}

// -------------------------------------------------------------- Hoja de estilo
static QString rgba(const QColor& c, double a)
{
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a, 0, 'f', 2);
}

// Imagenes pequenas que el QSS no puede dibujar solo (interruptor, flechas, casillas). Se generan en una carpeta temporal.
static QString uiAsset(const QString& name, const std::function<void(QPainter&, int, int)>& draw, int w, int h)
{
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath("sagiriprism-ui");
    QDir().mkpath(dir);
    const QString path = QDir(dir).filePath(name + ".png");
    QImage img(w * 2, h * 2, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    draw(p, w, h);
    p.end();
    img.setDevicePixelRatio(2.0);
    img.save(path, "PNG");
    return QDir::fromNativeSeparators(path);
}

QString buildStyleSheet(const Theme& t, bool translucent, int alphaPct, const QString& fontFamily, int fontSize)
{
    const double a = translucent ? qBound(0, alphaPct, 100) / 100.0 : 1.0;
    const bool dark = t.bg.lightness() < 128 || t.glass;
    QString panel = rgba(t.panel, a);
    QString panel2 = rgba(t.panel2, translucent ? qMin(1.0, a + 0.08) : 1.0);
    QString panel2h = rgba(t.panel2.lighter(125), translucent ? qMin(1.0, a + 0.16) : 1.0);
    QString side = t.glass ? QString("rgba(0,0,0,0.28)") : rgba(t.bg.darker(112), 1.0);  // siempre opaca: con una imagen de fondo no debe desaparecer
    QString input = t.glass ? QString("rgba(255,255,255,0.16)") : rgba(dark ? t.panel2.darker(125) : t.panel2, translucent ? 0.8 : 1.0);
    QString line = t.glass ? QString("rgba(255,255,255,0.38)") : (dark ? QString("rgba(255,255,255,0.09)") : QString("rgba(0,0,0,0.14)"));
    QString solid = t.glass ? QString("#20264a") : t.bg.darker(110).name();

    QString q = R"QSS(
QWidget { @FONT font-size:@SIZEpt; }
QMainWindow, #root { background:transparent; }
QLabel { color:@TEXT; background:transparent; }
QCheckBox, QRadioButton { color:@TEXT; spacing:8px; background:transparent; }
#side { background:@SIDE; border-right:1px solid @LINE; }
#logo { color:@TEXT; font-size:20px; font-weight:800; padding:6px 10px 14px 10px; }
#sec { color:@MUTED; font-size:11px; font-weight:700; padding:14px 12px 4px 12px; }
QPushButton { background:@PANEL2; color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; padding:8px 16px; font-weight:600; }
QPushButton:hover { background:@PANEL2H; }
QPushButton:disabled { color:@MUTED; }
QPushButton[primary="true"] { background:@ACCENT; color:@ONACC; border:0; }
QPushButton[primary="true"]:hover { background:@ACCENTH; }
QPushButton[danger="true"] { background:#c0392b; color:#ffffff; border:0; }
QPushButton[danger="true"]:hover { background:#e0483a; }
QPushButton[nav="true"] { text-align:left; background:transparent; border:0; color:@MUTED; padding:11px 14px; }
QPushButton[nav="true"]:hover { background:@PANEL2; color:@TEXT; }
QPushButton[nav="true"]:checked { background:@ACCENTA; color:@TEXT; }
QPushButton[seg="true"]:checked { background:@ACCENT; color:@ONACC; border:0; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QPlainTextEdit { background:@INPUT; color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; padding:8px 12px; selection-background-color:@ACCENT; selection-color:@ONACC; }
QMainWindow { background:@SOLID; }
QMainWindow#bloque { background:transparent; }
QDialog, QMessageBox { background:@SOLID; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border:1px solid @ACCENT; }
QComboBox { padding-right:34px; }
QComboBox::drop-down { subcontrol-origin:padding; subcontrol-position:center right; width:30px; border:0; background:transparent; }
QComboBox::down-arrow { image:url(@ARROWD); width:12px; height:12px; }
QComboBox QAbstractItemView { background:@SOLID; color:@TEXT; selection-background-color:@ACCENTA; selection-color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; outline:0; padding:4px; }
QComboBox QAbstractItemView::item { padding:6px 10px; min-height:22px; border-radius:6px; }
QSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::up-button, QDoubleSpinBox::down-button { width:0; border:0; }
QMenu { background:@SOLID; color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; padding:6px; }
QMenu::item { padding:8px 30px 8px 12px; border-radius:8px; margin:1px 0; background:transparent; }
QMenu::item:selected { background:@ACCENTA; color:@TEXT; }
QMenu::item:disabled { color:@MUTED; }
QMenu::icon { padding-left:6px; }
QMenu::separator { height:1px; background:@LINE; margin:6px 8px; }
QMenu::right-arrow { image:url(@ARROWR); width:12px; height:12px; margin-right:8px; }
QCheckBox::indicator, QRadioButton::indicator { width:18px; height:18px; }
QCheckBox::indicator:unchecked { image:url(@CBOFF); }
QCheckBox::indicator:checked { image:url(@CBON); }
QRadioButton::indicator:unchecked { image:url(@ROFF); }
QRadioButton::indicator:checked { image:url(@RON); }
QProgressBar { background:@PANEL2; border:0; border-radius:7px; text-align:center; color:@TEXT; min-height:14px; max-height:14px; }
QProgressBar::chunk { background:@ACCENT; border-radius:7px; }
QListView, QTreeView, QTableView { background:transparent; color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; outline:0; alternate-background-color:@PANEL; selection-background-color:@ACCENTA; selection-color:@TEXT; }
QListView::item:selected, QTreeView::item:selected, QTableView::item:selected { background:@ACCENTA; color:@TEXT; }
QListView::item:hover, QTreeView::item:hover { background:@PANEL2; }
QHeaderView::section { background:@PANEL; color:@MUTED; border:0; padding:6px 10px; }
QGroupBox { border:1px solid @LINE; border-radius:@Rpx; margin-top:14px; padding-top:10px; }
QGroupBox::title { subcontrol-origin:margin; left:12px; color:@MUTED; }
QTextEdit, QTextBrowser { background:@INPUT; color:@TEXT; border:1px solid @LINE; border-radius:@Rpx; }
QSplitter::handle { background:@LINE; }
QToolBar, QStatusBar { background:@SIDE; color:@TEXT; border:0; }
QToolButton { background:transparent; color:@TEXT; border:0; border-radius:@Rpx; padding:6px; }
QToolButton:hover { background:@PANEL2; }
QPushButton[cat="true"] { text-align:left; background:transparent; border:0; border-radius:8px; padding:6px 10px; color:@MUTED; font-weight:500; }
QPushButton[cat="true"]:hover { background:@PANEL2; color:@TEXT; }
QPushButton[cat="true"]:checked { background:@ACCENTA; color:@TEXT; }
QListWidget { background:transparent; color:@TEXT; border:0; outline:0; }
QListWidget::item { padding:6px; border-radius:@Rpx; }
QListWidget::item:hover { background:@PANEL2; }
QListWidget::item:selected { background:@ACCENTA; color:@TEXT; }
#card, #panel { background:@PANEL; border:1px solid @LINE; border-radius:@R2px; }
QScrollArea, QScrollArea > QWidget > QWidget { background:transparent; }
QScrollBar:vertical { background:transparent; width:14px; margin:8px 3px 8px 3px; }
QScrollBar::handle:vertical { background:@PANEL2H; border-radius:4px; min-height:40px; }
QScrollBar::handle:vertical:hover { background:@ACCENT; }
QScrollBar:horizontal { background:transparent; height:14px; margin:3px 8px 3px 8px; }
QScrollBar::handle:horizontal { background:@PANEL2H; border-radius:4px; min-width:40px; }
QScrollBar::handle:horizontal:hover { background:@ACCENT; }
QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
QSlider::groove:horizontal { height:6px; background:@PANEL2; border-radius:3px; }
QSlider::handle:horizontal { background:@ACCENT; width:16px; margin:-5px 0; border-radius:8px; }
QTabWidget::pane { border:0; }
QTabBar::tab { background:transparent; color:@MUTED; padding:10px 18px; border-radius:@Rpx; margin-right:4px; }
QTabBar::tab:selected { background:@ACCENTA; color:@TEXT; }
QCheckBox[switch="true"] { spacing:12px; }
QCheckBox[switch="true"]::indicator, QCheckBox[switch="true"]::indicator:unchecked, QCheckBox[switch="true"]::indicator:checked { width:58px; height:28px; image:none; background:transparent; border:0; }
QCheckBox[uicheck="true"] { spacing:10px; padding:5px; }
QCheckBox[uicheck="true"]::indicator, QCheckBox[uicheck="true"]::indicator:unchecked, QCheckBox[uicheck="true"]::indicator:checked { width:20px; height:20px; image:none; background:transparent; border:0; }
QMenu#cardMenu { background:transparent; border:0; padding:16px 10px; }
QMenu#cardMenu::item { padding:6px 12px 6px 42px; margin:3px 0; background:transparent; border-radius:6px; }
QMenu#cardMenu::item:selected { background:transparent; }
QMenu#cardMenu::separator { height:2px; margin:6px 0; background:transparent; }
QMenu#cardMenu::right-arrow { image:none; width:0; }
#topbar { background:@SIDE; border-bottom:1px solid rgba(255,255,255,0.18); }
#side { border-right:1px solid rgba(255,255,255,0.14); }
QToolTip { background:@SOLID; color:@TEXT; border:1px solid @LINE; padding:4px; }
)QSS";
    {
        const QColor off = t.panel2.lighter(150), muted = t.muted;
        const QColor acc = t.accent, onAcc = t.onAccent;
        auto pill = [](QPainter& p, int w, int h, const QColor& bg, bool right, const QColor& knob) {
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(QRectF(0, 0, w, h), h / 2.0, h / 2.0);
            p.setBrush(knob);
            const double d = h - 6;
            p.drawEllipse(QRectF(right ? w - d - 3 : 3, 3, d, d));
        };
        auto chevron = [muted](bool down) {
            return [muted, down](QPainter& p, int w, int h) {
                p.setPen(QPen(muted, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                if (down)
                    p.drawPolyline(QPolygonF({ QPointF(w * 0.2, h * 0.35), QPointF(w * 0.5, h * 0.68), QPointF(w * 0.8, h * 0.35) }));
                else
                    p.drawPolyline(QPolygonF({ QPointF(w * 0.35, h * 0.2), QPointF(w * 0.68, h * 0.5), QPointF(w * 0.35, h * 0.8) }));
            };
        };
        q.replace("@ARROWD", uiAsset("ad_" + muted.name().mid(1), chevron(true), 12, 12));
        q.replace("@ARROWR", uiAsset("ar_" + muted.name().mid(1), chevron(false), 12, 12));
        q.replace("@CBOFF", uiAsset("cb_off_" + off.name().mid(1), [&](QPainter& p, int w, int h) {
            p.setPen(QPen(off, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(1, 1, w - 2, h - 2), 5, 5);
        }, 18, 18));
        q.replace("@CBON", uiAsset("cb_on_" + acc.name().mid(1), [&](QPainter& p, int w, int h) {
            p.setPen(Qt::NoPen);
            p.setBrush(acc);
            p.drawRoundedRect(QRectF(0, 0, w, h), 5, 5);
            p.setPen(QPen(onAcc, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF({ QPointF(w * 0.25, h * 0.52), QPointF(w * 0.44, h * 0.70), QPointF(w * 0.76, h * 0.32) }));
        }, 18, 18));
        q.replace("@ROFF", uiAsset("ro_off_" + off.name().mid(1), [&](QPainter& p, int w, int h) {
            p.setPen(QPen(off, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(1, 1, w - 2, h - 2));
        }, 18, 18));
        q.replace("@RON", uiAsset("ro_on_" + acc.name().mid(1), [&](QPainter& p, int w, int h) {
            p.setPen(QPen(acc, 1.8));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(1, 1, w - 2, h - 2));
            p.setPen(Qt::NoPen);
            p.setBrush(acc);
            p.drawEllipse(QRectF(w * 0.3, h * 0.3, w * 0.4, h * 0.4));
        }, 18, 18));
    }
    q.replace("@FONT", fontFamily.isEmpty() ? QString() : QString("font-family:\"%1\";").arg(fontFamily));
    q.replace("@SIZE", QString::number(qBound(8, fontSize, 18)));
    q.replace("@TEXT", t.text.name());
    q.replace("@MUTED", t.muted.name());
    q.replace("@ACCENTH", t.accent.lighter(118).name());
    q.replace("@ACCENTA", rgba(t.accent, 0.30));
    q.replace("@ACCENT", t.accent.name());
    q.replace("@ONACC", t.onAccent.name());
    q.replace("@LINE", line);
    q.replace("@PANEL2H", panel2h);
    q.replace("@PANEL2", panel2);
    q.replace("@PANEL", panel);
    q.replace("@SIDE", side);
    q.replace("@INPUT", input);
    q.replace("@SOLID", solid);
    q.replace("@R2", QString::number(t.radius + 2));
    q.replace("@R", QString::number(t.radius));
    return q;
}

// ------------------------------------------------------------ Iconos blancos
QIcon icon(const QString& name, const QColor& color, int size)
{
    static QHash<QString, QIcon> cache;
    const QString key = name + color.name(QColor::HexArgb) + QString::number(size);
    if (cache.contains(key))
        return cache.value(key);
    const qreal dpr = 2.0;
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    auto poly = [&p](std::initializer_list<QPointF> pts, bool close) {
        QPolygonF pg;
        for (const auto& q : pts)
            pg << q;
        if (close)
            p.drawPolygon(pg);
        else
            p.drawPolyline(pg);
    };
    auto line = [&p](double x1, double y1, double x2, double y2) { p.drawLine(QPointF(x1, y1), QPointF(x2, y2)); };

    if (name == "home") {
        poly({ { 3, 11 }, { 12, 3 }, { 21, 11 } }, false);
        p.drawRect(QRectF(6, 11, 12, 9));
    } else if (name == "box") {
        poly({ { 4, 8 }, { 12, 4 }, { 20, 8 }, { 20, 17 }, { 12, 21 }, { 4, 17 } }, true);
        poly({ { 4, 8 }, { 12, 12 }, { 20, 8 } }, false);
        line(12, 12, 12, 21);
    } else if (name == "download") {
        line(12, 4, 12, 15);
        poly({ { 7, 10 }, { 12, 15 }, { 17, 10 } }, false);
        line(5, 20, 19, 20);
    } else if (name == "play") {
        p.setBrush(color);
        poly({ { 8, 5 }, { 19, 12 }, { 8, 19 } }, true);
    } else if (name == "video") {
        p.drawRoundedRect(QRectF(3, 6, 18, 12), 3, 3);
        p.setBrush(color);
        poly({ { 10, 9 }, { 15, 12 }, { 10, 15 } }, true);
    } else if (name == "news") {
        p.drawRoundedRect(QRectF(4, 4, 16, 16), 2, 2);
        line(8, 9, 16, 9);
        line(8, 13, 16, 13);
        line(8, 17, 12, 17);
    } else if (name == "user") {
        p.drawEllipse(QPointF(12, 8), 4, 4);
        QPainterPath pp;
        pp.moveTo(4, 21);
        pp.cubicTo(4, 14, 20, 14, 20, 21);
        p.drawPath(pp);
    } else if (name == "shirt") {
        poly({ { 8, 4 }, { 4, 8 }, { 7, 11 }, { 8, 10 }, { 8, 20 }, { 16, 20 }, { 16, 10 }, { 17, 11 }, { 20, 8 }, { 16, 4 } }, true);
    } else if (name == "gear") {
        p.drawEllipse(QPointF(12, 12), 3, 3);
        p.drawEllipse(QPointF(12, 12), 6.5, 6.5);
        for (int k = 0; k < 8; ++k) {
            const double a = k * 3.14159265358979 / 4.0;
            line(12 + 6.5 * std::cos(a), 12 + 6.5 * std::sin(a), 12 + 9.5 * std::cos(a), 12 + 9.5 * std::sin(a));
        }
    } else if (name == "search") {
        p.drawEllipse(QPointF(11, 11), 6, 6);
        line(15.5, 15.5, 20, 20);
    } else if (name == "folder") {
        poly({ { 3, 6 }, { 10, 6 }, { 12, 8 }, { 21, 8 }, { 21, 19 }, { 3, 19 } }, true);
    } else if (name == "trash") {
        line(4, 7, 20, 7);
        p.drawRect(QRectF(6, 7, 12, 13));
        line(9, 4, 15, 4);
        line(10, 10, 10, 17);
        line(14, 10, 14, 17);
    } else if (name == "plus") {
        line(12, 5, 12, 19);
        line(5, 12, 19, 12);
    } else if (name == "heart") {
        QPainterPath pp;
        pp.moveTo(12, 20);
        pp.cubicTo(3, 13, 5, 5, 12, 9);
        pp.cubicTo(19, 5, 21, 13, 12, 20);
        p.drawPath(pp);
    } else if (name == "image") {
        p.drawRoundedRect(QRectF(3, 5, 18, 14), 2, 2);
        p.drawEllipse(QPointF(9, 10), 2, 2);
        poly({ { 3, 18 }, { 9, 13 }, { 14, 17 }, { 17, 14 }, { 21, 18 } }, false);
    } else if (name == "edit") {
        poly({ { 4, 20 }, { 5, 15 }, { 16, 4 }, { 20, 8 }, { 9, 19 } }, true);
        line(14, 6, 18, 10);
    } else if (name == "check") {
        poly({ { 5, 12 }, { 10, 17 }, { 19, 7 } }, false);
    } else if (name == "store") {
        p.drawEllipse(QPointF(12, 12), 9, 9);
        poly({ { 15.5, 8.5 }, { 13.5, 13.5 }, { 8.5, 15.5 }, { 10.5, 10.5 } }, true);
    } else if (name == "palette") {
        p.drawEllipse(QPointF(12, 12), 9, 9);
        p.setBrush(color);
        p.drawEllipse(QPointF(8, 10), 1.3, 1.3);
        p.drawEllipse(QPointF(12, 7), 1.3, 1.3);
        p.drawEllipse(QPointF(16, 10), 1.3, 1.3);
    } else if (name == "volume") {
        poly({ { 4, 9 }, { 8, 9 }, { 13, 5 }, { 13, 19 }, { 8, 15 }, { 4, 15 } }, true);
        QPainterPath a;
        a.moveTo(16, 9);
        a.cubicTo(18, 11, 18, 13, 16, 15);
        p.drawPath(a);
    } else if (name == "stop") {
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6, 6, 12, 12), 2.5, 2.5);
    } else if (name == "sun") {  // shaders
        p.drawEllipse(QPointF(12, 12), 4.2, 4.2);
        for (int i = 0; i < 8; ++i) {
            const double ang = i * 3.14159265358979 / 4.0;
            p.drawLine(QPointF(12 + 7.2 * std::cos(ang), 12 + 7.2 * std::sin(ang)), QPointF(12 + 9.8 * std::cos(ang), 12 + 9.8 * std::sin(ang)));
        }
    } else if (name == "dots") {  // tres puntos verticales
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(12, 5), 1.9, 1.9);
        p.drawEllipse(QPointF(12, 12), 1.9, 1.9);
        p.drawEllipse(QPointF(12, 19), 1.9, 1.9);
    } else if (name == "camera") {
        p.drawRoundedRect(QRectF(3, 7.5, 18, 12.5), 3, 3);
        p.drawEllipse(QPointF(12, 13.8), 3.6, 3.6);
        poly({ { 8.5, 7.5 }, { 10, 4.5 }, { 14, 4.5 }, { 15.5, 7.5 } }, false);
    } else if (name == "refresh") {
        QPainterPath ra;
        ra.arcMoveTo(QRectF(4.5, 4.5, 15, 15), 30);
        ra.arcTo(QRectF(4.5, 4.5, 15, 15), 30, 290);
        p.drawPath(ra);
        poly({ { 17.5, 2.5 }, { 18.5, 7.5 }, { 13.5, 8.2 } }, false);
    } else if (name == "chevl") {
        poly({ { 15, 5 }, { 8, 12 }, { 15, 19 } }, false);
    } else if (name == "chevr") {
        poly({ { 9, 5 }, { 16, 12 }, { 9, 19 } }, false);
    } else if (name == "eraser") {
        p.save();
        p.translate(12, 12);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-8, -4, 16, 8), 2, 2);
        line(-1, -4, -1, 4);
        p.restore();
    } else if (name == "bucket") {
        poly({ { 5, 11 }, { 11, 5 }, { 17, 11 }, { 11, 17 } }, true);
        p.drawEllipse(QPointF(19, 18), 1.6, 1.6);
    } else if (name == "picker") {
        line(5, 19, 14, 10);
        p.drawEllipse(QPointF(16, 8), 3, 3);
    } else if (name == "layers") {
        poly({ { 12, 4 }, { 21, 9 }, { 12, 14 }, { 3, 9 } }, true);
        poly({ { 3, 13 }, { 12, 18 }, { 21, 13 } }, false);
    } else if (name == "undo") {
        poly({ { 9, 6 }, { 4, 11 }, { 9, 16 } }, false);
        QPainterPath a;
        a.moveTo(4, 11);
        a.cubicTo(12, 6, 20, 8, 20, 18);
        p.drawPath(a);
    } else if (name == "redo") {
        poly({ { 15, 6 }, { 20, 11 }, { 15, 16 } }, false);
        QPainterPath a;
        a.moveTo(20, 11);
        a.cubicTo(12, 6, 4, 8, 4, 18);
        p.drawPath(a);
    } else {
        p.drawEllipse(QPointF(12, 12), 8, 8);
    }
    p.end();
    const QIcon ic(pm);
    cache.insert(key, ic);
    return ic;
}

QPixmap roundedPixmap(const QPixmap& src, int w, int h, int radius)
{
    const qreal dpr = 2.0;
    QPixmap out(int(w * dpr), int(h * dpr));
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, w, h), radius, radius);
    p.setClipPath(path);
    const QPixmap s = src.scaled(int(w * dpr), int(h * dpr), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    p.drawPixmap(QRectF(0, 0, w, h), s, QRectF((s.width() - w * dpr) / 2, (s.height() - h * dpr) / 2, w * dpr, h * dpr));
    return out;
}

// ------------------------------------------------------------------- Sonidos
#ifdef Q_OS_WIN
static QByteArray makeWav(const QString& n, double vol)
{
    struct Tone {
        double f, start, len, gain;
    };
    QList<Tone> tones;
    if (n == "note")
        tones = { { 880, 0, .1, 1 }, { 1175, .09, .2, 1 } };
    else if (n == "err")
        tones = { { 220, 0, .14, 1 }, { 165, .1, .2, 1 } };
    else if (n == "done")
        tones = { { 659, 0, .1, 1 }, { 880, .1, .1, 1 }, { 1175, .2, .3, 1 } };
    else if (n == "launch")
        tones = { { 330, 0, .1, 1 }, { 440, .1, .1, 1 }, { 660, .2, .22, 1 } };
    else
        tones = { { 520, 0, .07, 1 } };
    const int rate = 22050;
    double total = 0;
    for (const auto& t : tones)
        total = qMax(total, t.start + t.len + 0.05);
    const int count = int(total * rate);
    QByteArray pcm(count * 2, 0);
    auto* s = reinterpret_cast<qint16*>(pcm.data());
    for (int i = 0; i < count; ++i) {
        const double time = double(i) / rate;
        double v = 0;
        for (const auto& t : tones) {
            const double lt = time - t.start;
            if (lt < 0 || lt > t.len + 0.05)
                continue;
            const double env = qMin(1.0, lt / 0.008) * std::exp(-lt * (4.0 / t.len));
            v += std::sin(2 * 3.14159265358979 * t.f * lt) * env * t.gain;
        }
        v *= vol * 0.35;
        s[i] = qint16(qBound(-1.0, v, 1.0) * 32767);
    }
    QByteArray wav;
    QDataStream ds(&wav, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds.writeRawData("RIFF", 4);
    ds << quint32(36 + pcm.size());
    ds.writeRawData("WAVEfmt ", 8);
    ds << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
    ds.writeRawData("data", 4);
    ds << quint32(pcm.size());
    ds.writeRawData(pcm.constData(), pcm.size());
    return wav;
}
#endif

void playSound(const QString& name)
{
#ifdef Q_OS_WIN
    auto& cfg = Config::get();
    if (!cfg.value("sound", true).toBool())
        return;
    static QHash<QString, QByteArray> cache;
    const double vol = cfg.value("volume", 40).toInt() / 100.0;
    const QString key = name + QString::number(int(vol * 100));
    if (!cache.contains(key))
        cache.insert(key, makeWav(name, vol));
    typedef BOOL(WINAPI * PlaySoundFn)(LPCWSTR, HMODULE, DWORD);
    static PlaySoundFn fn = [] {
        HMODULE m = LoadLibraryW(L"winmm.dll");
        return m ? reinterpret_cast<PlaySoundFn>(reinterpret_cast<void*>(GetProcAddress(m, "PlaySoundW"))) : nullptr;
    }();
    if (fn) {
        const QByteArray& d = cache[key];
        fn(reinterpret_cast<LPCWSTR>(d.constData()), nullptr, 0x0004 /*SND_MEMORY*/ | 0x0001 /*SND_ASYNC*/ | 0x0002 /*SND_NODEFAULT*/);
    }
#else
    Q_UNUSED(name)
#endif
}

QIcon appIcon()
{
    static const QIcon ic = [] {
        QPixmap pm;
        pm.loadFromData(kSagiriIcon, sizeof(kSagiriIcon));
        return QIcon(pm);
    }();
    return ic;
}

QPushButton* makeButton(QWidget* parent, const QString& text, bool primary, const std::function<void()>& fn, const QString& iconName)
{
    QPushButton* b = primary ? new PrimaryButton(text, parent) : new QPushButton(text, parent);
    b->setProperty("primary", primary);
    b->setCursor(Qt::PointingHandCursor);
    if (!iconName.isEmpty()) {
        b->setIcon(icon(iconName, Qt::white, 18));
        b->setIconSize(QSize(18, 18));
    }
    QObject::connect(b, &QPushButton::clicked, parent, [fn]() { fn(); });
    return b;
}

void clearLayout(QLayout* l)
{
    while (QLayoutItem* it = l->takeAt(0)) {
        if (QWidget* w = it->widget()) {
            w->hide();
            w->deleteLater();  // no se borra al instante: puede estar dentro de su propia senal (clic)
        }
        delete it;
    }
}

// ---------------------------------------------------------------------- Red
Http& Http::get()
{
    static Http n;
    return n;
}

static QNetworkRequest makeRequest(const QUrl& u)
{
    QNetworkRequest r(u);
    r.setHeader(QNetworkRequest::UserAgentHeader, "SagiriPrism/1.0 (uso personal)");
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return r;
}

void Http::bytes(const QUrl& url, QObject* ctx, const std::function<void(const QByteArray&)>& cb)
{
    auto* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, ctx, [reply, cb]() { cb(reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray()); });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Http::json(const QUrl& url, QObject* ctx, const std::function<void(const QJsonDocument&)>& cb)
{
    bytes(url, ctx, [cb](const QByteArray& b) { cb(b.isEmpty() ? QJsonDocument() : QJsonDocument::fromJson(b)); });
}

// Peticion con clave de API (CurseForge). El segundo parametro del aviso es el codigo HTTP (0 si no hubo conexion).
void Http::postKeyed(const QUrl& url, const QByteArray& body, const QByteArray& apiKey, QObject* ctx, const std::function<void(const QJsonDocument&, int)>& cb)
{
    QNetworkRequest r = makeRequest(url);
    r.setRawHeader("x-api-key", apiKey);
    r.setRawHeader("Accept", "application/json");
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto* reply = m_nam.post(r, body);
    connect(reply, &QNetworkReply::finished, ctx, [reply, cb]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray b = reply->readAll();
        cb(b.isEmpty() ? QJsonDocument() : QJsonDocument::fromJson(b), status);
    });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Http::jsonKeyed(const QUrl& url, const QByteArray& apiKey, QObject* ctx, const std::function<void(const QJsonDocument&, int)>& cb)
{
    QNetworkRequest r = makeRequest(url);
    r.setRawHeader("x-api-key", apiKey);
    r.setRawHeader("Accept", "application/json");
    auto* reply = m_nam.get(r);
    connect(reply, &QNetworkReply::finished, ctx, [reply, cb]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray b = reply->readAll();
        cb(b.isEmpty() ? QJsonDocument() : QJsonDocument::fromJson(b), status);
    });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Http::post(const QUrl& url, const QByteArray& body, QObject* ctx, const std::function<void(const QJsonDocument&)>& cb)
{
    QNetworkRequest r = makeRequest(url);
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto* reply = m_nam.post(r, body);
    connect(reply, &QNetworkReply::finished, ctx, [reply, cb]() {
        const QByteArray b = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        cb(b.isEmpty() ? QJsonDocument() : QJsonDocument::fromJson(b));
    });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Http::pixmap(const QUrl& url, QObject* ctx, const std::function<void(const QPixmap&)>& cb)
{
    const QString key = url.toString();
    if (m_cache.contains(key)) {
        cb(m_cache.value(key));
        return;
    }
    bytes(url, ctx, [this, key, cb](const QByteArray& b) {
        QPixmap pm;
        if (!b.isEmpty() && pm.loadFromData(b)) {
            m_cache.insert(key, pm);
            cb(pm);
        }
    });
}

// ------------------------------------------------------------ Descargas (red con progreso)
void Http::download(const QUrl& url, QObject* ctx, const std::function<void(qint64, qint64)>& progress, const std::function<void(const QByteArray&)>& done)
{
    auto* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::downloadProgress, ctx, [progress](qint64 a, qint64 b) { progress(a, b); });
    connect(reply, &QNetworkReply::finished, ctx, [reply, done]() { done(reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray()); });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

Downloads& Downloads::get()
{
    static Downloads d;
    return d;
}

int Downloads::begin(const QString& title, const QString& status, const std::function<void()>& cancel)
{
    Item it;
    it.id = m_next++;
    it.title = title;
    it.status = status;
    it.cancel = cancel;
    m_items.prepend(it);
    emit changed();
    return it.id;
}

void Downloads::update(int id, qint64 done, qint64 total, const QString& status)
{
    for (auto& it : m_items) {
        if (it.id != id)
            continue;
        if (done >= 0) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (it.lastMs == 0) {
                it.lastMs = now;
                it.lastDone = done;
            } else if (now - it.lastMs >= 700) {
                const double inst = double(done - it.lastDone) * 1000.0 / double(now - it.lastMs);
                it.speed = it.speed <= 0 ? inst : it.speed * 0.6 + inst * 0.4;
                it.lastMs = now;
                it.lastDone = done;
            }
            it.done = done;
        }
        if (total >= 0)
            it.total = total;
        if (!status.isEmpty())
            it.status = status;
        emit changed();
        return;
    }
}

void Downloads::finish(int id, bool ok, const QString& message)
{
    for (auto& it : m_items) {
        if (it.id != id || it.state != Running)
            continue;
        it.state = ok ? Done : Failed;
        it.cancel = nullptr;
        if (ok && it.total > 0)
            it.done = it.total;
        it.status = message.isEmpty() ? (ok ? QObject::tr("Listo") : QObject::tr("Fallo")) : message;
        emit changed();
        emit finishedItem(it.title, ok, it.status);
        return;
    }
}

void Downloads::setCancel(int id, const std::function<void()>& cancel)
{
    for (auto& it : m_items) {
        if (it.id == id) {
            it.cancel = cancel;
            emit changed();
            return;
        }
    }
}

void Downloads::remove(int id)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id == id) {
            m_items.removeAt(i);
            emit changed();
            return;
        }
    }
}

void Downloads::clearFinished()
{
    for (int i = int(m_items.size()) - 1; i >= 0; --i) {
        if (m_items[i].state != Running)
            m_items.removeAt(i);
    }
    emit changed();
}

QString Downloads::speedText(double v)
{
    if (v <= 0)
        return QString();
    if (v >= 1024.0 * 1024.0)
        return QString::number(v / (1024.0 * 1024.0), 'f', 1) + " MB/s";
    return QString::number(v / 1024.0, 'f', 0) + " KB/s";
}

int Downloads::runningCount() const
{
    int n = 0;
    for (const auto& it : m_items)
        n += it.state == Running ? 1 : 0;
    return n;
}

// ------------------------------------------------------------ accesos directos
static bool makeShortcut(const QString& dir)
{
#ifdef Q_OS_WIN
    if (dir.isEmpty())
        return false;
    QDir().mkpath(dir);
    const QString lnk = QDir(dir).filePath("SagiriPrism.lnk");
    QFile::remove(lnk);
    return QFile::link(QCoreApplication::applicationFilePath(), lnk);  // en Windows crea un archivo .lnk
#else
    Q_UNUSED(dir);
    return false;
#endif
}

bool createDesktopShortcut()
{
    return makeShortcut(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
}

bool createStartMenuShortcut()
{
    return makeShortcut(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation));
}

// ------------------------------------------------------------ animaciones y desplazamiento
void fadeIn(QWidget* w, int delayMs)
{
    if (!w)
        return;
    auto* eff = new QGraphicsOpacityEffect(w);
    eff->setOpacity(0.0);
    w->setGraphicsEffect(eff);
    auto* a = new QPropertyAnimation(eff, "opacity", w);
    a->setDuration(280);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(a, &QPropertyAnimation::finished, w, [w]() { w->setGraphicsEffect(nullptr); });
    QTimer::singleShot(qMax(0, delayMs), a, [a]() { a->start(QAbstractAnimation::DeleteWhenStopped); });
}

namespace {
class SmoothScroll : public QObject {
   public:
    explicit SmoothScroll(QScrollArea* area) : QObject(area), m_area(area), m_anim(area->verticalScrollBar(), "value")
    {
        m_anim.setDuration(240);
        m_anim.setEasingCurve(QEasingCurve::OutCubic);
    }

   protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() != QEvent::Wheel)
            return false;
        auto* we = static_cast<QWheelEvent*>(e);
        if (we->modifiers() & Qt::ControlModifier)
            return false;
        QScrollBar* bar = m_area->verticalScrollBar();
        const int delta = we->angleDelta().y();
        if (!bar || bar->maximum() <= bar->minimum() || delta == 0)
            return false;
        const int base = m_anim.state() == QAbstractAnimation::Running ? m_target : bar->value();
        m_target = qBound(bar->minimum(), base - delta, bar->maximum());
        m_anim.stop();
        m_anim.setStartValue(bar->value());
        m_anim.setEndValue(m_target);
        m_anim.start();
        return true;
    }

   private:
    QScrollArea* m_area;
    QPropertyAnimation m_anim;
    int m_target = 0;
};
}  // namespace

void installSmoothScroll(QScrollArea* area)
{
    if (!area)
        return;
    auto* f = new SmoothScroll(area);
    area->viewport()->installEventFilter(f);
}

// ------------------------------------------------------------ barra de titulo de Windows
void tintTitleBar(QWidget* window, const Theme& t)
{
#ifdef Q_OS_WIN
    if (!window || !window->isWindow())
        return;
    static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm)
        return;
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static Fn setAttr = reinterpret_cast<Fn>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (!setAttr)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    auto ref = [](const QColor& c) { return DWORD(c.red() | (c.green() << 8) | (c.blue() << 16)); };
    const QColor bar = t.glass ? QColor("#20264a") : t.bg.darker(112);
    const BOOL dark = (t.bg.lightness() < 128 || t.glass) ? TRUE : FALSE;
    const DWORD cap = ref(bar), txt = ref(t.text), border = ref(bar);
    setAttr(hwnd, 20, &dark, sizeof(dark));   // modo oscuro inmersivo
    setAttr(hwnd, 35, &cap, sizeof(cap));     // color de la barra de titulo (Windows 11)
    setAttr(hwnd, 36, &txt, sizeof(txt));     // color del texto
    setAttr(hwnd, 34, &border, sizeof(border));  // color del borde
#else
    Q_UNUSED(window);
    Q_UNUSED(t);
#endif
}

// ------------------------------------------------------------ cristal liquido (iOS 26)
void paintSoftFrame(QPainter& p, const QRectF& r, qreal radius, const QColor& color, qreal strength, qreal pulse)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    const QRectF rr = r.adjusted(1, 1, -1, -1);
    const qreal s = qBound<qreal>(0.0, strength, 1.0);
    const qreal breathe = 0.78 + 0.22 * qBound<qreal>(0.0, pulse, 1.0);  // la luz sube y baja un poco
    for (int i = 6; i >= 1; --i) {  // difuminado: lineas anchas y muy transparentes que se notan hacia adentro
        QColor c = color;
        c.setAlphaF(qBound(0.0, 0.085 * s * breathe * (1.0 - (i - 1) / 6.0), 1.0));
        p.setPen(QPen(c, 1.0 + i * 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRoundedRect(rr, radius, radius);
    }
    QColor line = color;
    line.setAlphaF(qBound(0.0, 0.85 * s * breathe, 1.0));
    p.setPen(QPen(line, 1.5));
    p.drawRoundedRect(rr, radius, radius);
    p.restore();
}

void paintGlassRim(QPainter& p, const QRectF& r, qreal radius, qreal s)
{
    paintSoftFrame(p, r, radius, QColor(255, 255, 255), s, 0.5);
}

GlassFrame::GlassFrame(QWidget* parent) : QFrame(parent)
{
    m_hoverAnim = new QVariantAnimation(this);
    m_hoverAnim->setDuration(180);
    connect(m_hoverAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_hoverV = v.toDouble();
        update();
    });
    m_pulseAnim = new QVariantAnimation(this);
    m_pulseAnim->setDuration(2600);
    m_pulseAnim->setStartValue(0.0);
    m_pulseAnim->setKeyValueAt(0.5, 1.0);
    m_pulseAnim->setEndValue(0.0);
    m_pulseAnim->setEasingCurve(QEasingCurve::InOutSine);
    m_pulseAnim->setLoopCount(-1);
    connect(m_pulseAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_pulse = v.toDouble();
        update();
    });
}

void GlassFrame::setGlassRim(bool on)
{
    m_rim = on;
    if (on)
        m_pulseAnim->start();
    else
        m_pulseAnim->stop();
    update();
}

void GlassFrame::paintEvent(QPaintEvent* e)
{
    QFrame::paintEvent(e);
    const qreal strength = qMax(m_hoverEnabled ? m_hoverV * 0.7 : 0.0, m_rim ? 1.0 : 0.0);
    if (strength < 0.01)
        return;
    QPainter p(this);
    const QVariant rv = property("rimRadius");
    // las tarjetas de instancias llevan el color del launcher; el resto, blanco
    const QColor color = property("frameAccent").toBool() ? Config::get().theme().accent : QColor(255, 255, 255);
    paintSoftFrame(p, QRectF(rect()), rv.isValid() ? rv.toDouble() : 16.0, color, strength, m_rim ? m_pulse : 0.5);
}

void GlassFrame::enterEvent(QEnterEvent* e)
{
    m_hoverAnim->stop();
    m_hoverAnim->setStartValue(m_hoverV);
    m_hoverAnim->setEndValue(1.0);
    m_hoverAnim->start();
    QFrame::enterEvent(e);
}

void GlassFrame::leaveEvent(QEvent* e)
{
    m_hoverAnim->stop();
    m_hoverAnim->setStartValue(m_hoverV);
    m_hoverAnim->setEndValue(0.0);
    m_hoverAnim->start();
    QFrame::leaveEvent(e);
}

RailButton::RailButton(QWidget* parent) : QPushButton(parent)
{
    m_pulseAnim = new QVariantAnimation(this);
    m_pulseAnim->setDuration(2600);
    m_pulseAnim->setStartValue(0.0);
    m_pulseAnim->setKeyValueAt(0.5, 1.0);
    m_pulseAnim->setEndValue(0.0);
    m_pulseAnim->setEasingCurve(QEasingCurve::InOutSine);
    m_pulseAnim->setLoopCount(-1);
    connect(m_pulseAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_pulse = v.toDouble();
        update();
    });
    connect(this, &QPushButton::toggled, this, [this](bool on) {
        if (on)
            m_pulseAnim->start();
        else
            m_pulseAnim->stop();
        update();
    });
}

void RailButton::paintEvent(QPaintEvent* e)
{
    QPushButton::paintEvent(e);
    if (isChecked()) {
        QPainter p(this);
        const QColor color = property("frameAccent").toBool() ? Config::get().theme().accent : QColor(255, 255, 255);
        paintSoftFrame(p, QRectF(rect()), 12.0, color, 1.0, m_pulse);
    }
}

IconRailButton::IconRailButton(QWidget* parent) : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFixedSize(40, 40);
    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(180);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_h = v.toDouble();
        update();
    });
    m_pulseAnim = new QVariantAnimation(this);
    m_pulseAnim->setDuration(2600);
    m_pulseAnim->setStartValue(0.0);
    m_pulseAnim->setKeyValueAt(0.5, 1.0);
    m_pulseAnim->setEndValue(0.0);
    m_pulseAnim->setEasingCurve(QEasingCurve::InOutSine);
    m_pulseAnim->setLoopCount(-1);
    connect(m_pulseAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_pulse = v.toDouble();
        update();
    });
    connect(this, &QPushButton::toggled, this, [this](bool on) {
        if (on)
            m_pulseAnim->start();
        else
            m_pulseAnim->stop();
        update();
    });
}

void IconRailButton::enterEvent(QEnterEvent* e)
{
    m_anim->stop();
    m_anim->setStartValue(m_h);
    m_anim->setEndValue(1.0);
    m_anim->start();
    QPushButton::enterEvent(e);
}

void IconRailButton::leaveEvent(QEvent* e)
{
    m_anim->stop();
    m_anim->setStartValue(m_h);
    m_anim->setEndValue(0.0);
    m_anim->start();
    QPushButton::leaveEvent(e);
}

void IconRailButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme t = Config::get().theme();
    const QRectF r = QRectF(rect()).adjusted(3, 3, -3, -3);
    const qreal radius = 10.0;
    QPainterPath clip;
    clip.addRoundedRect(r, radius, radius);
    p.save();
    p.setClipPath(clip);
    if (!m_pm.isNull())
        p.drawPixmap(r, m_pm, QRectF(m_pm.rect()));
    else
        p.fillRect(r, t.panel2);
    if (m_h > 0.01)  // al pasar el raton se aclara un poco
        p.fillRect(r, QColor(255, 255, 255, int(34 * m_h)));
    p.restore();
    p.setBrush(Qt::NoBrush);
    if (isChecked()) {  // instancia abierta: aro del color del launcher con un halo suave que respira
        QColor glow = t.accent;
        glow.setAlphaF(0.16 + 0.10 * m_pulse);
        p.setPen(QPen(glow, 5.0));
        p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
        p.setPen(QPen(t.accent, 2.0));
        p.drawRoundedRect(r.adjusted(-1.5, -1.5, 1.5, 1.5), radius + 1.5, radius + 1.5);
    } else {
        p.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
        p.drawRoundedRect(r, radius, radius);
    }
}

// ------------------------------------------------------------ elementos animados (Uiverse.io)
// Interruptor adaptado de:
// From Uiverse.io by njesenberger - https://uiverse.io/njesenberger/friendly-otter-40
// MIT License, Copyright (c) njesenberger (Nicolas Jesenberger)
//
// Casilla adaptada de:
// From Uiverse.io by Galahhad - https://uiverse.io/Galahhad/sweet-ape-100
// MIT License, Copyright (c) https://ant.design/components/checkbox, Galahhad (Galahad)
//
// Boton de ajustes adaptado de:
// From Uiverse.io by vinodjangid07 - https://uiverse.io/vinodjangid07/nasty-moose-44
// MIT License, Copyright (c) vinodjangid07 (Vinod Jangid)
//
// Se conservan la forma y las animaciones originales; los colores salen del tema de SagiriPrism.
namespace {

QEasingCurve cssCurve(qreal x1, qreal y1, qreal x2, qreal y2)
{
    QEasingCurve e(QEasingCurve::BezierSpline);
    e.addCubicBezierSegment(QPointF(x1, y1), QPointF(x2, y2), QPointF(1.0, 1.0));
    return e;
}

qreal easeCss(qreal u)  // transition por defecto de CSS: ease
{
    static const QEasingCurve e = cssCurve(0.25, 0.1, 0.25, 1.0);
    return e.valueForProgress(qBound<qreal>(0.0, u, 1.0));
}

QColor mixColor(const QColor& a, const QColor& b, qreal u)
{
    u = qBound<qreal>(0.0, u, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * u, a.greenF() + (b.greenF() - a.greenF()) * u,
                            a.blueF() + (b.blueF() - a.blueF()) * u, a.alphaF() + (b.alphaF() - a.alphaF()) * u);
}

QPainterPath switchBackground()  // forma de nube del interruptor (viewBox 292 x 142)
{
    QPainterPath p;
    p.moveTo(71, 142);
    p.cubicTo(31.7878, 142, 0, 110.212, 0, 71);
    p.cubicTo(0, 31.7878, 31.7878, 0, 71, 0);
    p.cubicTo(110.212, 0, 119, 30, 146, 30);
    p.cubicTo(173, 30, 182, 0, 221, 0);
    p.cubicTo(260, 0, 292, 31.7878, 292, 71);
    p.cubicTo(292, 110.212, 260.212, 142, 221, 142);
    p.cubicTo(181.788, 142, 173, 112, 146, 112);
    p.cubicTo(119, 112, 110.212, 142, 71, 142);
    p.closeSubpath();
    return p;
}

void startTo(QVariantAnimation* a, qreal from, qreal to)
{
    a->stop();
    a->setStartValue(from);
    a->setEndValue(to);
    a->start();
}

}  // namespace

// ---- interruptor
SwitchBox::SwitchBox(QWidget* parent) : QCheckBox(parent)
{
    init();
}

SwitchBox::SwitchBox(const QString& text, QWidget* parent) : QCheckBox(text, parent)
{
    init();
}

void SwitchBox::init()
{
    setProperty("switch", true);
    setCursor(Qt::PointingHandCursor);
    m_target = isChecked() ? 1.0 : 0.0;
    m_c = m_k = m_f = m_target;
    m_clock = new QVariantAnimation(this);
    m_clock->setStartValue(0.0);
    m_clock->setEndValue(700.0);
    m_clock->setDuration(700);
    connect(m_clock, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        const qreal ms = v.toDouble();
        m_c = m_c0 + (m_target - m_c0) * easeCss(ms / 600.0);  // la barra central tarda .6 s
        m_k = m_k0 + (m_target - m_k0) * easeCss(ms / 450.0);  // los circulos .45 s
        m_f = m_f0 + (m_target - m_f0) * easeCss(ms / 400.0);  // el color .4 s
        update();
    });
    connect(this, &QCheckBox::toggled, this, [this](bool on) { retarget(on); });
}

void SwitchBox::retarget(bool on)
{
    m_target = on ? 1.0 : 0.0;
    if (!isVisible()) {  // sin animacion mientras la pagina aun no se ve
        m_clock->stop();
        m_c = m_k = m_f = m_target;
        update();
        return;
    }
    m_c0 = m_c;
    m_k0 = m_k;
    m_f0 = m_f;
    m_clock->stop();
    m_clock->start();
}

void SwitchBox::paintEvent(QPaintEvent*)
{
    QStylePainter sp(this);
    QStyleOptionButton opt;
    initStyleOption(&opt);
    const QRect ind = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, this);
    QStyleOptionButton lab = opt;
    lab.rect = style()->subElementRect(QStyle::SE_CheckBoxContents, &opt, this);
    sp.drawControl(QStyle::CE_CheckBoxLabel, lab);
    if (!isEnabled())
        sp.setOpacity(0.45);

    const Theme t = Config::get().theme();
    const qreal dpr = devicePixelRatioF();
    const QSize px(qMax(8, int(ind.width() * dpr)), qMax(8, int(ind.height() * dpr)));
    const qreal sc = qreal(px.width()) / 292.0;
    const qreal oy = (px.height() - 142.0 * sc) / 2.0;
    const QColor inactive = t.panel2.lighter(165), active = t.accent;

    QImage frame(px, QImage::Format_ARGB32_Premultiplied);
    frame.fill(Qt::transparent);
    QPainter p(&frame);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(0, oy);
    p.scale(sc, sc);
    p.setPen(Qt::NoPen);
    p.setBrush(mixColor(inactive, active, m_f));  // fondo de nube
    p.drawPath(switchBackground());
    p.setBrush(mixColor(inactive, QColor(255, 255, 255), m_f));  // barra "encendido" (a la izquierda)
    p.drawRoundedRect(QRectF(64, 39, 12, 64), 6, 6);
    QPainterPath ring;  // anillo "apagado" (a la derecha)
    ring.setFillRule(Qt::OddEvenFill);
    ring.addEllipse(QPointF(221, 71), 32, 32);
    ring.addEllipse(QPointF(221, 71), 20, 20);
    p.setBrush(mixColor(QColor(234, 234, 236, 210), active, m_f));
    p.drawPath(ring);
    p.end();

    // la "gota": tres formas blancas desenfocadas y recortadas por umbral, como el filtro goo del original
    if (m_cache.isNull() || m_cacheSize != px || !qFuzzyCompare(m_cacheC + 1, m_c + 1) || !qFuzzyCompare(m_cacheK + 1, m_k + 1)) {
        QImage shapes(px, QImage::Format_ARGB32_Premultiplied);
        shapes.fill(Qt::transparent);
        QPainter gp(&shapes);
        gp.setRenderHint(QPainter::Antialiasing);
        gp.setPen(Qt::NoPen);
        gp.setBrush(Qt::white);
        gp.translate(0, oy);
        gp.scale(sc, sc);
        const qreal sl = 1.0 - m_k, sr = m_k;  // los circulos se encogen hacia el centro (146, 71)
        gp.drawRoundedRect(QRectF(13 + 150 * m_c, 42, 116, 58), 29, 29);
        if (sl > 0.002)
            gp.drawEllipse(QPointF(146 - 75 * sl, 71), 57 * sl, 57 * sl);
        if (sr > 0.002)
            gp.drawEllipse(QPointF(146 + 75 * sr, 71), 57 * sr, 57 * sr);
        gp.end();

        const int W = shapes.width(), H = shapes.height();
        std::vector<float> a(size_t(W) * H), tmp(size_t(W) * H);
        for (int y = 0; y < H; ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(shapes.constScanLine(y));
            for (int x = 0; x < W; ++x)
                a[size_t(y) * W + x] = qAlpha(line[x]) / 255.0f;
        }
        const float sigma = float(10.0 * sc);
        const int r = qMax(1, int(std::ceil(sigma * 3.0f)));
        std::vector<float> kern(size_t(2 * r + 1));
        float sum = 0;
        for (int i = -r; i <= r; ++i) {
            kern[size_t(i + r)] = std::exp(-float(i * i) / (2.0f * sigma * sigma));
            sum += kern[size_t(i + r)];
        }
        for (auto& v : kern)
            v /= sum;
        for (int y = 0; y < H; ++y) {  // desenfoque horizontal
            for (int x = 0; x < W; ++x) {
                float acc = 0;
                for (int i = -r; i <= r; ++i) {
                    const int xx = x + i;
                    if (xx >= 0 && xx < W)
                        acc += a[size_t(y) * W + xx] * kern[size_t(i + r)];
                }
                tmp[size_t(y) * W + x] = acc;
            }
        }
        for (int y = 0; y < H; ++y) {  // desenfoque vertical
            for (int x = 0; x < W; ++x) {
                float acc = 0;
                for (int i = -r; i <= r; ++i) {
                    const int yy = y + i;
                    if (yy >= 0 && yy < H)
                        acc += tmp[size_t(yy) * W + x] * kern[size_t(i + r)];
                }
                a[size_t(y) * W + x] = acc;
            }
        }
        m_cache = QImage(px, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < H; ++y) {
            QRgb* line = reinterpret_cast<QRgb*>(m_cache.scanLine(y));
            for (int x = 0; x < W; ++x) {
                const float v = qBound(0.0f, 18.0f * a[size_t(y) * W + x] - 7.0f, 1.0f);  // matriz de color: alfa * 18 - 7
                const int g = int(v * 255.0f + 0.5f);
                line[x] = qRgba(g, g, g, g);
            }
        }
        m_cacheSize = px;
        m_cacheC = m_c;
        m_cacheK = m_k;
    }
    QPainter fp(&frame);
    fp.drawImage(0, 0, m_cache);
    fp.end();
    frame.setDevicePixelRatio(dpr);
    sp.drawImage(ind.topLeft(), frame);
}

// ---- casilla de verificacion
UiCheckBox::UiCheckBox(QWidget* parent) : QCheckBox(parent)
{
    init();
}

UiCheckBox::UiCheckBox(const QString& text, QWidget* parent) : QCheckBox(text, parent)
{
    init();
}

void UiCheckBox::init()
{
    setProperty("uicheck", true);
    setCursor(Qt::PointingHandCursor);
    m_fill = isChecked() ? 1.0 : 0.0;
    m_mark = isChecked() ? 1.2 : 0.0;
    m_markOpacity = isChecked() ? 1.0 : 0.0;
    m_hoverAnim = new QVariantAnimation(this);
    m_hoverAnim->setDuration(300);
    m_hoverAnim->setEasingCurve(cssCurve(0.25, 0.1, 0.25, 1.0));
    connect(m_hoverAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_hover = v.toDouble();
        update();
    });
    m_fillAnim = new QVariantAnimation(this);
    m_fillAnim->setDuration(300);
    m_fillAnim->setEasingCurve(cssCurve(0.25, 0.1, 0.25, 1.0));
    connect(m_fillAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_fill = v.toDouble();
        update();
    });
    m_markAnim = new QVariantAnimation(this);
    connect(m_markAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        const qreal ms = v.toDouble();  // al marcar: espera .1 s y rebota en .2 s; al desmarcar: .1 s
        static const QEasingCurve in = cssCurve(0.12, 0.4, 0.29, 1.46);
        static const QEasingCurve out = cssCurve(0.71, -0.46, 0.88, 0.6);
        if (isChecked()) {
            const qreal u = qBound<qreal>(0.0, (ms - 100.0) / 200.0, 1.0);
            m_mark = 1.2 * in.valueForProgress(u);
            m_markOpacity = ms >= 100.0 ? 1.0 : 0.0;
        } else {
            const qreal u = qBound<qreal>(0.0, ms / 100.0, 1.0);
            m_mark = m_markFrom * (1.0 - out.valueForProgress(u));
            m_markOpacity = m_markFrom > 0 ? qBound<qreal>(0.0, 1.0 - u, 1.0) : 0.0;
        }
        update();
    });
    m_haloAnim = new QVariantAnimation(this);
    m_haloAnim->setDuration(500);
    m_haloAnim->setStartValue(0.0);
    m_haloAnim->setEndValue(1.0);
    m_haloAnim->setEasingCurve(cssCurve(0.12, 0.4, 0.29, 1.46));
    connect(m_haloAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_halo = v.toDouble();
        update();
    });
    connect(m_haloAnim, &QVariantAnimation::finished, this, [this]() {
        m_halo = -1;
        update();
    });
    connect(this, &QCheckBox::toggled, this, [this](bool on) {
        if (!isVisible()) {
            m_fill = on ? 1.0 : 0.0;
            m_mark = on ? 1.2 : 0.0;
            m_markOpacity = on ? 1.0 : 0.0;
            update();
            return;
        }
        startTo(m_fillAnim, m_fill, on ? 1.0 : 0.0);
        m_markFrom = m_mark;
        m_markAnim->stop();
        m_markAnim->setStartValue(0.0);
        m_markAnim->setEndValue(on ? 300.0 : 100.0);
        m_markAnim->setDuration(on ? 300 : 100);
        m_markAnim->start();
        if (on && m_pressOff)  // el halo solo aparece cuando se marca con el raton
            startTo(m_haloAnim, 0.0, 1.0);
        m_pressOff = false;
    });
}

void UiCheckBox::mousePressEvent(QMouseEvent* e)
{
    m_pressOff = !isChecked();
    QCheckBox::mousePressEvent(e);
}

void UiCheckBox::enterEvent(QEnterEvent* e)
{
    startTo(m_hoverAnim, m_hover, 1.0);
    QCheckBox::enterEvent(e);
}

void UiCheckBox::leaveEvent(QEvent* e)
{
    startTo(m_hoverAnim, m_hover, 0.0);
    QCheckBox::leaveEvent(e);
}

void UiCheckBox::paintEvent(QPaintEvent*)
{
    QStylePainter sp(this);
    QStyleOptionButton opt;
    initStyleOption(&opt);
    const QRect ind = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, this);
    QStyleOptionButton lab = opt;
    lab.rect = style()->subElementRect(QStyle::SE_CheckBoxContents, &opt, this);
    sp.drawControl(QStyle::CE_CheckBoxLabel, lab);
    if (!isEnabled())
        sp.setOpacity(0.5);
    sp.setRenderHint(QPainter::Antialiasing);

    const Theme t = Config::get().theme();
    const QColor primary = t.accent;
    QColor idleBorder = t.muted;
    idleBorder.setAlpha(150);
    const QRectF box = QRectF(ind).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal d = box.width();
    const qreal radius = 5.0;
    // halo (el anillo que se expande y se desvanece al marcar)
    if (m_halo >= 0.0) {
        const qreal spread = d / 2.5 * qMax<qreal>(0.0, m_halo);
        const qreal alpha = qBound<qreal>(0.0, 1.0 - m_halo, 1.0);
        QPainterPath outer, inner;
        outer.addRoundedRect(box.adjusted(-spread, -spread, spread, spread), radius + spread, radius + spread);
        inner.addRoundedRect(box, radius, radius);
        QColor hc = primary;
        hc.setAlphaF(alpha);
        sp.setPen(Qt::NoPen);
        sp.setBrush(hc);
        sp.drawPath(outer.subtracted(inner));
    }
    // caja
    const QColor bg = mixColor(t.panel, primary, m_fill);
    const QColor border = mixColor(mixColor(idleBorder, primary, m_hover), QColor(0, 0, 0, 0), m_fill);
    sp.setBrush(bg);
    sp.setPen(QPen(border, 1.0));
    sp.drawRoundedRect(box, radius, radius);
    // marca: dos bordes de 4x7 px girados 45 grados
    if (m_mark > 0.001 && m_markOpacity > 0.001) {
        sp.save();
        sp.setOpacity(sp.opacity() * m_markOpacity);
        sp.translate(box.left() + d * 0.5, box.top() + d * 0.4);
        sp.rotate(45);
        sp.scale(m_mark, m_mark);
        QPainterPath tick;
        tick.moveTo(1, -3.5);
        tick.lineTo(1, 2.5);
        tick.lineTo(-2, 2.5);
        sp.setBrush(Qt::NoBrush);
        sp.setPen(QPen(QColor(255, 255, 255), 2.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        sp.drawPath(tick);
        sp.restore();
    }
}

// ---- boton de ajustes
SettingsButton::SettingsButton(QWidget* parent) : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFixedSize(45, 45);
    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(300);
    m_anim->setEasingCurve(cssCurve(0.25, 0.1, 0.25, 1.0));
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_p = v.toDouble();
        update();
    });
}

void SettingsButton::enterEvent(QEnterEvent* e)
{
    startTo(m_anim, m_p, 1.0);
    QPushButton::enterEvent(e);
}

void SettingsButton::leaveEvent(QEvent* e)
{
    startTo(m_anim, m_p, 0.0);
    QPushButton::leaveEvent(e);
}

void SettingsButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled())
        p.setOpacity(0.5);
    const Theme t = Config::get().theme();
    const qreal side = qMin(width(), height());
    const qreal s = side / 45.0;
    const QRectF all((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    const QRectF box = all.adjusted(2 * s, 2 * s, -2 * s, -2 * s);  // el aro de 2 px queda dentro del boton
    // aro (box-shadow 0 0 0 2px) y fondo
    const QColor ring = isChecked() ? QColor(255, 255, 255, 235) : t.accent.lighter(175);
    p.setPen(QPen(ring, 2 * s));
    p.setBrush(t.accent);
    p.drawRoundedRect(box.adjusted(-s, -s, s, s), 12 * s, 12 * s);
    // tres barras de 22.5 x 2 px con un punto que se desliza
    p.save();
    p.translate(all.center());
    p.scale(s, s);
    p.translate(-22.5, -22.5);
    for (int i = 0; i < 3; ++i) {
        const qreal y = 13.5 + i * 8.0;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 235));
        p.drawRoundedRect(QRectF(11.25, y, 22.5, 2.0), 2, 2);
        const qreal dx = (i == 1) ? (4.0 - 8.0 * m_p) : (-4.0 + 8.0 * m_p);
        const QPointF c(22.5 + dx, y + 1.0);
        QRadialGradient glow(c, 8.0);  // box-shadow 0 0 5px white
        glow.setColorAt(0.0, QColor(255, 255, 255, 150));
        glow.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(glow);
        p.drawEllipse(c, 8.0, 8.0);
        p.setBrush(QColor(255, 255, 255));  // borde blanco de 2 px
        p.drawEllipse(c, 3.0, 3.0);
        p.setBrush(t.accent.lighter(115));
        p.drawEllipse(c, 1.0, 1.0);
    }
    p.restore();
}

// ---- menu en forma de tarjeta
// From Uiverse.io by nazar-gavrylyk - https://uiverse.io/nazar-gavrylyk/terrible-gecko-91
// MIT License, Copyright (c) nazar-gavrylyk (Nazar)
// (la forma, el degradado, la animacion al pasar el raton y los grupos con separador son del original; los colores salen del tema)
CardMenu::CardMenu(QWidget* parent) : QMenu(parent)
{
    setObjectName("cardMenu");
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::FramelessWindowHint);
    setWindowFlag(Qt::NoDropShadowWindowHint);
    setMinimumWidth(200);
    m_anim = new QVariantAnimation(this);
    m_anim->setStartValue(0.0);
    m_anim->setEndValue(1.0);
    m_anim->setDuration(300);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);  // transition: all .3s ease-out
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_t = v.toDouble();
        update();
    });
    connect(this, &QMenu::hovered, this, [this](QAction* a) { hoverTo(a); });
}

void CardMenu::hoverTo(QAction* a)
{
    if (a == m_cur)
        return;
    m_prev = m_cur;
    m_cur = a;
    m_t = 0.0;
    m_anim->stop();
    m_anim->start();
}

void CardMenu::leaveEvent(QEvent* e)
{
    hoverTo(nullptr);
    QMenu::leaveEvent(e);
}

void CardMenu::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme t = Config::get().theme();
    const QRectF card = QRectF(rect()).adjusted(1, 1, -1, -1);
    QColor base = t.panel2;
    base.setAlpha(255);
    const QColor tail = mixColor(base, t.accent, 0.16);  // del color del panel a un tono con algo de acento (139 grados)
    QLinearGradient g(card.topLeft(), card.bottomRight());
    g.setColorAt(0.0, base);
    g.setColorAt(1.0, tail);
    p.setPen(QPen(QColor(255, 255, 255, 28), 1.0));
    p.setBrush(g);
    p.drawRoundedRect(card, 10, 10);

    QColor line = t.text;
    line.setAlpha(46);
    const QColor accentLight = t.accent.lighter(150);
    QAction* active = activeAction();
    const QList<QAction*> acts = actions();
    for (QAction* a : acts) {
        const QRectF r = QRectF(actionGeometry(a));
        if (a->isSeparator()) {
            p.setPen(QPen(line, 1.5));
            const qreal y = r.center().y();
            p.drawLine(QPointF(card.left() + 2, y), QPointF(card.right() - 2, y));
            continue;
        }
        const bool danger = a->property("danger").toBool();
        const bool special = a->property("special").toBool();
        qreal h = 0.0;
        if (a == m_cur)
            h = m_t;
        else if (a == m_prev)
            h = 1.0 - m_t;
        if (a == active && m_cur != active)
            h = 1.0;  // por si el raton entro sin avisar
        if (!a->isEnabled())
            h = 0.0;
        QRectF rr = r.adjusted(0, 0, 0, 0);
        rr.translate(1.0 * h, -1.0 * h);  // translate(1px, -1px)
        if (h > 0.001) {
            QColor bg = danger ? QColor(142, 42, 42) : (special ? mixColor(base, t.accent, 0.35) : t.accent);
            bg.setAlphaF(bg.alphaF() * h);
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(rr, 6, 6);
        }
        QColor fg = special ? accentLight : t.muted;
        if (!special)
            fg = mixColor(t.muted, QColor(255, 255, 255), h);
        if (!a->isEnabled())
            fg.setAlpha(110);
        // icono (19 px) del color del texto
        const qreal ix = rr.left() + 10, iy = rr.center().y() - 9.5;
        if (!a->icon().isNull()) {
            QPixmap pm = a->icon().pixmap(QSize(19, 19), devicePixelRatioF());
            QPainter ip(&pm);
            ip.setCompositionMode(QPainter::CompositionMode_SourceIn);
            ip.fillRect(pm.rect(), fg);
            ip.end();
            p.drawPixmap(QPointF(ix, iy), pm);
        }
        QFont f = font();
        f.setWeight(QFont::DemiBold);  // font-weight: 600
        p.setFont(f);
        p.setPen(fg);
        const QRectF tr(rr.left() + 10 + 19 + 10, rr.top(), rr.width() - 10 - 19 - 10 - (a->menu() ? 26 : 10), rr.height());
        p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, QFontMetricsF(f).elidedText(a->text().remove('&'), Qt::ElideRight, tr.width()));
        if (a->menu()) {  // flecha de submenu
            p.setPen(QPen(fg, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const qreal ax = rr.right() - 14, ay = rr.center().y();
            p.drawPolyline(QPolygonF({ QPointF(ax - 2, ay - 4), QPointF(ax + 2, ay), QPointF(ax - 2, ay + 4) }));
        }
    }
}

// ---- boton principal
// From Uiverse.io by felipesntr - https://uiverse.io/felipesntr/strange-bobcat-47
// MIT License, Copyright (c) felipesntr (Felipe Santos)
// (borde de 2 px, esquinas de .9em, relleno que cambia a un tono mas fuerte en .2 s, icono y texto en negrita centrados)
PrimaryButton::PrimaryButton(const QString& text, QWidget* parent) : QPushButton(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(200);
    m_anim->setEasingCurve(QEasingCurve::InOutQuad);  // transition: all ease-in-out .2s
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_h = v.toDouble();
        update();
    });
}

QSize PrimaryButton::sizeHint() const
{
    QFont f = font();
    f.setWeight(QFont::DemiBold);
    const QFontMetrics fm(f);
    const int em = qMax(12, fm.height() * 4 / 5);
    const int iconW = icon().isNull() ? 0 : iconSize().width() + (text().isEmpty() ? 0 : 8);
    const int textW = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const int contentH = qMax(fm.height(), icon().isNull() ? 0 : iconSize().height());
    return QSize(int(em * 1.0 + iconW + textW + em * 1.2) + 4, int(contentH + em * 0.8 * 2) + 4);
}

void PrimaryButton::enterEvent(QEnterEvent* e)
{
    startTo(m_anim, m_h, 1.0);
    QPushButton::enterEvent(e);
}

void PrimaryButton::leaveEvent(QEvent* e)
{
    startTo(m_anim, m_h, 0.0);
    QPushButton::leaveEvent(e);
}

void PrimaryButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled())
        p.setOpacity(0.5);
    const Theme t = Config::get().theme();
    const QColor border = t.accent;
    QColor bg = mixColor(t.accent, t.accent.darker(140), m_h);  // el relleno se oscurece al pasar el raton; el borde no
    if (isDown())
        bg = bg.darker(115);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    const qreal radius = qMin(r.height() / 2.0, 14.0);
    p.setPen(QPen(border, 2.0));
    p.setBrush(bg);
    p.drawRoundedRect(r, radius, radius);
    QFont f = font();
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    const QFontMetrics fm(f);
    const int textW = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const int iw = icon().isNull() ? 0 : iconSize().width();
    const int gap = (iw > 0 && textW > 0) ? 8 : 0;
    const qreal total = iw + gap + textW;
    qreal x = (width() - total) / 2.0;
    if (iw > 0) {
        QPixmap pm = icon().pixmap(iconSize(), devicePixelRatioF());
        QPainter ip(&pm);
        ip.setCompositionMode(QPainter::CompositionMode_SourceIn);
        ip.fillRect(pm.rect(), t.onAccent);
        ip.end();
        p.drawPixmap(QPointF(x, (height() - iconSize().height()) / 2.0), pm);
        x += iw + gap;
    }
    p.setPen(t.onAccent);
    p.drawText(QRectF(x, 0, textW + 2, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
}

// ---- foto de perfil redonda
RoundAvatarButton::RoundAvatarButton(QWidget* parent) : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(250);
    m_anim->setEasingCurve(cssCurve(0.25, 0.1, 0.25, 1.0));
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_h = v.toDouble();
        update();
    });
}

void RoundAvatarButton::enterEvent(QEnterEvent* e)
{
    startTo(m_anim, m_h, 1.0);
    QPushButton::enterEvent(e);
}

void RoundAvatarButton::leaveEvent(QEvent* e)
{
    startTo(m_anim, m_h, 0.0);
    QPushButton::leaveEvent(e);
}

void RoundAvatarButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme t = Config::get().theme();
    const qreal side = qMin(width(), height());
    const QRectF all((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    const QRectF face = all.adjusted(3, 3, -3, -3);
    QPainterPath clip;
    clip.addEllipse(face);
    p.save();
    p.setClipPath(clip);
    const QPixmap pm = icon().pixmap(QSize(int(face.width()), int(face.height())), devicePixelRatioF());
    if (!pm.isNull())
        p.drawPixmap(face.toRect(), pm);
    else
        p.fillRect(face, t.panel2);
    p.restore();
    QColor ring = isChecked() ? QColor(255, 255, 255, 230) : t.accent;
    ring.setAlphaF(isChecked() ? 0.9 : m_h);  // el aro aparece al pasar el raton
    p.setPen(QPen(ring, 2.0));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(all.adjusted(1, 1, -1, -1));
}

// ------------------------------------------------------------ visor de skin con animacion de inactividad
SkinView::SkinView(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(240, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
    m_clock.start();
    m_timer = new QTimer(this);
    m_timer->setInterval(33);  // unos 30 cuadros por segundo
    connect(m_timer, &QTimer::timeout, this, [this]() {
        const qint64 since = m_clock.elapsed() - m_lastInteract;
        if (!m_drag && since > 1100)  // antes de la inactividad no hace falta redibujar
            update();
    });
}

void SkinView::setSkin(const QImage& texture, bool slim)
{
    m_tex = texture;
    m_slim = slim;
    update();
}

void SkinView::setCape(const QImage& cape)
{
    m_cape = cape;
    update();
}

void SkinView::showEvent(QShowEvent* e)
{
    m_timer->start();
    QWidget::showEvent(e);
}

void SkinView::hideEvent(QHideEvent* e)
{
    m_timer->stop();
    QWidget::hideEvent(e);
}

void SkinView::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) {
        m_drag = true;
        m_last = e->pos();
        m_lastInteract = m_clock.elapsed();
        setCursor(Qt::ClosedHandCursor);
    }
}

void SkinView::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_drag)
        return;
    const QPoint d = e->pos() - m_last;
    m_last = e->pos();
    m_yaw += d.x() * 0.6;
    m_pitch = qBound(-25.0, m_pitch - d.y() * 0.3, 30.0);
    m_lastInteract = m_clock.elapsed();
    update();
}

void SkinView::mouseReleaseEvent(QMouseEvent*)
{
    m_drag = false;
    m_lastInteract = m_clock.elapsed();
    setCursor(Qt::OpenHandCursor);
}

void SkinView::mouseDoubleClickEvent(QMouseEvent*)
{
    m_yaw = 0;
    m_pitch = 2;
    m_lastInteract = m_clock.elapsed();
    update();
}

void SkinView::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    if (m_tex.isNull())
        return;
    const qint64 now = m_clock.elapsed();
    const double since = double(now - m_lastInteract) / 1000.0;
    double idle = qBound(0.0, (since - 1.2) / 1.5, 1.0);  // entra poco a poco tras 1.2 s sin tocar
    idle = idle * idle * (3.0 - 2.0 * idle);
    const double tt = double(now) / 1000.0;
    SkinPose pose;
    pose.yaw = m_yaw + idle * 24.0 * std::sin(tt * 0.55);               // gira despacio a un lado y a otro
    pose.pitch = m_pitch + idle * 2.0 * std::sin(tt * 0.9);
    pose.headYaw = 20.0 * (1.0 - idle) + idle * 26.0 * std::sin(tt * 0.8);  // mira a su alrededor
    pose.headPitch = idle * 5.0 * std::sin(tt * 1.1);
    pose.armRoll = 9.0 + idle * 2.5 * std::sin(tt * 1.9);
    pose.armSwing = idle * 6.0 * std::sin(tt * 1.7);                    // respira moviendo los brazos
    pose.legRoll = 5.0;
    pose.legSwing = idle * 3.0 * std::sin(tt * 1.7);
    pose.capeSwing = 7.0 + idle * 4.0 * std::sin(tt * 1.3);
    pose.cape = m_cape;
    p.drawPixmap(0, 0, skinRender(m_tex, m_slim, width(), height(), pose, 2));
}

// ------------------------------------------------------------ render 3D de skins (sin OpenGL)
QPixmap skinRender(const QImage& texIn, bool slim, int outW, int outH, double yawDeg, double pitchDeg, bool posed)
{
    SkinPose p;
    p.yaw = yawDeg;
    p.pitch = pitchDeg;
    if (!posed) {
        p.headYaw = 0;
        p.armRoll = 0;
        p.legRoll = 0;
        p.capeSwing = 0;
    }
    return skinRender(texIn, slim, outW, outH, p, 4);
}

QPixmap skinRender(const QImage& texIn, bool slim, int outW, int outH, const SkinPose& pose, int supersample)
{
    QImage t = texIn.convertToFormat(QImage::Format_ARGB32);
    if (t.size() != QSize(64, 64)) {  // skins antiguas 64x32: se completan las extremidades izquierdas
        QImage big(64, 64, QImage::Format_ARGB32);
        big.fill(Qt::transparent);
        QPainter bp(&big);
        bp.drawImage(0, 0, t);
        if (t.height() == 32) {
            auto mir = [&](int sx, int sy, int w, int h, int dx, int dy) { bp.drawImage(QPoint(dx, dy), t.copy(sx, sy, w, h).mirrored(true, false)); };
            auto limb = [&](int ox, int oy, int nx, int ny) {
                mir(ox + 4, oy, 4, 4, nx + 4, ny);
                mir(ox + 8, oy, 4, 4, nx + 8, ny);
                mir(ox + 8, oy + 4, 4, 12, nx, ny + 4);
                mir(ox + 4, oy + 4, 4, 12, nx + 4, ny + 4);
                mir(ox, oy + 4, 4, 12, nx + 8, ny + 4);
                mir(ox + 12, oy + 4, 4, 12, nx + 12, ny + 4);
            };
            limb(0, 16, 16, 48);
            limb(40, 16, 32, 48);
        }
        bp.end();
        t = big;
    }
    const bool hasCape = !pose.cape.isNull();
    const QImage capeImg = hasCape ? pose.cape.convertToFormat(QImage::Format_ARGB32) : QImage();
    int cf = 1;  // escala de la capa (64x32, 46x22 o HD)
    if (hasCape) {
        if (capeImg.width() % 64 == 0)
            cf = capeImg.width() / 64;
        else if (capeImg.width() % 46 == 0)
            cf = capeImg.width() / 46;
    }

    struct Box {
        double cx, cy, cz, w, h, d, grow;
        int u, v;
        double px, py, pz, rx, ry, rz;
        bool cape;
    };
    const double a = slim ? 3.0 : 4.0;
    const double shR = -(4 + a / 2), shL = 4 + a / 2;
    const double hy = pose.headYaw, hp = pose.headPitch, ar = pose.armRoll, as = pose.armSwing, lr = pose.legRoll, ls = pose.legSwing;
    QList<Box> boxes = {
        { 0, 18, 0, 8, 12, 4, 0.0, 16, 16, 0, 0, 0, 0, 0, 0, false },                    // torso
        { shR, 18, 0, a, 12, 4, 0.0, 40, 16, shR, 24, 0, as, 0, -ar, false },             // brazo derecho
        { shL, 18, 0, a, 12, 4, 0.0, 32, 48, shL, 24, 0, -as, 0, ar, false },             // brazo izquierdo
        { -2, 6, 0, 4, 12, 4, 0.0, 0, 16, -2, 12, 0, -ls, 0, -lr, false },                // pierna derecha
        { 2, 6, 0, 4, 12, 4, 0.0, 16, 48, 2, 12, 0, ls, 0, lr, false },                   // pierna izquierda
        { 0, 28, 0, 8, 8, 8, 0.0, 0, 0, 0, 24, 0, hp, hy, 0, false },                     // cabeza
        { 0, 18, 0, 8, 12, 4, 0.25, 16, 32, 0, 0, 0, 0, 0, 0, false },                    // chaqueta
        { shR, 18, 0, a, 12, 4, 0.25, 40, 32, shR, 24, 0, as, 0, -ar, false },            // manga derecha
        { shL, 18, 0, a, 12, 4, 0.25, 48, 48, shL, 24, 0, -as, 0, ar, false },            // manga izquierda
        { -2, 6, 0, 4, 12, 4, 0.25, 0, 32, -2, 12, 0, -ls, 0, -lr, false },               // pantalon derecho
        { 2, 6, 0, 4, 12, 4, 0.25, 0, 48, 2, 12, 0, ls, 0, lr, false },                   // pantalon izquierdo
        { 0, 28, 0, 8, 8, 8, 0.5, 32, 0, 0, 24, 0, hp, hy, 0, false },                    // sombrero
    };
    if (hasCape)  // la capa cuelga de los hombros por la espalda y se balancea
        boxes.append(Box{ 0, 16, -2.6, 10, 16, 1, 0.0, 0, 0, 0, 24, -2, pose.capeSwing, 0, 0, true });

    struct V3 {
        double x, y, z;
    };
    const double th = qDegreesToRadians(pose.yaw), ph = qDegreesToRadians(pose.pitch);
    const double cyw = std::cos(th), syw = std::sin(th), cpt = std::cos(ph), spt = std::sin(ph);
    auto rot = [&](V3 v) {  // giro de toda la figura: yaw (eje Y) y luego inclinacion (eje X)
        const double x1 = v.x * cyw + v.z * syw, z1 = -v.x * syw + v.z * cyw;
        return V3{ x1, v.y * cpt - z1 * spt, v.y * spt + z1 * cpt };
    };
    auto partRot = [](V3 v, double rx, double ry, double rz) {  // giro de una pieza: Z, luego X, luego Y
        const double czr = std::cos(qDegreesToRadians(rz)), szr = std::sin(qDegreesToRadians(rz));
        double x = v.x * czr - v.y * szr, y = v.x * szr + v.y * czr, z = v.z;
        const double cxr = std::cos(qDegreesToRadians(rx)), sxr = std::sin(qDegreesToRadians(rx));
        const double y2 = y * cxr - z * sxr, z2 = y * sxr + z * cxr;
        y = y2;
        z = z2;
        const double cyr = std::cos(qDegreesToRadians(ry)), syr = std::sin(qDegreesToRadians(ry));
        const double x2 = x * cyr + z * syr, z3 = -x * syr + z * cyr;
        return V3{ x2, y, z3 };
    };

    struct Face {
        QPointF p0, p1, p2, p3;
        QRect src;
        double depth;
        double shade;
        bool cape;
    };
    QList<Face> faces;
    int order = 0;
    for (const Box& b : boxes) {
        const double hx = b.w / 2 + b.grow, hyy = b.h / 2 + b.grow, hz = b.d / 2 + b.grow;
        const int w = int(b.w), h = int(b.h), d = int(b.d), u = b.u, v = b.v;
        const QRect rFront(u + d, v + d, w, h), rBack(u + 2 * d + w, v + d, w, h), rRight(u, v + d, d, h), rLeft(u + d + w, v + d, d, h), rTop(u + d, v, w, d);
        const QRect rBottom(u + d + w, v, w, d);
        struct Def {
            V3 tl, tr, bl, n;
            QRect src;
        };
        const Def defs[] = {
            { { -hx, hyy, hz }, { hx, hyy, hz }, { -hx, -hyy, hz }, { 0, 0, 1 }, b.cape ? rBack : rFront },
            { { hx, hyy, -hz }, { -hx, hyy, -hz }, { hx, -hyy, -hz }, { 0, 0, -1 }, b.cape ? rFront : rBack },
            { { -hx, hyy, -hz }, { -hx, hyy, hz }, { -hx, -hyy, -hz }, { -1, 0, 0 }, b.cape ? rLeft : rRight },
            { { hx, hyy, hz }, { hx, hyy, -hz }, { hx, -hyy, hz }, { 1, 0, 0 }, b.cape ? rRight : rLeft },
            { { -hx, hyy, -hz }, { hx, hyy, -hz }, { -hx, hyy, hz }, { 0, 1, 0 }, rTop },
            { { -hx, -hyy, hz }, { hx, -hyy, hz }, { -hx, -hyy, -hz }, { 0, -1, 0 }, rBottom },
        };
        for (const Def& f : defs) {
            const V3 n = rot(partRot(f.n, b.rx, b.ry, b.rz));
            if (n.z <= 0.001)
                continue;
            auto place = [&](const V3& p) {
                V3 q{ b.cx + p.x - b.px, b.cy + p.y - b.py, b.cz + p.z - b.pz };
                q = partRot(q, b.rx, b.ry, b.rz);
                return rot(V3{ q.x + b.px, q.y + b.py, q.z + b.pz });
            };
            const V3 a0 = place(f.tl), a1 = place(f.tr), a2 = place(f.bl);
            Face fc;
            fc.p0 = QPointF(a0.x, a0.y);
            fc.p1 = QPointF(a1.x, a1.y);
            fc.p2 = QPointF(a2.x, a2.y);
            fc.p3 = QPointF(a1.x + a2.x - a0.x, a1.y + a2.y - a0.y);
            fc.src = b.cape ? QRect(f.src.x() * cf, f.src.y() * cf, f.src.width() * cf, f.src.height() * cf) : f.src;
            fc.depth = (a0.z + a1.z + a2.z) / 3.0 + (b.grow > 0 ? 0.02 : 0.0) + order * 1e-6;
            fc.shade = qBound(0.0, 1.0 - n.z, 1.0);
            fc.cape = b.cape;
            faces.append(fc);
        }
        ++order;
    }
    std::sort(faces.begin(), faces.end(), [](const Face& l, const Face& r) { return l.depth < r.depth; });

    const int S = qBound(1, supersample, 6);  // se dibuja mas grande y luego se reduce suavemente
    const int W = qMax(8, outW) * S, H = qMax(8, outH) * S;
    QImage canvas(W, H, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    const double unit = qMin(H / 37.0, W / 25.0);
    const V3 mid = rot(V3{ 0, 16, 0 });
    auto toScreen = [&](const QPointF& q) { return QPointF(W / 2.0 + (q.x() - mid.x) * unit, H / 2.0 - (q.y() - mid.y) * unit); };
    for (const Face& f : faces) {
        const QPointF P0 = toScreen(f.p0), P1 = toScreen(f.p1), P2 = toScreen(f.p2), P3 = toScreen(f.p3);
        const double sw = f.src.width(), sh = f.src.height();
        if (sw <= 0 || sh <= 0)
            continue;
        const double m11 = (P1.x() - P0.x()) / sw, m12 = (P1.y() - P0.y()) / sw;
        const double m21 = (P2.x() - P0.x()) / sh, m22 = (P2.y() - P0.y()) / sh;
        const double dx = P0.x() - m11 * f.src.x() - m21 * f.src.y();
        const double dy = P0.y() - m12 * f.src.x() - m22 * f.src.y();
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setTransform(QTransform(m11, m12, m21, m22, dx, dy));
        p.drawImage(QPointF(f.src.x(), f.src.y()), f.cape ? capeImg : t, QRectF(f.src));
        p.resetTransform();
        if (f.shade > 0.02) {
            p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, int(90 * f.shade)));
            p.drawPolygon(QPolygonF({ P0, P1, P3, P2 }));
        }
    }
    p.end();
    return QPixmap::fromImage(canvas.scaled(qMax(8, outW), qMax(8, outH), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

// ------------------------------------------------------------ Discord (Rich Presence)
DiscordPresence::DiscordPresence(QObject* parent) : QObject(parent)
{
    m_sock = new QLocalSocket(this);
    m_retry = new QTimer(this);
    m_retry->setInterval(15000);  // si Discord se abre despues, se vuelve a intentar
    connect(m_retry, &QTimer::timeout, this, [this]() {
        if (m_enabled && !m_ready && m_sock->state() == QLocalSocket::UnconnectedState) {
            m_tryIndex = 0;
            connectNow();
        }
    });
    connect(m_sock, &QLocalSocket::connected, this, [this]() {
        QJsonObject hs;
        hs["v"] = 1;
        hs["client_id"] = m_appId;
        sendFrame(0, hs);
    });
    connect(m_sock, &QLocalSocket::readyRead, this, [this]() { readData(); });
    connect(m_sock, &QLocalSocket::disconnected, this, [this]() {
        m_ready = false;
        if (m_enabled)
            m_status = QObject::tr("Desconectado (revisa el ID de aplicacion o que Discord este abierto)");
    });
    connect(m_sock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        m_ready = false;
        if (m_enabled && m_tryIndex < 9) {  // Discord usa discord-ipc-0 ... discord-ipc-9
            ++m_tryIndex;
            QTimer::singleShot(0, this, [this]() { connectNow(); });
        } else if (m_enabled) {
            m_status = QObject::tr("No encontre Discord abierto (se vuelve a intentar solo)");
        }
    });
    m_startSec = QDateTime::currentSecsSinceEpoch();
}

void DiscordPresence::connectNow()
{
    if (!m_enabled || m_appId.isEmpty())
        return;
    m_sock->abort();
    m_buf.clear();
    m_status = QObject::tr("Buscando Discord abierto...");
#ifdef Q_OS_WIN
    m_sock->connectToServer("discord-ipc-" + QString::number(m_tryIndex));
#else
    m_sock->connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR", "/tmp") + "/discord-ipc-" + QString::number(m_tryIndex));
#endif
}

void DiscordPresence::setApplicationId(const QString& id)
{
    const QString clean = id.trimmed();
    if (clean == m_appId)
        return;
    m_appId = clean;
    m_ready = false;
    if (m_enabled) {
        m_tryIndex = 0;
        connectNow();
    }
}

void DiscordPresence::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    if (on) {
        m_tryIndex = 0;
        connectNow();
        m_retry->start();
    } else {
        m_retry->stop();
        m_status = QObject::tr("Desactivado");
        if (m_ready)
            sendActivity(true);  // quita la presencia
        m_sock->flush();
        m_sock->abort();
        m_ready = false;
    }
}

void DiscordPresence::setActivity(const QString& details, const QString& state, bool playing)
{
    if (details == m_details && state == m_state && playing == m_playing)
        return;
    if (playing != m_playing)
        m_startSec = QDateTime::currentSecsSinceEpoch();  // el reloj de Discord se reinicia al empezar a jugar
    m_details = details;
    m_state = state;
    m_playing = playing;
    if (m_ready)
        sendActivity();
}

void DiscordPresence::sendFrame(int op, const QJsonObject& obj)
{
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    QByteArray frame;
    auto le32 = [&frame](quint32 v) {
        frame.append(char(v & 0xff));
        frame.append(char((v >> 8) & 0xff));
        frame.append(char((v >> 16) & 0xff));
        frame.append(char((v >> 24) & 0xff));
    };
    le32(quint32(op));
    le32(quint32(payload.size()));
    frame.append(payload);
    m_sock->write(frame);
    m_sock->flush();
}

void DiscordPresence::sendActivity(bool clear)
{
    QJsonObject args;
    args["pid"] = int(QCoreApplication::applicationPid());
    if (!clear) {
        QJsonObject act;
        act["details"] = m_details.size() >= 2 ? m_details : QString("SagiriPrism");
        if (m_state.size() >= 2)
            act["state"] = m_state;
        QJsonObject ts;
        ts["start"] = double(m_startSec);
        act["timestamps"] = ts;
        QJsonObject assets;
        assets["large_image"] = "logo";  // imagen subida en Rich Presence > Art Assets con el nombre "logo"
        assets["large_text"] = "SagiriPrism";
        act["assets"] = assets;
        args["activity"] = act;
    }
    QJsonObject cmd;
    cmd["cmd"] = "SET_ACTIVITY";
    cmd["args"] = args;
    cmd["nonce"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    sendFrame(1, cmd);
}

void DiscordPresence::readData()
{
    m_buf.append(m_sock->readAll());
    while (m_buf.size() >= 8) {
        auto rd32 = [this](int off) {
            return quint32(uchar(m_buf[off])) | (quint32(uchar(m_buf[off + 1])) << 8) | (quint32(uchar(m_buf[off + 2])) << 16) | (quint32(uchar(m_buf[off + 3])) << 24);
        };
        const quint32 op = rd32(0), len = rd32(4);
        if (len > (1u << 20)) {  // paquete absurdo: se reinicia la conexion
            m_buf.clear();
            m_sock->abort();
            return;
        }
        if (quint32(m_buf.size()) < 8 + len)
            return;
        const QByteArray payload = m_buf.mid(8, int(len));
        m_buf.remove(0, int(8 + len));
        if (op == 1) {
            const QJsonObject o = QJsonDocument::fromJson(payload).object();
            if (o.value("evt").toString() == "READY") {
                m_ready = true;
                m_status = QObject::tr("Conectado a Discord");
                m_tryIndex = 0;
                sendActivity();
            }
        } else if (op == 3) {  // ping -> pong
            QByteArray frame;
            frame.append(char(4)).append(char(0)).append(char(0)).append(char(0));
            const quint32 n = quint32(payload.size());
            frame.append(char(n & 0xff)).append(char((n >> 8) & 0xff)).append(char((n >> 16) & 0xff)).append(char((n >> 24) & 0xff));
            frame.append(payload);
            m_sock->write(frame);
        } else if (op == 2) {
            m_ready = false;
            m_sock->abort();
        }
    }
}

// ------------------------------------------------------------ otros juegos de Minecraft (Windows)
QStringList bedrockDataDirs()
{
    QStringList out;
#ifdef Q_OS_WIN
    const QString local = QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA"));
    const QString roam = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
    const QString uwp = local + "/Packages/Microsoft.MinecraftUWP_8wekyb3d8bbwe/LocalState/games/com.mojang";
    if (QDir(uwp).exists())
        out << uwp;
    const QFileInfoList users = QDir(roam + "/Minecraft Bedrock/Users").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : users) {
        const QString d = fi.absoluteFilePath() + "/games/com.mojang";
        if (QDir(d).exists())
            out << d;
    }
#endif
    return out;
}

QList<MinecraftGame> detectMinecraftGames()
{
    QList<MinecraftGame> out;
#ifdef Q_OS_WIN
    QString bedrockId, dungeonsId;
    {  // aplicaciones de Windows que se llaman Minecraft (Bedrock, Dungeons...)
        QProcess ps;
        ps.start("powershell.exe",
                 QStringList() << "-NoProfile" << "-NonInteractive" << "-Command"
                               << "[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-StartApps | Where-Object { $_.Name -like '*Minecraft*' } | ForEach-Object { $_.Name + '|' + $_.AppID }");
        if (ps.waitForFinished(20000)) {
            const QStringList lines = QString::fromUtf8(ps.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
            for (const QString& raw : lines) {
                const QString line = raw.trimmed();
                const int bar = line.lastIndexOf('|');
                if (bar < 0)
                    continue;
                const QString name = line.left(bar), appId = line.mid(bar + 1).trimmed();
                const QString low = (name + " " + appId).toLower();
                if (low.contains("dungeons") || low.contains("lipstick"))
                    dungeonsId = appId;
                else if (low.contains("minecraftuwp") || low.contains("bedrock") || low.contains("for windows"))
                    bedrockId = appId;
            }
        } else {
            ps.kill();
        }
    }
    if (bedrockId.isEmpty()) {  // plan B: carpetas de datos de Bedrock
        const QString local = QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA"));
        if (QDir(local + "/Packages/Microsoft.MinecraftUWP_8wekyb3d8bbwe").exists())
            bedrockId = "Microsoft.MinecraftUWP_8wekyb3d8bbwe!App";
        else if (!bedrockDataDirs().isEmpty())
            bedrockId = "uri:minecraft:";
    }
    if (dungeonsId.isEmpty()) {  // version de Steam
        const QString steam = QSettings("HKEY_CURRENT_USER\\Software\\Valve\\Steam", QSettings::NativeFormat).value("SteamPath").toString();
        if (!steam.isEmpty()) {
            QStringList libs;
            libs << steam;
            QFile vdf(steam + "/steamapps/libraryfolders.vdf");
            if (vdf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                const QString text = QString::fromUtf8(vdf.readAll());
                QRegularExpressionMatchIterator it = QRegularExpression("\"path\"\\s+\"([^\"]+)\"").globalMatch(text);
                while (it.hasNext()) {
                    QString p = it.next().captured(1);
                    p.replace("\\\\", "/");
                    libs << p;
                }
            }
            for (const QString& lib : libs) {
                if (QFileInfo::exists(lib + "/steamapps/appmanifest_1672970.acf")) {
                    dungeonsId = "steam://rungameid/1672970";
                    break;
                }
            }
        }
    }
    if (!bedrockId.isEmpty())
        out.append(MinecraftGame{ "bedrock", QObject::tr("Minecraft Bedrock"), bedrockId });
    if (!dungeonsId.isEmpty())
        out.append(MinecraftGame{ "dungeons", QObject::tr("Minecraft Dungeons"), dungeonsId });
#endif
    return out;
}

void launchMinecraftGame(const MinecraftGame& g)
{
    if (g.launch.startsWith("steam://"))
        QDesktopServices::openUrl(QUrl(g.launch));
    else if (g.launch.startsWith("uri:"))
        QDesktopServices::openUrl(QUrl(g.launch.mid(4)));
    else {
#ifdef Q_OS_WIN
        QProcess::startDetached("explorer.exe", QStringList() << ("shell:AppsFolder\\" + g.launch));
#endif
    }
}

}  // namespace Sagiri
