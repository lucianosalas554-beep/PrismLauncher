// SPDX-License-Identifier: GPL-3.0-only
// SagiriPrism: configuracion, temas, iconos blancos, sonidos y acceso a internet con imagenes.
#pragma once

#include <QColor>
#include <QFrame>
#include <QHash>
#include <QIcon>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QLayout>
#include <QObject>
#include <QPushButton>
#include <QPixmap>
#include <QSettings>
#include <QStringList>
#include <QDateTime>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QCheckBox>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QImage>
#include <QRectF>
#include <QUrl>
#include <functional>

class QEnterEvent;
class QPaintEvent;
class QPainter;
class QScrollArea;
class QLocalSocket;
class QVariantAnimation;
class QMouseEvent;
class QShowEvent;
class QHideEvent;
class QWidget;

namespace Sagiri {

struct Theme {
    QString id, name;
    QColor bg, panel, panel2, text, muted, accent, onAccent;
    QString font;
    int radius = 14;
    bool glass = false;
};

class Config : public QObject {
    Q_OBJECT
   public:
    static Config& get();
    QString themeId() const;
    void setThemeId(const QString& id);
    Theme theme() const;
    QVariant value(const QString& key, const QVariant& def = QVariant()) const;
    void setValue(const QString& key, const QVariant& v);
    void setValueQuiet(const QString& key, const QVariant& v);  // guarda sin avisar (no vuelve a aplicar todo el estilo)

   signals:
    void changed();

   private:
    Config();
    QSettings m_s;
};

QString buildStyleSheet(const Theme& t, bool translucent, int alphaPct, const QString& fontFamily, int fontSize);
QIcon icon(const QString& name, const QColor& color = Qt::white, int size = 22);
QPixmap roundedPixmap(const QPixmap& src, int w, int h, int radius);
void playSound(const QString& name);
QIcon appIcon();
QPushButton* makeButton(QWidget* parent, const QString& text, bool primary, const std::function<void()>& fn, const QString& iconName = QString());
void clearLayout(QLayout* l);

// Render 3D (proyeccion ortogonal) de una skin: cuerpo completo girado, con capas externas. No usa OpenGL.
QPixmap skinRender(const QImage& texture, bool slim, int outW, int outH, double yawDeg = 0.0, double pitchDeg = 2.0, bool posed = true);

// Pose completa del muneco (angulos en grados). Con ella se anima la skin.
struct SkinPose {
    double yaw = 0, pitch = 2;
    double headYaw = 20, headPitch = 0;
    double armRoll = 9, armSwing = 0;   // armSwing: brazo derecho +, izquierdo -
    double legRoll = 5, legSwing = 0;   // legSwing: pierna derecha -, izquierda +
    double capeSwing = 6;
    QImage cape;                        // vacia = sin capa
};
QPixmap skinRender(const QImage& texture, bool slim, int outW, int outH, const SkinPose& pose, int supersample = 4);
// Pinta la barra de titulo de Windows con los colores del tema (Windows 11; en Windows 10 solo modo oscuro).
void tintTitleBar(QWidget* window, const Theme& t);
// Accesos directos (solo Windows; en otros sistemas devuelven false sin hacer nada). Nunca lanzan errores.
bool createDesktopShortcut();
bool createStartMenuShortcut();
// Desplazamiento suave con la rueda del raton.
void installSmoothScroll(QScrollArea* area);
// Aparicion suave (opacidad) con retraso opcional.
void fadeIn(QWidget* w, int delayMs = 0);

// Lista de descargas e instalaciones en curso (se muestra en la pestana Descargas).
class Downloads : public QObject {
    Q_OBJECT
   public:
    enum State { Running, Done, Failed };
    struct Item {
        int id = 0;
        QString title, status;
        qint64 done = 0, total = 0;
        State state = Running;
        std::function<void()> cancel;
        double speed = 0;      // bytes por segundo (solo si los numeros son bytes)
        qint64 lastMs = 0, lastDone = 0;
    };
    static Downloads& get();
    int begin(const QString& title, const QString& status = QString(), const std::function<void()>& cancel = {});
    void update(int id, qint64 done, qint64 total, const QString& status = QString());
    void finish(int id, bool ok, const QString& message = QString());
    void setCancel(int id, const std::function<void()>& cancel);
    void remove(int id);
    static QString speedText(double bytesPerSecond);
    void clearFinished();
    QList<Item> items() const { return m_items; }
    int runningCount() const;

   signals:
    void changed();
    void finishedItem(const QString& title, bool ok, const QString& message);

