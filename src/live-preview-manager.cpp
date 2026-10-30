#include "live-preview-manager.hpp"
#include "live-preview-toggle-button.hpp"
#include "live-preview-widget.hpp"
#include "source-list-bridge.hpp"

#include <algorithm>
#include <utility>

#include <QAbstractButton>
#include <QAbstractItemDelegate>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QListView>
#include <QMainWindow>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QPoint>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QVariant>

#include <util/base.h>

namespace {
constexpr const char *kPreviewEnabledKey = "live_source_preview_enabled";
constexpr const char *kQuickButtonKey = "live_source_preview_quick_button";

// v1.0.x stored enabled previews globally by source UUID in plugin save data.
// v1.1.0 migrates those settings once onto the scene items in the scene that
// is active when the new version first loads.
constexpr const char *kLegacySavedArrayKey = "live_source_preview_enabled_sources";
constexpr const char *kLegacySavedUuidKey = "uuid";
constexpr const char *kLegacyMigrationCompleteKey = "live_source_preview_scene_item_migration_complete";

constexpr const char *kMenuMarker = "liveSourcePreviewMenuInjected";
constexpr const char *kOriginalMinimumHeight = "liveSourcePreviewOriginalMinimumHeight";
constexpr const char *kOriginalRowHeight = "liveSourcePreviewOriginalRowHeight";
constexpr const char *kOriginalMarginLeft = "liveSourcePreviewOriginalMarginLeft";
constexpr const char *kOriginalMarginTop = "liveSourcePreviewOriginalMarginTop";
constexpr const char *kOriginalMarginRight = "liveSourcePreviewOriginalMarginRight";
constexpr const char *kOriginalMarginBottom = "liveSourcePreviewOriginalMarginBottom";
constexpr const char *kLayoutAdjusted = "liveSourcePreviewLayoutAdjusted";
constexpr const char *kDesiredRowHeight = "liveSourcePreviewDesiredRowHeight";
constexpr int kPreviewWidth = 160;
constexpr int kPreviewHeight = 90;
constexpr int kPreviewGap = 4;
constexpr int kPreviewBottomPadding = 6;
constexpr int kRefreshIntervalMs = 400;
}

// QListView lays out rows from its item delegate's sizeHint(), independently
// of the QWidget installed for an index. This proxy delegate preserves OBS's
// native delegate behaviour while allowing only preview-enabled rows to
// advertise a taller item rectangle.
class LivePreviewSizingDelegate final : public QStyledItemDelegate {
public:
    LivePreviewSizingDelegate(QAbstractItemDelegate *baseDelegate, QListView *view, QObject *parent)
        : QStyledItemDelegate(parent), baseDelegate_(baseDelegate), view_(view)
    {
        if (baseDelegate_) {
            connect(baseDelegate_, &QAbstractItemDelegate::commitData, this, &QAbstractItemDelegate::commitData);
            connect(baseDelegate_, &QAbstractItemDelegate::closeEditor, this, &QAbstractItemDelegate::closeEditor);
            connect(baseDelegate_, &QAbstractItemDelegate::sizeHintChanged, this,
                    &QAbstractItemDelegate::sizeHintChanged);
        }
    }

    void notifySizeHintChanged(const QModelIndex &index) { emit sizeHintChanged(index); }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (baseDelegate_)
            baseDelegate_->paint(painter, option, index);
        else
            QStyledItemDelegate::paint(painter, option, index);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize hint = baseDelegate_ ? baseDelegate_->sizeHint(option, index)
                                   : QStyledItemDelegate::sizeHint(option, index);

        if (view_) {
            if (QWidget *rowWidget = view_->indexWidget(index)) {
                const QVariant desired = rowWidget->property(kDesiredRowHeight);
                if (desired.isValid())
                    hint.setHeight(std::max(hint.height(), desired.toInt()));
            }
        }

