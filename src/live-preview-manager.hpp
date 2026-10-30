#pragma once

#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>
#include <memory>

#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <obs-frontend-api.h>
#include <obs.h>

class QAbstractItemDelegate;
class QAbstractItemModel;
class QEvent;
class QListView;
class QMainWindow;
class QMenu;
class QWidget;
class LivePreviewToggleButton;
class LivePreviewWidget;
class LivePreviewSizingDelegate;

class LivePreviewManager final : public QObject {
public:
    explicit LivePreviewManager(QMainWindow *mainWindow);
    LivePreviewManager(QMainWindow *mainWindow, QListView *pinnedView);
    ~LivePreviewManager() override;

    void start();
    void stop();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static void frontendEventCallback(enum obs_frontend_event event, void *privateData);
    static void saveCallback(obs_data_t *saveData, bool saving, void *privateData);

    void locateSourceTree();
    void refreshPinnedViews();
    void installSizingDelegate();
    void restoreSizingDelegate();
    void notifyRowSizeHintChanged(const QModelIndex &index);
    void scheduleRefresh(int delayMs = 0);
    void refreshRows();
    void clearInjectedUi();
    void applyPendingLayout();

    static bool collectSceneItemCallback(obs_scene_t *scene, obs_sceneitem_t *item, void *param);
    std::vector<obs_sceneitem_t *> currentSceneItems() const;
    obs_sceneitem_t *sceneItemForIndex(const QModelIndex &index) const;
    static void releaseSceneItems(std::vector<obs_sceneitem_t *> &items);

    static QString sourceUuid(obs_source_t *source);
    static bool sceneItemBool(obs_sceneitem_t *item, const char *key);
    void setSceneItemBool(obs_sceneitem_t *item, const char *key, bool value);

    void injectPreviewForRow(const QModelIndex &index, QWidget *rowWidget, obs_source_t *source);
    void positionPreviewForRow(const QModelIndex &index, QWidget *rowWidget, LivePreviewWidget *preview);
    void removePreviewFromRow(const QModelIndex &index, QWidget *rowWidget);
    void restoreRowHeight(QWidget *rowWidget);

    void syncQuickButtonForRow(const QModelIndex &index, QWidget *rowWidget, obs_sceneitem_t *item,
                               bool shouldShowButton, bool previewEnabled);
    void removeQuickButtonFromRow(QWidget *rowWidget);

    void maybeInjectContextAction(QMenu *menu);
    QModelIndex contextIndexUnderCursor() const;

    void loadLegacyState(obs_data_t *saveData);
    void saveMigrationState(obs_data_t *saveData) const;
    void migrateLegacySettingsIfNeeded(const std::vector<obs_sceneitem_t *> &items);

    QPointer<QMainWindow> mainWindow_;
    QPointer<QListView> sourceTree_;
    QPointer<QAbstractItemModel> observedModel_;
    QPointer<QAbstractItemDelegate> originalSourceDelegate_;
    LivePreviewSizingDelegate *sizingDelegate_ = nullptr;
    bool originalUniformItemSizes_ = false;
    bool uniformItemSizesCaptured_ = false;
    QTimer refreshTimer_;
    QTimer scheduledRefreshTimer_;
    bool started_ = false;
    bool pinned_ = false;
    bool layoutPending_ = false;
    std::vector<std::unique_ptr<LivePreviewManager>> pinnedManagers_;

    mutable std::mutex migrationMutex_;
    std::unordered_set<std::string> pendingLegacyUuids_;
    bool legacyMigrationComplete_ = false;
};
