// SPDX-License-Identifier: GPL-3.0-only
// Paginas de SagiriPrism: instancia (estilo Modrinth), selector de skins y creacion de instancias.
// Sin acentos a proposito.
#pragma once

#include <QDialog>
#include <QDateTime>
#include <QPixmap>
#include <QHash>
#include <QPair>
#include <QPointer>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QWidget>

#include "SagiriLaunchers.h"
#include <functional>

#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/skins/SkinList.h"
#include "minecraft/skins/SkinModel.h"
#include "ui/dialogs/skins/draw/SkinOpenGLWindow.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QKeyEvent;
class QResizeEvent;
class QProgressBar;
class QComboBox;
class QStackedWidget;
namespace Sagiri {
class SkinView;
}
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

// Pagina de una instancia: Contenido, Archivos, Mundos, Registros y Compartir.
class InstancePage : public QWidget {
    Q_OBJECT
   public:
    explicit InstancePage(QWidget* parent = nullptr);
    void setInstance(const QString& id);

   signals:
    void backRequested();
    void playRequested(const QString& id);
    void exploreRequested(const QString& id);
    void advancedRequested(const QString& id);
    void renameRequested(const QString& id);
    void duplicateRequested(const QString& id);
    void repairRequested(const QString& id);
    void worldsRequested(const QString& id);
    void logsRequested(const QString& id);
    void settingsRequested(const QString& id);
    void exportRequested(const QString& id);
    void serversRequested(const QString& id);
    void depsRequested(const QString& id);
    void versionsRequested(const QString& id, const QString& path);
    void iconRequested(const QString& id);
    void deleteRequested(const QString& id);
    void toast(const QString& text);

   private:
    void reloadContent();
    void loadEmbedded();
    void fillMissingIcons(const QList<QFrame*>& frames);
    void lookupCurseForge(const QList<QPointer<QFrame>>& frames);
    void checkUpdates();
    void updateOne(const QString& path);
    void updateAll();
    void markUpdates();
    void addLocationButtons();
    void addExtras();
    void updateSelCount();
    QStringList selectedPaths() const;
    void selectionAction(const QString& what);
    bool m_selecting = false;
    QWidget* m_selBar = nullptr;
    QLabel* m_selCount = nullptr;
    QPushButton* m_selToggle = nullptr;
    QPushButton* m_worldsBtn = nullptr;
    QPushButton* m_logsBtn = nullptr;
    void addRow(const QString& path, const QString& kind);
    void applyFilter();
    void lookupHashes();
    void applyHashes(const QMap<QString, QString>& hashes, int token);
    void toggleMod(QFrame* row, bool on);
    void removeRow(QFrame* row);
    void loadWorlds();
    void loadLog();

    QString m_id;
    QHash<QString, QJsonObject> m_updates;
    QPushButton* m_updBtn = nullptr;
    bool m_reloadPending = false;
    QLabel* m_icon = nullptr;
    QLabel* m_name = nullptr;
    QLabel* m_meta = nullptr;
    QLineEdit* m_search = nullptr;
    QLabel* m_count = nullptr;
    QWidget* m_rowsHost = nullptr;
    QVBoxLayout* m_rows = nullptr;
    QList<QFrame*> m_frames;
    int m_filter = 0;
    int m_token = 0;
    QListWidget* m_worlds = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QLabel* m_path = nullptr;
    QStackedWidget* m_stack = nullptr;
};

// Selector de skins: vista 3D a la izquierda y tus skins guardadas a la derecha.
class SkinsPage : public QWidget, public SkinProvider {
    Q_OBJECT
   public:
    explicit SkinsPage(QWidget* parent = nullptr);
    ~SkinsPage() override;
    void reload();

    SkinModel* getSelectedSkin() override { return m_list ? m_list->skin(m_selected) : nullptr; }
    QHash<QString, QImage> capes() override { return {}; }

   signals:
    void toast(const QString& text);

   protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

   private:
    void rebuild();
    void select(const QString& key);
    void apply();
    void addFile(const QString& file);
    void editSelected();
    void removeSelected();
    void updateControls();
    void loadCapes();
    void rebuildCapes();
    void setModelForSelected(bool slim);
    void setCapeForSelected(const QString& id);
    void recordCurrent();
    void rebuildHistory();
    void addFromText();
    QString historyDir() const;