        return hint;
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        return baseDelegate_ ? baseDelegate_->createEditor(parent, option, index)
                             : QStyledItemDelegate::createEditor(parent, option, index);
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        if (baseDelegate_)
            baseDelegate_->setEditorData(editor, index);
        else
            QStyledItemDelegate::setEditorData(editor, index);
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override
    {
        if (baseDelegate_)
            baseDelegate_->setModelData(editor, model, index);
        else
            QStyledItemDelegate::setModelData(editor, model, index);
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override
    {
        if (baseDelegate_)
            baseDelegate_->updateEditorGeometry(editor, option, index);
        else
            QStyledItemDelegate::updateEditorGeometry(editor, option, index);
    }

    void destroyEditor(QWidget *editor, const QModelIndex &index) const override
    {
        if (baseDelegate_)
            baseDelegate_->destroyEditor(editor, index);
        else
            QStyledItemDelegate::destroyEditor(editor, index);
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                     const QModelIndex &index) override
    {
        return baseDelegate_ ? baseDelegate_->editorEvent(event, model, option, index)
                             : QStyledItemDelegate::editorEvent(event, model, option, index);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override
    {
        return baseDelegate_ ? baseDelegate_->helpEvent(event, view, option, index)
                             : QStyledItemDelegate::helpEvent(event, view, option, index);
    }

private:
    QPointer<QAbstractItemDelegate> baseDelegate_;
    QPointer<QListView> view_;
};

LivePreviewManager::LivePreviewManager(QMainWindow *mainWindow) : QObject(nullptr), mainWindow_(mainWindow)
{
    refreshTimer_.setInterval(kRefreshIntervalMs);
    refreshTimer_.setSingleShot(false);
    connect(&refreshTimer_, &QTimer::timeout, this, [this]() { refreshRows(); });
    scheduledRefreshTimer_.setSingleShot(true);
    connect(&scheduledRefreshTimer_, &QTimer::timeout, this, [this]() {
        if (started_)
            refreshRows();
    });
}

LivePreviewManager::LivePreviewManager(QMainWindow *mainWindow, QListView *pinnedView)
    : LivePreviewManager(mainWindow)
{
    pinned_ = true;
    sourceTree_ = pinnedView;
}

LivePreviewManager::~LivePreviewManager()
{
    stop();
}

void LivePreviewManager::start()
{
    if (started_)
        return;

    started_ = true;
    if (pinned_) installSizingDelegate();
    else locateSourceTree();
    QApplication::instance()->installEventFilter(this);
    if (pinned_) { scheduleRefresh(); return; }
    obs_frontend_add_event_callback(&LivePreviewManager::frontendEventCallback, this);
    obs_frontend_add_save_callback(&LivePreviewManager::saveCallback, this);
    refreshTimer_.start();
    scheduleRefresh();

    blog(LOG_INFO, "[Live Source Preview] Loaded v1.3.0 with Scene Sources Dock support.");
}

void LivePreviewManager::stop()
{
    if (!started_)
        return;

    started_ = false;
    refreshTimer_.stop();
    scheduledRefreshTimer_.stop();
    pinnedManagers_.clear();
    clearInjectedUi();

    if (QApplication::instance())
        QApplication::instance()->removeEventFilter(this);

    if (!pinned_) {
        obs_frontend_remove_save_callback(&LivePreviewManager::saveCallback, this);
        obs_frontend_remove_event_callback(&LivePreviewManager::frontendEventCallback, this);
    }
    restoreSizingDelegate();
    sourceTree_.clear();
}

bool LivePreviewManager::eventFilter(QObject *watched, QEvent *event)
{
    if (event && event->type() == QEvent::Show) {
        if (auto *menu = qobject_cast<QMenu *>(watched)) {
            if (!pinned_) {
                refreshPinnedViews();
                for (auto &manager : pinnedManagers_) manager->maybeInjectContextAction(menu);
            }
            maybeInjectContextAction(menu);
        }
    }

    return QObject::eventFilter(watched, event);
}

void LivePreviewManager::frontendEventCallback(enum obs_frontend_event event, void *privateData)
{
    auto *self = static_cast<LivePreviewManager *>(privateData);
    if (!self || !self->started_)
        return;

    switch (event) {
    case OBS_FRONTEND_EVENT_EXIT:
        self->stop();
        break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
        self->pinnedManagers_.clear();
        self->clearInjectedUi();
        break;
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
    case OBS_FRONTEND_EVENT_THEME_CHANGED:
        self->scheduleRefresh(50);
        break;

    case OBS_FRONTEND_EVENT_SCENE_CHANGED:
    case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
        // OBS rebuilds the native Sources rows when the preview scene changes.
        // A program transition can finish later without changing those rows;
        // clearing them here would destroy the preview that just appeared.
        QMetaObject::invokeMethod(
            self,
            [self]() {
                if (!self->started_)
                    return;
                self->scheduleRefresh();
            },
            Qt::QueuedConnection);
        break;

    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
        QMetaObject::invokeMethod(self, [self]() { self->clearInjectedUi(); }, Qt::QueuedConnection);
        break;

    default:
        break;
    }
}

void LivePreviewManager::saveCallback(obs_data_t *saveData, bool saving, void *privateData)
{
    auto *self = static_cast<LivePreviewManager *>(privateData);
    if (!self || !saveData)
        return;

    if (saving)
        self->saveMigrationState(saveData);
    else
        self->loadLegacyState(saveData);
}

void LivePreviewManager::locateSourceTree()
{
    if (!mainWindow_ || pinned_)
        return;

    auto *tree = mainWindow_->findChild<QListView *>(QStringLiteral("sources"));
    if (tree == sourceTree_) {
        if (sourceTree_ && !sizingDelegate_)
            installSizingDelegate();
        return;
    }

    restoreSizingDelegate();
    sourceTree_ = tree;

    if (sourceTree_) {
        installSizingDelegate();
        blog(LOG_INFO, "[Live Source Preview] Found OBS Sources tree.");
    }
}

void LivePreviewManager::refreshPinnedViews()
{
    if (pinned_ || !mainWindow_) return;
    pinnedManagers_.erase(std::remove_if(pinnedManagers_.begin(), pinnedManagers_.end(),
        [](const auto &manager) { return !manager->sourceTree_; }), pinnedManagers_.end());
    for (auto *view : mainWindow_->findChildren<QListView *>()) {
        if (view->property(scene_sources_bridge::viewVersionProperty).toInt() != 1) continue;
        const auto found = std::find_if(pinnedManagers_.begin(), pinnedManagers_.end(),
            [view](const auto &manager) { return manager->sourceTree_ == view; });
        if (found == pinnedManagers_.end()) {
            auto manager = std::make_unique<LivePreviewManager>(mainWindow_, view);
            manager->start();
            pinnedManagers_.push_back(std::move(manager));
        }
    }
    for (auto &manager : pinnedManagers_) manager->refreshRows();
}

void LivePreviewManager::installSizingDelegate()
{
    if (!sourceTree_ || sizingDelegate_)
        return;

    originalSourceDelegate_ = sourceTree_->itemDelegate();
    originalUniformItemSizes_ = sourceTree_->uniformItemSizes();
    uniformItemSizesCaptured_ = true;

    sourceTree_->setUniformItemSizes(false);

    sizingDelegate_ = new LivePreviewSizingDelegate(originalSourceDelegate_, sourceTree_, this);
    sourceTree_->setItemDelegate(sizingDelegate_);

    // OBS and Scene Sources Dock install row widgets after model signals are
    // emitted. Queue one refresh so newly created rows do not wait for polling.
    observedModel_ = sourceTree_->model();
    if (observedModel_) {
        const auto refresh = [this]() { scheduleRefresh(); };
        connect(observedModel_, &QAbstractItemModel::modelReset, this, refresh);
        connect(observedModel_, &QAbstractItemModel::rowsInserted, this, refresh);
        connect(observedModel_, &QAbstractItemModel::rowsRemoved, this, refresh);
        connect(observedModel_, &QAbstractItemModel::rowsMoved, this, refresh);
    }
}

void LivePreviewManager::restoreSizingDelegate()
{
    if (observedModel_)
        disconnect(observedModel_, nullptr, this, nullptr);
    observedModel_.clear();

    if (sourceTree_ && sizingDelegate_ && sourceTree_->itemDelegate() == sizingDelegate_)
        sourceTree_->setItemDelegate(originalSourceDelegate_);

    if (sourceTree_ && uniformItemSizesCaptured_)
        sourceTree_->setUniformItemSizes(originalUniformItemSizes_);

    if (sizingDelegate_) {
        delete sizingDelegate_;
        sizingDelegate_ = nullptr;
    }

    originalSourceDelegate_.clear();
    uniformItemSizesCaptured_ = false;
}

void LivePreviewManager::notifyRowSizeHintChanged(const QModelIndex &index)
{
    if (sizingDelegate_ && index.isValid())
        sizingDelegate_->notifySizeHintChanged(index);
}

void LivePreviewManager::scheduleRefresh(int delayMs)
{
    if (!started_)
        return;
    if (scheduledRefreshTimer_.isActive() && scheduledRefreshTimer_.remainingTime() <= delayMs)
        return;
    scheduledRefreshTimer_.start(delayMs);
}

bool LivePreviewManager::collectSceneItemCallback(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
    if (!item || !param)
        return true;

    auto *items = static_cast<std::vector<obs_sceneitem_t *> *>(param);

    // Match OBS SourceTreeModel's flattened ordering, including expanded
    // group children. The group's own "collapsed" setting is scene-item UI
    // state, so it is the correct source of truth here as well.
    if (obs_sceneitem_is_group(item)) {
        obs_data_t *privateSettings = obs_sceneitem_get_private_settings(item);
        const bool collapsed = privateSettings ? obs_data_get_bool(privateSettings, "collapsed") : false;
        if (privateSettings)
            obs_data_release(privateSettings);

        if (!collapsed) {
            if (obs_scene_t *groupScene = obs_sceneitem_group_get_scene(item))
                obs_scene_enum_items(groupScene, &LivePreviewManager::collectSceneItemCallback, items);
        }
    }

    obs_sceneitem_addref(item);
    items->insert(items->begin(), item);
    return true;
}

std::vector<obs_sceneitem_t *> LivePreviewManager::currentSceneItems() const
{
    std::vector<obs_sceneitem_t *> items;
    if (pinned_) {
        if (sourceTree_ && sourceTree_->model())
            for (int row = 0; row < sourceTree_->model()->rowCount(); ++row)
                items.push_back(scene_sources_bridge::resolve(sourceTree_->model()->index(row, 0).data(scene_sources_bridge::itemRole).toMap()));
        return items;
    }

    obs_source_t *sceneSource = nullptr;
    if (obs_frontend_preview_program_mode_active())
        sceneSource = obs_frontend_get_current_preview_scene();
    if (!sceneSource)
        sceneSource = obs_frontend_get_current_scene();
    if (!sceneSource)
        return items;

    if (obs_scene_t *scene = obs_scene_from_source(sceneSource))
        obs_scene_enum_items(scene, &LivePreviewManager::collectSceneItemCallback, &items);

    obs_source_release(sceneSource);
    return items;
}

obs_sceneitem_t *LivePreviewManager::sceneItemForIndex(const QModelIndex &index) const
{
    if (!index.isValid() || index.parent().isValid())
        return nullptr;
    if (pinned_)
        return sourceTree_ && index.model() == sourceTree_->model()
            ? scene_sources_bridge::resolve(index.data(scene_sources_bridge::itemRole).toMap()) : nullptr;

    std::vector<obs_sceneitem_t *> items = currentSceneItems();
    const int row = index.row();
    if (row < 0 || static_cast<size_t>(row) >= items.size()) {
        releaseSceneItems(items);
        return nullptr;
    }

    obs_sceneitem_t *selected = items[static_cast<size_t>(row)];
    items[static_cast<size_t>(row)] = nullptr;
    releaseSceneItems(items);
    return selected; // caller owns the reference acquired during enumeration
}

void LivePreviewManager::releaseSceneItems(std::vector<obs_sceneitem_t *> &items)
{
    for (obs_sceneitem_t *item : items) {
        if (item)
            obs_sceneitem_release(item);
    }
    items.clear();
}

QString LivePreviewManager::sourceUuid(obs_source_t *source)
{
    if (!source)
        return {};

    const char *uuid = obs_source_get_uuid(source);
    return uuid ? QString::fromUtf8(uuid) : QString{};
}

bool LivePreviewManager::sceneItemBool(obs_sceneitem_t *item, const char *key)
{
    if (!item || !key)
        return false;

    obs_data_t *settings = obs_sceneitem_get_private_settings(item);
    if (!settings)
        return false;

    const bool value = obs_data_get_bool(settings, key);
    obs_data_release(settings);
    return value;
}

void LivePreviewManager::setSceneItemBool(obs_sceneitem_t *item, const char *key, bool value)
{
    if (!item || !key)
        return;

    obs_data_t *settings = obs_sceneitem_get_private_settings(item);
    if (!settings)
        return;

    obs_data_set_bool(settings, key, value);
    obs_data_release(settings);

    refreshRows();
    obs_frontend_save();
}

void LivePreviewManager::injectPreviewForRow(const QModelIndex &index, QWidget *rowWidget, obs_source_t *source)
{
    if (!sourceTree_ || !rowWidget || !source)
        return;

    const QString uuid = sourceUuid(source);
    if (uuid.isEmpty())
        return;

    if (auto *existing = rowWidget->findChild<LivePreviewWidget *>(QStringLiteral("LiveSourcePreviewWidget"),
                                                                  Qt::FindDirectChildrenOnly)) {
        if (existing->sourceUuid() == uuid) {
            positionPreviewForRow(index, rowWidget, existing);
            return;
        }
        delete existing;
    }

    auto *layout = qobject_cast<QHBoxLayout *>(rowWidget->layout());
    if (!layout) {
        blog(LOG_WARNING, "[Live Source Preview] Source row layout was not a QHBoxLayout; preview skipped.");
        return;
    }

    if (!rowWidget->property(kLayoutAdjusted).toBool()) {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        layout->getContentsMargins(&left, &top, &right, &bottom);

        rowWidget->setProperty(kOriginalMinimumHeight, rowWidget->minimumHeight());
        rowWidget->setProperty(kOriginalRowHeight, std::max(rowWidget->height(), rowWidget->minimumSizeHint().height()));
        rowWidget->setProperty(kOriginalMarginLeft, left);
        rowWidget->setProperty(kOriginalMarginTop, top);
        rowWidget->setProperty(kOriginalMarginRight, right);
        rowWidget->setProperty(kOriginalMarginBottom, bottom);
        rowWidget->setProperty(kLayoutAdjusted, true);
    }

    auto *preview = new LivePreviewWidget(source, rowWidget);
    positionPreviewForRow(index, rowWidget, preview);
    preview->show();
    preview->raise();

    scheduleRefresh(0);
}

void LivePreviewManager::positionPreviewForRow(const QModelIndex &index, QWidget *rowWidget, LivePreviewWidget *preview)
{
    if (!rowWidget || !preview)
        return;

    auto *layout = qobject_cast<QHBoxLayout *>(rowWidget->layout());
    if (!layout)
        return;

    const int left = rowWidget->property(kOriginalMarginLeft).toInt();
    const int top = rowWidget->property(kOriginalMarginTop).toInt();
    const int right = rowWidget->property(kOriginalMarginRight).toInt();
    const int bottom = rowWidget->property(kOriginalMarginBottom).toInt();
    const int originalRowHeight = std::max(1, rowWidget->property(kOriginalRowHeight).toInt());

    const int availableWidth = std::max(96, rowWidget->width() - left - right);
    const int previewWidth = std::min(kPreviewWidth, availableWidth);
    const int previewHeight = std::max(54, qRound(static_cast<double>(previewWidth) * kPreviewHeight / kPreviewWidth));

    const int desiredRowHeight = originalRowHeight + previewHeight + kPreviewGap + kPreviewBottomPadding;
    if (rowWidget->property(kDesiredRowHeight).toInt() != desiredRowHeight) {
        layout->setContentsMargins(left, top, right,
                                   bottom + previewHeight + kPreviewGap + kPreviewBottomPadding);
        rowWidget->setProperty(kDesiredRowHeight, desiredRowHeight);
        rowWidget->setMinimumHeight(std::max(rowWidget->property(kOriginalMinimumHeight).toInt(), desiredRowHeight));
        notifyRowSizeHintChanged(index);
        layoutPending_ = true;
    }

    const int x = left + std::max(0, (rowWidget->width() - left - right - previewWidth) / 2);
    const int y = std::max(top, rowWidget->height() - bottom - kPreviewBottomPadding - previewHeight);
    const QRect geometry(x, y, previewWidth, previewHeight);
    if (preview->geometry() != geometry)
        preview->setGeometry(geometry);
}

void LivePreviewManager::restoreRowHeight(QWidget *rowWidget)
{
    if (!rowWidget)
        return;

    if (auto *layout = qobject_cast<QHBoxLayout *>(rowWidget->layout())) {
        if (rowWidget->property(kLayoutAdjusted).toBool()) {
            layout->setContentsMargins(rowWidget->property(kOriginalMarginLeft).toInt(),
                                       rowWidget->property(kOriginalMarginTop).toInt(),
                                       rowWidget->property(kOriginalMarginRight).toInt(),
                                       rowWidget->property(kOriginalMarginBottom).toInt());
        }
    }

    const QVariant original = rowWidget->property(kOriginalMinimumHeight);
    if (original.isValid())
        rowWidget->setMinimumHeight(original.toInt());

    rowWidget->setProperty(kOriginalMinimumHeight, QVariant{});
    rowWidget->setProperty(kOriginalRowHeight, QVariant{});
    rowWidget->setProperty(kOriginalMarginLeft, QVariant{});
    rowWidget->setProperty(kOriginalMarginTop, QVariant{});
    rowWidget->setProperty(kOriginalMarginRight, QVariant{});
    rowWidget->setProperty(kOriginalMarginBottom, QVariant{});
    rowWidget->setProperty(kLayoutAdjusted, QVariant{});
    rowWidget->setProperty(kDesiredRowHeight, QVariant{});
}

void LivePreviewManager::removePreviewFromRow(const QModelIndex &index, QWidget *rowWidget)
{
    if (!rowWidget)
        return;

    bool changed = false;
    auto *preview = rowWidget->findChild<LivePreviewWidget *>(QStringLiteral("LiveSourcePreviewWidget"),
                                                              Qt::FindDirectChildrenOnly);
    if (preview) {
        delete preview;
        changed = true;
    }

    if (rowWidget->property(kLayoutAdjusted).toBool()) {
        restoreRowHeight(rowWidget);
        changed = true;
    }

    if (changed) {
        notifyRowSizeHintChanged(index);
        layoutPending_ = true;
    }
}

void LivePreviewManager::syncQuickButtonForRow(const QModelIndex &index, QWidget *rowWidget, obs_sceneitem_t *,
                                                bool shouldShowButton, bool previewEnabled)
{
    if (!rowWidget)
        return;

    auto *button = rowWidget->findChild<LivePreviewToggleButton *>(QStringLiteral("LiveSourcePreviewQuickToggle"),
                                                                   Qt::FindDirectChildrenOnly);

    if (!shouldShowButton) {
        if (button)
            removeQuickButtonFromRow(rowWidget);
        return;
    }

    if (!button) {
        auto *layout = qobject_cast<QHBoxLayout *>(rowWidget->layout());
        if (!layout)
            return;

        // OBS's lock control is the last native QAbstractButton in the row.
        // Insert immediately before it so the quick toggle reads naturally as
        // Visibility -> Live Preview -> Lock.
        QAbstractButton *lockButton = nullptr;
        int lockIndex = -1;
        const auto nativeButtons = rowWidget->findChildren<QAbstractButton *>(QString{}, Qt::FindDirectChildrenOnly);
        for (QAbstractButton *candidate : nativeButtons) {
            if (!candidate || qobject_cast<LivePreviewToggleButton *>(candidate))
                continue;
            const int candidateIndex = layout->indexOf(candidate);
            if (candidateIndex > lockIndex) {
                lockIndex = candidateIndex;
                lockButton = candidate;
            }
        }

        button = new LivePreviewToggleButton(rowWidget);

        // Match the native OBS control geometry rather than assuming every
        // theme/DPI combination uses a 16x16 button. The custom glyph paints
        // itself centred inside this geometry.
        if (lockButton) {
            QSize nativeSize = lockButton->size();
            if (nativeSize.width() <= 0 || nativeSize.height() <= 0)
                nativeSize = lockButton->sizeHint();
            if (nativeSize.width() > 0 && nativeSize.height() > 0)
                button->setFixedSize(nativeSize);
        }

        lockIndex = lockButton ? layout->indexOf(lockButton) : -1;
        if (lockIndex >= 0)
            layout->insertWidget(lockIndex, button, 0, Qt::AlignVCenter);
        else
            layout->addWidget(button, 0, Qt::AlignVCenter);

        const QPersistentModelIndex persistentIndex(index);
        connect(button, &QAbstractButton::clicked, this, [this, persistentIndex](bool checked) {
            if (!persistentIndex.isValid())
                return;

            const QModelIndex currentIndex = persistentIndex;
            obs_sceneitem_t *sceneItem = sceneItemForIndex(currentIndex);
            if (!sceneItem)
                return;

            setSceneItemBool(sceneItem, kPreviewEnabledKey, checked);
            obs_sceneitem_release(sceneItem);
        });
    }

    button->blockSignals(true);
    button->setChecked(previewEnabled);
    button->syncTooltip();
    button->blockSignals(false);
    button->show();
}

void LivePreviewManager::removeQuickButtonFromRow(QWidget *rowWidget)
{
    if (!rowWidget)
        return;

    auto *button = rowWidget->findChild<LivePreviewToggleButton *>(QStringLiteral("LiveSourcePreviewQuickToggle"),
                                                                   Qt::FindDirectChildrenOnly);
    if (!button)
        return;

    if (auto *layout = qobject_cast<QHBoxLayout *>(rowWidget->layout()))
        layout->removeWidget(button);
    delete button;
}

void LivePreviewManager::refreshRows()
{
    if (!started_ || !mainWindow_)
        return;
    if (!pinned_) refreshPinnedViews();
    else if (sourceTree_ && !sourceTree_->isVisible()) { clearInjectedUi(); return; }

    if (!sourceTree_)
        locateSourceTree();
    if (!sourceTree_ || !sourceTree_->model())
        return;

    std::vector<obs_sceneitem_t *> items = currentSceneItems();
    if (!pinned_) migrateLegacySettingsIfNeeded(items);

    QAbstractItemModel *model = sourceTree_->model();
    const int rows = model->rowCount(QModelIndex{});

    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model->index(row, 0, QModelIndex{});
        QWidget *rowWidget = sourceTree_->indexWidget(index);
        if (!rowWidget)
            continue;

        obs_sceneitem_t *item = static_cast<size_t>(row) < items.size() ? items[static_cast<size_t>(row)] : nullptr;
        if (!item) {
            removePreviewFromRow(index, rowWidget);
            removeQuickButtonFromRow(rowWidget);
            continue;
        }

        obs_source_t *source = obs_sceneitem_get_source(item);
        if (!source) {
            removePreviewFromRow(index, rowWidget);
            removeQuickButtonFromRow(rowWidget);
            continue;
        }

        const bool videoCapable = (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO) != 0;
        const bool previewEnabled = videoCapable && sceneItemBool(item, kPreviewEnabledKey);
        const bool quickButtonVisible = videoCapable && sceneItemBool(item, kQuickButtonKey);

        if (previewEnabled)
            injectPreviewForRow(index, rowWidget, source);
        else
            removePreviewFromRow(index, rowWidget);

        syncQuickButtonForRow(index, rowWidget, item, quickButtonVisible, previewEnabled);
    }

    releaseSceneItems(items);
    applyPendingLayout();
}

void LivePreviewManager::clearInjectedUi()
{
    if (!sourceTree_ || !sourceTree_->model())
        return;

    QAbstractItemModel *model = sourceTree_->model();
    const int rows = model->rowCount(QModelIndex{});
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model->index(row, 0, QModelIndex{});
        if (QWidget *rowWidget = sourceTree_->indexWidget(index)) {
            removePreviewFromRow(index, rowWidget);
            removeQuickButtonFromRow(rowWidget);
        }
    }
    applyPendingLayout();
}

