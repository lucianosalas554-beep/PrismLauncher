// SPDX-License-Identifier: GPL-3.0-only
// Ventana principal de SagiriPrism con el diseno de la app de Modrinth: barra superior, barra lateral de iconos,
// Biblioteca, Descubrir, Skins, Videos, Cuenta, Configuracion y pagina de instancia. Sin acentos a proposito.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>
#include <QSet>
#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QPair>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <functional>

class InstancePage;
class MainWindow;
namespace Sagiri {
class DiscordPresence;
}
class QDragEnterEvent;
class QDropEvent;
class OtherLaunchersPage;
class BedrockPage;
class SagiriShotsPage;
class SkinsPage;
class QButtonGroup;
class QCheckBox;
class QFrame;
class QComboBox;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

class BloqueWindow : public QMainWindow {
    Q_OBJECT
   public:
    explicit BloqueWindow(MainWindow* classicWindow);

   protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

   private:
    enum Page { PageLibrary = 0, PageDiscover = 1, PageSkins = 2, PageVideos = 3, PageAccount = 4, PageSettings = 5, PageInstance = 6, PageDownloads = 7, PageOthers = 8, PageShots = 9, PageBedrock = 10 };

    QWidget* makeLibrary();
    QWidget* makeDiscover();
    QWidget* makeVideos();
    QWidget* makeAccount();
    QWidget* makeSettings();

    void go(int page, bool record = true);
    void goBack();
    void goForward();
    void restoreEntry(const QPair<int, QString>& e);
    void updateCrumb();
    void updateNavButtons();
    void updateStatus();
    void checkOthers();
    void updateDownloadsButton();
    void applyTheme();
    void refresh();
    void rebuildLibrary();
    void rebuildRail();
    void updateAccount();
    void showProfileMenu();
    void toast(const QString& text);
    QPixmap avatar(int px) const;

    void openInstance(const QString& id);
    void launch(const QString& id);
    void changeIcon(const QString& id);
    void deleteInstance(const QString& id);
    void openFolder(const QString& id);
    void createInstance();
    void renameInstance(const QString& id);
    bool installLocalFile(const QString& path, const QString& instId);
    void duplicateInstance(const QString& id);
    void repairInstance(const QString& id);
    void stopRunning();
    void openWorlds(const QString& id);
    void openLogs(const QString& id);
    void joinWorld(const QString& instId, const QString& folder);
    void addHomeSection();
    void addLibraryFilters();
    void applyLibraryFilters();
    bool libraryMatches(const QString& instId) const;
    void openInstanceSettings(const QString& id);
    void exportMrpack(const QString& id);
    void moveToGroup(const QString& id, const QString& group);
    void applyCustomGroups();
    void openProjectDetail(const QString& source, const QString& id, const QString& type);
    void changeVersion(const QString& instId, const QString& path);
    void checkDependencies(const QString& instId);
    void openServers(const QString& id);
    void joinServer(const QString& instId, const QString& address);
    void installDatapack(const QString& projectId, const QString& instId, const QString& name);
    void detectGames();
    void addGameCards();
    void loadInstalled(const QString& instId, const std::function<void()>& done);
    void applyInstalledMarks();
    void markInstalledRow(QFrame* row, const QString& key, const QString& type, const QString& id);
    void checkThenInstall(const QString& instId, const QString& key, const std::function<void()>& install);
    void showSetupIfNeeded();
    void importModpack(const QString& path, const QString& name, int hubId = 0, const QString& iconKey = QString());
    QString pickInstance();

