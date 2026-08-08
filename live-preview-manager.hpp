#pragma once

#include <mutex>
#include <string>
#include <unordered_set>

#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <obs-frontend-api.h>
#include <obs.h>

class QAbstractItemDelegate;
class QEvent;
class QListView;
class QMainWindow;
class QMenu;
class QWidget;
class LivePreviewWidget;
class LivePreviewSizingDelegate;

class LivePreviewManager final : public QObject {
public:
    explicit LivePreviewManager(QMainWindow *mainWindow);
    ~LivePreviewManager() override;

    void start();
    void stop();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static void frontendEventCallback(enum obs_frontend_event event, void *privateData);
    static void saveCallback(obs_data_t *saveData, bool saving, void *privateData);

    void locateSourceTree();
    void installSizingDelegate();
    void restoreSizingDelegate();
    void notifyRowSizeHintChanged(const QModelIndex &index);
    void scheduleRefresh(int delayMs = 0);
    void refreshRows();
    void refreshRowsUnder(const QModelIndex &parent);
    void clearInjectedPreviews();
    void clearInjectedPreviewsUnder(const QModelIndex &parent);

    obs_source_t *sourceForIndex(const QModelIndex &index) const;
    QString sourceNameForIndex(const QModelIndex &index) const;
    QString sourceUuid(obs_source_t *source) const;

    bool isPreviewEnabled(const QString &uuid) const;
    void setPreviewEnabled(const QString &uuid, bool enabled);
    void injectPreviewForRow(const QModelIndex &index, QWidget *rowWidget, obs_source_t *source);
    void positionPreviewForRow(const QModelIndex &index, QWidget *rowWidget, LivePreviewWidget *preview);
    void removePreviewFromRow(const QModelIndex &index, QWidget *rowWidget);
    void restoreRowHeight(QWidget *rowWidget);

    void maybeInjectContextAction(QMenu *menu);
    QModelIndex contextIndexUnderCursor() const;

    void saveState(obs_data_t *saveData) const;
    void loadState(obs_data_t *saveData);

    QPointer<QMainWindow> mainWindow_;
    QPointer<QListView> sourceTree_;
    QPointer<QAbstractItemDelegate> originalSourceDelegate_;
    LivePreviewSizingDelegate *sizingDelegate_ = nullptr;
    bool originalUniformItemSizes_ = false;
    bool uniformItemSizesCaptured_ = false;
    QTimer refreshTimer_;
    bool started_ = false;

    mutable std::mutex enabledMutex_;
    std::unordered_set<std::string> enabledUuids_;
};