    MinecraftAccountPtr m_acct;
    SkinList* m_list = nullptr;
    QString m_selected;
    QString m_current;
    bool m_dirty = false;
    QPushButton* m_wideBtn = nullptr;
    QPushButton* m_slimBtn = nullptr;
    QGridLayout* m_capeGrid = nullptr;
    QHash<QString, QImage> m_capes;
    QHash<QString, QString> m_capeNames;
    QLabel* m_pill = nullptr;
    QWidget* m_applyRow = nullptr;
    QLabel* m_tag = nullptr;
    Sagiri::SkinView* m_view = nullptr;
    QWidget* m_gridHost = nullptr;
    QGridLayout* m_grid = nullptr;
    QLabel* m_info = nullptr;
    QWidget* m_histHost = nullptr;
    QGridLayout* m_histGrid = nullptr;
    QLabel* m_histInfo = nullptr;
};

// Pestana Descargas: muestra el progreso de instalaciones y descargas sin abrir ventanas aparte.
class DownloadsPage : public QWidget {
    Q_OBJECT
   public:
    explicit DownloadsPage(QWidget* parent = nullptr);

   private:
    struct Row {
        QFrame* frame = nullptr;
        QLabel* title = nullptr;
        QLabel* status = nullptr;
        QProgressBar* bar = nullptr;
        QPushButton* btn = nullptr;
    };
    void sync();
    QHash<int, Row> m_rows;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_empty = nullptr;
};

// Crear una instancia eligiendo version de Minecraft y cargador de mods.
class CreateInstanceDialog : public QDialog {
    Q_OBJECT
   public:
    explicit CreateInstanceDialog(QWidget* parent);
    void accept() override;

   private:
    void fetchIndex(const QString& uid, const std::function<void(const QJsonArray&)>& cb);
    void fillMc();
    void loadLoader();

    QLineEdit* m_name = nullptr;
    QComboBox* m_mc = nullptr;
    QComboBox* m_loader = nullptr;
    QComboBox* m_lver = nullptr;
    QCheckBox* m_snap = nullptr;
    QLabel* m_status = nullptr;
    QHash<QString, QJsonArray> m_idx;
};

// Pagina "Otros launchers": muestra instancias de Prism Launcher, PolyMC y Modrinth App sin copiar archivos.
class OtherLaunchersPage : public QWidget {
    Q_OBJECT
   public:
    explicit OtherLaunchersPage(QWidget* parent = nullptr);
    void rescan();
    int pending() const { return m_scan.pending(); }

   signals:
    void changed();
    void toast(const QString& text);

   private:
    void rebuild();
    void linkAll();
    Sagiri::ExternalScan m_scan;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_info = nullptr;
};

// Pagina de capturas de pantalla del juego (de todas tus instancias).
class SagiriShotsPage : public QWidget {
    Q_OBJECT
   public:
    explicit SagiriShotsPage(QWidget* parent = nullptr);
    void reload();

   signals:
    void toast(const QString& text);

   protected:
    void keyPressEvent(QKeyEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

   private:
    struct Shot {
        QString path, instance;
        QDateTime when;
    };
    void rebuildGrid();
    void openViewer(int index);
    void showShot(int index);
    QComboBox* m_filter = nullptr;
    QStackedWidget* m_stack = nullptr;
    QGridLayout* m_grid = nullptr;
    QLabel* m_info = nullptr;
    QLabel* m_big = nullptr;
    QLabel* m_caption = nullptr;
    QPixmap m_bigPm;
    QList<Shot> m_shots;
    QList<Shot> m_visible;
    int m_cur = -1;
    int m_token = 0;
};

// Menu de bienvenida (primer inicio): pregunta si quieres accesos directos.
class SetupDialog : public QDialog {
    Q_OBJECT
   public:
    explicit SetupDialog(QWidget* parent = nullptr);
    bool wantsDesktop() const { return m_desktop; }
    bool wantsStartMenu() const { return m_start; }

   private:
    void goTo(int index);
    QStackedWidget* m_stack = nullptr;
    QPushButton* m_back = nullptr;
    QPushButton* m_next = nullptr;
    QLabel* m_step = nullptr;
    QLabel* m_accStatus = nullptr;
    QList<QPair<QString, QFrame*>> m_themeCards;
    bool m_desktop = true;
    bool m_start = false;
};

// Pagina de Minecraft Bedrock: texturas y complementos instalados (se pueden ocultar de la lista).
class BedrockPage : public QWidget {
    Q_OBJECT
   public:
    explicit BedrockPage(QWidget* parent = nullptr);
    void setLaunchHandler(const std::function<void()>& fn) { m_launch = fn; }
    void reload();

   signals:
    void toast(const QString& text);

   private:
    struct Pack {
        QString name, desc, version, uuid, dir, iconPath, kind;
        bool dev = false;
    };
    QList<Pack> scan() const;
    void rebuild();
    std::function<void()> m_launch;
    QList<Pack> m_packs;
    QString m_tab = "resource";
    bool m_showHidden = false;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_info = nullptr;
};