    void rebuildCategories();
    void loadDiscover(bool reset);
    void installModpack(const QString& projectId, const QString& title, const QString& iconUrl = QString());
    void installCurseForgeModpack(const QString& modId, const QString& name, const QString& iconUrl);
    void installCurseForge(const QString& modId, const QString& type, const QString& instId, const QString& name, const QString& website,
                           const QString& author = QString(), const QString& iconUrl = QString());
    void loadCurseForge(int token);
    void setSource(const QString& src);
    void fetchPackIcon(const QString& url, const QString& key, const std::function<void(const QString&)>& done);
    void applyModpackIcons();
    void installProject(const QString& projectId, const QString& type, const QString& instId, const QString& title);
    void fetchVersion(const QString& projectId, const QString& type, const QString& mc, const QString& loader, bool filtered,
                      const std::function<void(const QJsonObject&)>& cb);
    void downloadVersionFile(const QJsonObject& version, const QString& dir, const std::function<void(bool, const QString&)>& done);
    void loadFeed(int which);

    QPointer<MainWindow> m_classic;
    QStackedWidget* m_pages = nullptr;
    QButtonGroup* m_rail = nullptr;
    QVBoxLayout* m_railInst = nullptr;
    QLabel* m_logo = nullptr;
    QLabel* m_crumbIcon = nullptr;
    QLabel* m_crumbText = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QPushButton* m_avatarBtn = nullptr;
    QPushButton* m_dlBtn = nullptr;
    OtherLaunchersPage* m_others = nullptr;
    SagiriShotsPage* m_shots = nullptr;
    QWidget* m_othersBanner = nullptr;
    QLabel* m_othersText = nullptr;
    int m_othersPending = 0;
    Sagiri::DiscordPresence* m_discord = nullptr;
    BedrockPage* m_bedrock = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QString m_runningKey;
    bool m_hideInstalled = false;
    QString m_fLoader;
    QString m_fVersion;
    int m_fModpack = 0;
    QList<QVariantMap> m_games;
    QHash<QString, QSet<QString>> m_installed;
    QTimer m_blurPersist;
    QTimer m_alphaPersist;
    int m_blurValue = 0;
    int m_alphaValue = 78;
    QTimer m_statusTimer;
    QTimer m_resizeTimer;
    QList<QPair<int, QString>> m_hist;
    int m_histPos = -1;
    QString m_curInst;

    QLineEdit* m_libSearch = nullptr;
    QComboBox* m_libSort = nullptr;
    QComboBox* m_libGroup = nullptr;
    QWidget* m_libHost = nullptr;
    QVBoxLayout* m_libLayout = nullptr;

    InstancePage* m_instPage = nullptr;
    SkinsPage* m_skins = nullptr;

    QString m_dType = "modpack";
    QString m_dSource = "modrinth";
    QPushButton* m_srcMr = nullptr;
    QPushButton* m_srcCf = nullptr;
    QWidget* m_dCatLabel = nullptr;
    QWidget* m_dCatHost = nullptr;
    QLineEdit* m_dSearch = nullptr;
    QComboBox* m_dSort = nullptr;
    QComboBox* m_dLimit = nullptr;
    QComboBox* m_dVer = nullptr;
    QComboBox* m_dLoader = nullptr;
    QVBoxLayout* m_dRows = nullptr;
    QVBoxLayout* m_dCats = nullptr;
    QList<QPushButton*> m_dCatBoxes;
    QLabel* m_dPageLabel = nullptr;
    QWidget* m_dTargetRow = nullptr;
    QLabel* m_dTargetLabel = nullptr;
    QPushButton* m_dPrev = nullptr;
    QPushButton* m_dNext = nullptr;
    QTimer m_dTimer;
    QString m_dInstId;
    int m_dPage = 0;
    int m_dTotal = 0;
    int m_dToken = 0;

    QButtonGroup* m_vidTabs = nullptr;
    QStackedWidget* m_vidStack = nullptr;
    QGridLayout* m_vidGrid[3] = { nullptr, nullptr, nullptr };
    bool m_vidLoaded[3] = { false, false, false };

    QLabel* m_accAvatar = nullptr;
    QLabel* m_accName = nullptr;
    QListWidget* m_accounts = nullptr;
};
