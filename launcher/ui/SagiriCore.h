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
#include <QImage>
#include <QUrl>
#include <functional>

class QScrollArea;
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
QPixmap skinRender(const QImage& texture, bool slim, int outW, int outH, double yawDeg = -28.0, double pitchDeg = 12.0);
// Pinta la barra de titulo de Windows con los colores del tema (Windows 11; en Windows 10 solo modo oscuro).
void tintTitleBar(QWidget* window, const Theme& t);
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
    };
    static Downloads& get();
    int begin(const QString& title, const QString& status = QString(), const std::function<void()>& cancel = {});
    void update(int id, qint64 done, qint64 total, const QString& status = QString());
    void finish(int id, bool ok, const QString& message = QString());
    void setCancel(int id, const std::function<void()>& cancel);
    void remove(int id);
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
    void download(const QUrl& url, QObject* ctx, const std::function<void(qint64, qint64)>& progress, const std::function<void(const QByteArray&)>& done);
    void pixmap(const QUrl& url, QObject* ctx, const std::function<void(const QPixmap&)>& cb);
    void post(const QUrl& url, const QByteArray& body, QObject* ctx, const std::function<void(const QJsonDocument&)>& cb);

   private:
    Http() = default;
    QNetworkAccessManager m_nam;
    QHash<QString, QPixmap> m_cache;
};

// Tarjeta en la que se puede hacer clic (videos, noticias).
class LinkCard : public QFrame {
    Q_OBJECT
   public:
    explicit LinkCard(QWidget* parent = nullptr) : QFrame(parent) { setCursor(Qt::PointingHandCursor); }

   signals:
    void clicked();

   protected:
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()))
            emit clicked();
        QFrame::mouseReleaseEvent(e);
    }
};

}  // namespace Sagiri