void LivePreviewManager::applyPendingLayout()
{
    if (!layoutPending_)
        return;
    layoutPending_ = false;
    if (sourceTree_) {
        sourceTree_->doItemsLayout();
        sourceTree_->viewport()->update();
    }
}

QModelIndex LivePreviewManager::contextIndexUnderCursor() const
{
    if (!sourceTree_ || !sourceTree_->viewport())
        return {};

    const QPoint local = sourceTree_->viewport()->mapFromGlobal(QCursor::pos());
    if (!sourceTree_->viewport()->rect().contains(local))
        return {};

    return sourceTree_->indexAt(local);
}

void LivePreviewManager::maybeInjectContextAction(QMenu *menu)
{
    if (!menu || !mainWindow_ || menu->property(kMenuMarker).toBool())
        return;

    if (!sourceTree_)
        locateSourceTree();
    const auto markedIndex = menu->property(scene_sources_bridge::menuIndexProperty).value<QPersistentModelIndex>();
    if (pinned_) {
        if (!sourceTree_ || !markedIndex.isValid() || markedIndex.model() != sourceTree_->model()) return;
    } else if (markedIndex.isValid() || menu->property("sceneSourcesSceneMenu").toBool() || menu->parentWidget() != mainWindow_) return;
    const QModelIndex index = pinned_ ? QModelIndex(markedIndex) : contextIndexUnderCursor();
    if (!index.isValid())
        return;

    obs_sceneitem_t *item = sceneItemForIndex(index);
    if (!item)
        return;

    obs_source_t *source = obs_sceneitem_get_source(item);
    if (!source || (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO) == 0) {
        obs_sceneitem_release(item);
        return;
    }

    const QString sourceName = QString::fromUtf8(obs_source_get_name(source));
    const bool previewEnabled = sceneItemBool(item, kPreviewEnabledKey);
    const bool quickButtonVisible = sceneItemBool(item, kQuickButtonKey);
    obs_sceneitem_release(item);

    menu->setProperty(kMenuMarker, true);
    menu->addSeparator();

    QMenu *previewMenu = menu->addMenu(QStringLiteral("Live Preview"));

    QAction *enableAction = previewMenu->addAction(QStringLiteral("Enable Live Preview in This Scene"));
    enableAction->setCheckable(true);
    enableAction->setChecked(previewEnabled);
    enableAction->setToolTip(
        QStringLiteral("Show a continuously live inline preview of %1 for this scene item. The same source can have a different setting in other scenes.")
            .arg(sourceName));

    QAction *quickAction = previewMenu->addAction(QStringLiteral("Show Quick Toggle Button"));
    quickAction->setCheckable(true);
    quickAction->setChecked(quickButtonVisible);
    quickAction->setToolTip(
        QStringLiteral("Add a one-click Live Preview button beside the normal Visibility and Lock controls for this scene item."));

    const QPersistentModelIndex persistentIndex(index);

    connect(enableAction, &QAction::toggled, this, [this, persistentIndex](bool checked) {
        if (!persistentIndex.isValid())
            return;
        const QModelIndex currentIndex = persistentIndex;
        obs_sceneitem_t *sceneItem = sceneItemForIndex(currentIndex);
        if (!sceneItem)
            return;
        setSceneItemBool(sceneItem, kPreviewEnabledKey, checked);
        obs_sceneitem_release(sceneItem);
    });

    connect(quickAction, &QAction::toggled, this, [this, persistentIndex](bool checked) {
        if (!persistentIndex.isValid())
            return;
        const QModelIndex currentIndex = persistentIndex;
        obs_sceneitem_t *sceneItem = sceneItemForIndex(currentIndex);
        if (!sceneItem)
            return;
        setSceneItemBool(sceneItem, kQuickButtonKey, checked);
        obs_sceneitem_release(sceneItem);
    });
}