   private:
    Downloads() = default;
    QList<Item> m_items;
    int m_next = 1;
};

// Peticiones de red con resultado en una funcion. El objeto 'ctx' evita llamar si ya no existe.
class Http : public QObject {
    Q_OBJECT
   public:
    static Http& get();
    void bytes(const QUrl& url, QObject* ctx, const std::function<void(const QByteArray&)>& cb);
    void json(const QUrl& url, QObject* ctx, const std::function<void(const QJsonDocument&)>& cb);
    void postKeyed(const QUrl& url, const QByteArray& body, const QByteArray& apiKey, QObject* ctx, const std::function<void(const QJsonDocument&, int)>& cb);
    void jsonKeyed(const QUrl& url, const QByteArray& apiKey, QObject* ctx, const std::function<void(const QJsonDocument&, int)>& cb);
    void download(const QUrl& url, QObject* ctx, const std::function<void(qint64, qint64)>& progress, const std::function<void(const QByteArray&)>& done);
    void pixmap(const QUrl& url, QObject* ctx, const std::function<void(const QPixmap&)>& cb);
    void post(const QUrl& url, const QByteArray& body, QObject* ctx, const std::function<void(const QJsonDocument&)>& cb);

   private:
    Http() = default;
    QNetworkAccessManager m_nam;
    QHash<QString, QPixmap> m_cache;
};

// Borde y brillo de "cristal liquido" (estilo iOS 26): luz fuerte en dos esquinas opuestas, relleno translucido y brillo arriba.
void paintGlassRim(QPainter& p, const QRectF& r, qreal radius, qreal strength = 1.0);
// Marco blanco con un poco de difuminado hacia adentro. 'pulse' (0 a 1) hace que la luz suba y baje.
void paintSoftFrame(QPainter& p, const QRectF& r, qreal radius, const QColor& color, qreal strength = 1.0, qreal pulse = 0.5);
// Tema predefinido por nombre (moderno, modrinth...)
Theme presetOf(const QString& id);

// Marco con borde de cristal: al pasar el raton (o si se marca como seleccionado) se dibuja el reborde brillante.
class GlassFrame : public QFrame {
   public:
    explicit GlassFrame(QWidget* parent = nullptr);
    void setGlassRim(bool on);          // marco fijo (elemento elegido): el brillo sube y baja despacio
    void setHoverRim(bool on) { m_hoverEnabled = on; }

   protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    QVariantAnimation* m_hoverAnim = nullptr;
    QVariantAnimation* m_pulseAnim = nullptr;
    qreal m_hoverV = 0.0;
    qreal m_pulse = 0.0;
    bool m_rim = false;
    bool m_hoverEnabled = true;
};

// Tarjeta en la que se puede hacer clic (videos, noticias, instancias, skins).
class LinkCard : public GlassFrame {
    Q_OBJECT
   public:
    explicit LinkCard(QWidget* parent = nullptr) : GlassFrame(parent) { setCursor(Qt::PointingHandCursor); }

   signals:
    void clicked();

   protected:
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        QPointer<LinkCard> self(this);  // el clic puede reconstruir la lista y borrar esta tarjeta
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()))
            emit clicked();
        if (self)
            GlassFrame::mouseReleaseEvent(e);
    }
};

// Boton de la barra lateral con el icono de una instancia: la imagen llena todo el boton con esquinas redondas.
class IconRailButton : public QPushButton {
   public:
    explicit IconRailButton(QWidget* parent = nullptr);
    void setPixmapSource(const QPixmap& pm)
    {
        m_pm = pm;
        update();
    }

   protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    QPixmap m_pm;
    QVariantAnimation* m_anim = nullptr;
    QVariantAnimation* m_pulseAnim = nullptr;
    qreal m_h = 0.0;
    qreal m_pulse = 0.0;
};

// Boton de la barra lateral: cuando esta activo lleva un marco blanco difuminado.
class RailButton : public QPushButton {
   public:
    explicit RailButton(QWidget* parent = nullptr);

   protected:
    void paintEvent(QPaintEvent* e) override;

   private:
    QVariantAnimation* m_pulseAnim = nullptr;
    qreal m_pulse = 0.0;
};

// Interruptor animado. Adaptado de Uiverse.io (ver SagiriCore.cpp). Usa los colores del tema.
class SwitchBox : public QCheckBox {
   public:
    explicit SwitchBox(QWidget* parent = nullptr);
    SwitchBox(const QString& text, QWidget* parent = nullptr);

   protected:
    void paintEvent(QPaintEvent* e) override;

   private:
    void init();
    void retarget(bool on);
    QVariantAnimation* m_clock = nullptr;
    qreal m_c = 0, m_k = 0, m_f = 0;     // progreso actual: barra central, circulos y color
    qreal m_c0 = 0, m_k0 = 0, m_f0 = 0;  // progreso al empezar la animacion
    qreal m_target = 0;
    QImage m_cache;
    QSize m_cacheSize;
    qreal m_cacheC = -1, m_cacheK = -1;
};

// Casilla de verificacion animada. Adaptada de Uiverse.io (ver SagiriCore.cpp). Usa los colores del tema.
class UiCheckBox : public QCheckBox {
   public:
    explicit UiCheckBox(QWidget* parent = nullptr);
    UiCheckBox(const QString& text, QWidget* parent = nullptr);