void LivePreviewManager::loadLegacyState(obs_data_t *saveData)
{
    std::unordered_set<std::string> legacy;
    const bool alreadyMigrated = obs_data_get_bool(saveData, kLegacyMigrationCompleteKey);

    if (!alreadyMigrated) {
        obs_data_array_t *array = obs_data_get_array(saveData, kLegacySavedArrayKey);
        if (array) {
            const size_t count = obs_data_array_count(array);
            for (size_t i = 0; i < count; ++i) {
                obs_data_t *entry = obs_data_array_item(array, i);
                if (!entry)
                    continue;

                const char *uuid = obs_data_get_string(entry, kLegacySavedUuidKey);
                if (uuid && *uuid)
                    legacy.emplace(uuid);

                obs_data_release(entry);
            }
            obs_data_array_release(array);
        }
    }

    {
        std::lock_guard<std::mutex> lock(migrationMutex_);
        pendingLegacyUuids_ = std::move(legacy);
        legacyMigrationComplete_ = alreadyMigrated || pendingLegacyUuids_.empty();
    }

    scheduleRefresh(50);
}

void LivePreviewManager::saveMigrationState(obs_data_t *saveData) const
{
    std::lock_guard<std::mutex> lock(migrationMutex_);
    obs_data_set_bool(saveData, kLegacyMigrationCompleteKey, legacyMigrationComplete_);

    // Until migration has run, preserve the old UUID list so a save during
    // startup cannot discard it. Once migrated, save an empty legacy array.
    obs_data_array_t *array = obs_data_array_create();
    if (!legacyMigrationComplete_) {
        for (const std::string &uuid : pendingLegacyUuids_) {
            obs_data_t *entry = obs_data_create();
            obs_data_set_string(entry, kLegacySavedUuidKey, uuid.c_str());
            obs_data_array_push_back(array, entry);
            obs_data_release(entry);
        }
    }
    obs_data_set_array(saveData, kLegacySavedArrayKey, array);
    obs_data_array_release(array);
}

void LivePreviewManager::migrateLegacySettingsIfNeeded(const std::vector<obs_sceneitem_t *> &items)
{
    std::unordered_set<std::string> legacy;
    {
        std::lock_guard<std::mutex> lock(migrationMutex_);
        if (legacyMigrationComplete_)
            return;
        legacy = pendingLegacyUuids_;
    }

    for (obs_sceneitem_t *item : items) {
        if (!item)
            continue;

        obs_source_t *source = obs_sceneitem_get_source(item);
        const QString uuid = sourceUuid(source);
        if (uuid.isEmpty() || !legacy.contains(uuid.toStdString()))
            continue;

        obs_data_t *settings = obs_sceneitem_get_private_settings(item);
        if (settings) {
            obs_data_set_bool(settings, kPreviewEnabledKey, true);
            obs_data_release(settings);
        }
    }

    {
        std::lock_guard<std::mutex> lock(migrationMutex_);
        pendingLegacyUuids_.clear();
        legacyMigrationComplete_ = true;
    }

    blog(LOG_INFO,
         "[Live Source Preview] Migrated v1.0.x source-level preview settings onto the current scene's scene items.");
    QTimer::singleShot(0, this, []() { obs_frontend_save(); });
}