   protected:
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    void init();
    void animateTo(QVariantAnimation* a, qreal to);
    QVariantAnimation* m_hoverAnim = nullptr;
    QVariantAnimation* m_fillAnim = nullptr;
    QVariantAnimation* m_markAnim = nullptr;
    QVariantAnimation* m_haloAnim = nullptr;
    qreal m_hover = 0, m_fill = 0, m_mark = 0, m_markOpacity = 0, m_halo = -1, m_markFrom = 0;
    bool m_pressOff = false;
};

// Boton de ajustes con tres barras y puntos que se deslizan. Adaptado de Uiverse.io (ver SagiriCore.cpp).
class SettingsButton : public QPushButton {
   public:
    explicit SettingsButton(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(45, 45); }

   protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    QVariantAnimation* m_anim = nullptr;
    qreal m_p = 0;
};

// Menu pequeno en forma de tarjeta (adaptado de Uiverse.io, ver SagiriCore.cpp). Usa los colores del tema.
class CardMenu : public QMenu {
   public:
    explicit CardMenu(QWidget* parent = nullptr);
    void setDanger(QAction* a) { a->setProperty("danger", true); }    // al pasar el raton se pone rojo
    void setSpecial(QAction* a) { a->setProperty("special", true); }  // se mantiene con el color de acento

   protected:
    void paintEvent(QPaintEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    void hoverTo(QAction* a);
    QVariantAnimation* m_anim = nullptr;
    QAction* m_cur = nullptr;
    QAction* m_prev = nullptr;
    qreal m_t = 1.0;
};

// Boton principal (azul) con borde, esquinas redondas y cambio de color suave. Adaptado de Uiverse.io (ver SagiriCore.cpp).
class PrimaryButton : public QPushButton {
   public:
    explicit PrimaryButton(const QString& text, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

   protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    QVariantAnimation* m_anim = nullptr;
    qreal m_h = 0;
};

// Boton redondo con la foto del perfil.
class RoundAvatarButton : public QPushButton {
   public:
    explicit RoundAvatarButton(QWidget* parent = nullptr);

   protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;

   private:
    QVariantAnimation* m_anim = nullptr;
    qreal m_h = 0;
};

// Visor de la skin: dibuja el muneco 3D, se gira arrastrando y, si no lo tocas, hace una animacion de inactividad.
class SkinView : public QWidget {
   public:
    explicit SkinView(QWidget* parent = nullptr);
    void setSkin(const QImage& texture, bool slim);
    void setCape(const QImage& cape);
    QSize sizeHint() const override { return QSize(320, 440); }

   protected:
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

   private:
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    qint64 m_lastInteract = 0;
    QImage m_tex, m_cape;
    bool m_slim = false;
    double m_yaw = 0, m_pitch = 2;
    bool m_drag = false;
    QPoint m_last;
};

// Etiqueta con reborde de cristal (avisos y estado).
class GlassLabel : public QLabel {  // etiqueta sencilla (antes llevaba un borde de cristal)
   public:
    explicit GlassLabel(QWidget* parent = nullptr) : QLabel(parent) {}
    GlassLabel(const QString& text, QWidget* parent = nullptr) : QLabel(text, parent) {}
};


// Presencia de Discord (Rich Presence) por la conexion local de Discord: no necesita librerias extra.
class DiscordPresence : public QObject {
   public:
    explicit DiscordPresence(QObject* parent = nullptr);
    void setApplicationId(const QString& id);
    void setEnabled(bool on);
    void setActivity(const QString& details, const QString& state, bool playing);
    QString statusText() const { return m_status.isEmpty() ? QObject::tr("Sin conexion") : m_status; }

   private:
    void connectNow();
    void sendFrame(int op, const QJsonObject& obj);
    void sendActivity(bool clear = false);
    void readData();
    QLocalSocket* m_sock = nullptr;
    QTimer* m_retry = nullptr;
    QString m_appId, m_details, m_state, m_status;
    QByteArray m_buf;
    qint64 m_startSec = 0;
    int m_tryIndex = 0;
    bool m_enabled = false, m_ready = false, m_playing = false;
};


// Otros juegos de Minecraft instalados en Windows (Bedrock y Dungeons).
struct MinecraftGame {
    QString id;      // "bedrock" o "dungeons"
    QString name;
    QString launch;  // identificador de la aplicacion de Windows, "steam://..." o "uri:..."
};
QList<MinecraftGame> detectMinecraftGames();  // tarda un poco (usa PowerShell): llamar desde un hilo
void launchMinecraftGame(const MinecraftGame& g);
QStringList bedrockDataDirs();  // carpetas com.mojang de Bedrock (texturas, complementos, mundos)

}  // namespace Sagiri
