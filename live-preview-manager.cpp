#include "live-preview-manager.hpp"
#include "live-preview-widget.hpp"

#include <algorithm>
#include <utility>

#include <QAbstractItemDelegate>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCursor>
#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QListView>
#include <QMainWindow>
#include <QMenu>
#include <QMetaObject>
#include <QPainter>
#include <QPoint>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QVariant>

#include <util/base.h>

namespace {
constexpr const char *kSavedArrayKey = "live_source_preview_enabled_sources";
constexpr const char *kSavedUuidKey = "uuid";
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
// of the QWidget installed for an index.  Merely increasing SourceTreeItem's
// minimum height therefore makes the preview widget larger without moving the
// following model row.  This proxy delegate preserves OBS's native delegate
// behaviour while allowing only preview-enabled rows to advertise a taller
// item rectangle.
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

LivePreviewManager::LivePreviewManager(QMainWindow *mainWindow) : QObject(mainWindow), mainWindow_(mainWindow)
{
    refreshTimer_.setInterval(kRefreshIntervalMs);
    refreshTimer_.setSingleShot(false);
    connect(&refreshTimer_, &QTimer::timeout, this, [this]() { refreshRows(); });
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
    locateSourceTree();
    QApplication::instance()->installEventFilter(this);
    obs_frontend_add_event_callback(&LivePreviewManager::frontendEventCallback, this);
    obs_frontend_add_save_callback(&LivePreviewManager::saveCallback, this);
    refreshTimer_.start();
    scheduleRefresh();

    blog(LOG_INFO, "[Live Source Preview] Loaded.");
}

void LivePreviewManager::stop()
{
    if (!started_)
        return;

    started_ = false;
    refreshTimer_.stop();
    clearInjectedPreviews();

    if (QApplication::instance())
        QApplication::instance()->removeEventFilter(this);

    obs_frontend_remove_save_callback(&LivePreviewManager::saveCallback, this);
    obs_frontend_remove_event_callback(&LivePreviewManager::frontendEventCallback, this);
    restoreSizingDelegate();
    sourceTree_.clear();
}

bool LivePreviewManager::eventFilter(QObject *watched, QEvent *event)
{
    if (event && event->type() == QEvent::Show) {
        if (auto *menu = qobject_cast<QMenu *>(watched))
            maybeInjectContextAction(menu);
    }

    return QObject::eventFilter(watched, event);
}

void LivePreviewManager::frontendEventCallback(enum obs_frontend_event event, void *privateData)
{
    auto *self = static_cast<LivePreviewManager *>(privateData);
    if (!self || !self->started_)
        return;

    switch (event) {
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
    case OBS_FRONTEND_EVENT_SCENE_CHANGED:
    case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
    case OBS_FRONTEND_EVENT_THEME_CHANGED:
        self->scheduleRefresh(50);
        break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
        QMetaObject::invokeMethod(self, [self]() { self->clearInjectedPreviews(); }, Qt::QueuedConnection);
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
        self->saveState(saveData);
    else
        self->loadState(saveData);
}

void LivePreviewManager::locateSourceTree()
{
    if (!mainWindow_)
        return;

    auto *tree = mainWindow_->findChild<QListView *>(QStringLiteral("sources"));
    if (tree == sourceTree_) {
        if (sourceTree_ && !sizingDelegate_)
            installSizingDelegate();
        return;
    }

    // Restore the previous view before switching in case OBS rebuilt the dock.
    restoreSizingDelegate();
    sourceTree_ = tree;

    if (sourceTree_) {
        installSizingDelegate();
        blog(LOG_INFO, "[Live Source Preview] Found OBS Sources tree.");
    }
}

void LivePreviewManager::installSizingDelegate()
{
    if (!sourceTree_ || sizingDelegate_)
        return;

    originalSourceDelegate_ = sourceTree_->itemDelegate();
    originalUniformItemSizes_ = sourceTree_->uniformItemSizes();
    uniformItemSizesCaptured_ = true;

    // Per-row preview heights require non-uniform list item sizing.
    sourceTree_->setUniformItemSizes(false);

    sizingDelegate_ = new LivePreviewSizingDelegate(originalSourceDelegate_, sourceTree_, this);
    sourceTree_->setItemDelegate(sizingDelegate_);
}

void LivePreviewManager::restoreSizingDelegate()
{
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
    QTimer::singleShot(delayMs, this, [this]() {
        if (started_)
            refreshRows();
    });
}

QString LivePreviewManager::sourceNameForIndex(const QModelIndex &index) const
{
    if (!index.isValid())
        return {};

    QString name = index.data(Qt::AccessibleTextRole).toString();
    if (!name.isEmpty())
        return name;

    name = index.data(Qt::DisplayRole).toString();
    if (!name.isEmpty())
        return name;

    if (sourceTree_) {
        QWidget *rowWidget = sourceTree_->indexWidget(index);
        if (rowWidget) {
            const auto labels = rowWidget->findChildren<QLabel *>();
            for (QLabel *label : labels) {
                if (label && !label->text().isEmpty())
                    return label->text();
            }
        }
    }

    return {};
}

obs_source_t *LivePreviewManager::sourceForIndex(const QModelIndex &index) const
{
    const QString name = sourceNameForIndex(index);
    if (name.isEmpty())
        return nullptr;

    const QByteArray utf8 = name.toUtf8();
    return obs_get_source_by_name(utf8.constData());
}

QString LivePreviewManager::sourceUuid(obs_source_t *source) const
{
    if (!source)
        return {};

    const char *uuid = obs_source_get_uuid(source);
    return uuid ? QString::fromUtf8(uuid) : QString{};
}

bool LivePreviewManager::isPreviewEnabled(const QString &uuid) const
{
    if (uuid.isEmpty())
        return false;

    const std::string key = uuid.toStdString();
    std::lock_guard<std::mutex> lock(enabledMutex_);
    return enabledUuids_.contains(key);
}

void LivePreviewManager::setPreviewEnabled(const QString &uuid, bool enabled)
{
    if (uuid.isEmpty())
        return;

    {
        std::lock_guard<std::mutex> lock(enabledMutex_);
        const std::string key = uuid.toStdString();
        if (enabled)
            enabledUuids_.insert(key);
        else
            enabledUuids_.erase(key);
    }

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

    // The Sources list uses persistent index widgets. Request a relayout after
    // changing the row's minimum height so the preview occupies its own line.
    sourceTree_->doItemsLayout();
    sourceTree_->viewport()->update();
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

    // Reserve a dedicated band underneath OBS's native source controls. The
    // preview is deliberately not inserted into OBS's QHBoxLayout, because
    // doing so would push the source name/eye/lock controls sideways.
    const int desiredRowHeight = originalRowHeight + previewHeight + kPreviewGap + kPreviewBottomPadding;
    layout->setContentsMargins(left, top, right,
                               bottom + previewHeight + kPreviewGap + kPreviewBottomPadding);
    rowWidget->setProperty(kDesiredRowHeight, desiredRowHeight);
    rowWidget->setMinimumHeight(std::max(rowWidget->property(kOriginalMinimumHeight).toInt(), desiredRowHeight));
    notifyRowSizeHintChanged(index);

    const int x = left + std::max(0, (rowWidget->width() - left - right - previewWidth) / 2);
    // Leave a small native-row-coloured strip below the preview so OBS's
    // following-row separator/border is painted beneath the preview rather
    // than through its bottom edge.
    const int y = std::max(top, rowWidget->height() - bottom - kPreviewBottomPadding - previewHeight);
    preview->setGeometry(x, y, previewWidth, previewHeight);
    preview->raise();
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
        if (sourceTree_) {
            sourceTree_->doItemsLayout();
            sourceTree_->viewport()->update();
        }
    }
}

void LivePreviewManager::refreshRows()
{
    if (!started_ || !mainWindow_)
        return;

    if (!sourceTree_)
        locateSourceTree();
    if (!sourceTree_ || !sourceTree_->model())
        return;

    refreshRowsUnder(QModelIndex{});
}

void LivePreviewManager::refreshRowsUnder(const QModelIndex &parent)
{
    if (!sourceTree_ || !sourceTree_->model())
        return;

    QAbstractItemModel *model = sourceTree_->model();
    const int rows = model->rowCount(parent);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model->index(row, 0, parent);
        QWidget *rowWidget = sourceTree_->indexWidget(index);

        if (rowWidget) {
            obs_source_t *source = sourceForIndex(index);
            if (!source) {
                removePreviewFromRow(index, rowWidget);
            } else {
                const uint32_t flags = obs_source_get_output_flags(source);
                const QString uuid = sourceUuid(source);
                const bool shouldShow = (flags & OBS_SOURCE_VIDEO) != 0 && isPreviewEnabled(uuid);

                if (shouldShow)
                    injectPreviewForRow(index, rowWidget, source);
                else
                    removePreviewFromRow(index, rowWidget);

                obs_source_release(source);
            }
        }

        // SourceTree can expose group contents as child model indexes. Walk
        // them as well so previews work identically inside expanded groups.
        if (model->hasChildren(index))
            refreshRowsUnder(index);
    }
}

void LivePreviewManager::clearInjectedPreviews()
{
    if (!sourceTree_ || !sourceTree_->model())
        return;

    clearInjectedPreviewsUnder(QModelIndex{});
}

void LivePreviewManager::clearInjectedPreviewsUnder(const QModelIndex &parent)
{
    if (!sourceTree_ || !sourceTree_->model())
        return;

    QAbstractItemModel *model = sourceTree_->model();
    const int rows = model->rowCount(parent);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model->index(row, 0, parent);
        if (QWidget *rowWidget = sourceTree_->indexWidget(index))
            removePreviewFromRow(index, rowWidget);

        if (model->hasChildren(index))
            clearInjectedPreviewsUnder(index);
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

    // OBS's source popup menu is currently created with the main OBS window as
    // its parent. Requiring both that parent and a Sources-row under the cursor
    // keeps us out of unrelated OBS menus.
    if (menu->parentWidget() != mainWindow_)
        return;

    if (!sourceTree_)
        locateSourceTree();

    const QModelIndex index = contextIndexUnderCursor();
    if (!index.isValid())
        return;

    obs_source_t *source = sourceForIndex(index);
    if (!source)
        return;

    const uint32_t flags = obs_source_get_output_flags(source);
    const QString uuid = sourceUuid(source);
    const QString sourceName = QString::fromUtf8(obs_source_get_name(source));

    if ((flags & OBS_SOURCE_VIDEO) == 0 || uuid.isEmpty()) {
        obs_source_release(source);
        return;
    }

    menu->setProperty(kMenuMarker, true);
    menu->addSeparator();
    QAction *action = menu->addAction(QStringLiteral("Live Preview in Sources List"));
    action->setCheckable(true);
    action->setChecked(isPreviewEnabled(uuid));
    action->setToolTip(QStringLiteral("Show a continuously live inline preview of %1 even when its scene-item eye is off. "
                                      "While enabled, the preview keeps the source active so nested scenes and sources continue updating when hidden.")
                               .arg(sourceName));

    connect(action, &QAction::toggled, this, [this, uuid](bool checked) { setPreviewEnabled(uuid, checked); });

    obs_source_release(source);
}

void LivePreviewManager::saveState(obs_data_t *saveData) const
{
    obs_data_array_t *array = obs_data_array_create();

    {
        std::lock_guard<std::mutex> lock(enabledMutex_);
        for (const std::string &uuid : enabledUuids_) {
            obs_data_t *entry = obs_data_create();
            obs_data_set_string(entry, kSavedUuidKey, uuid.c_str());
            obs_data_array_push_back(array, entry);
            obs_data_release(entry);
        }
    }

    obs_data_set_array(saveData, kSavedArrayKey, array);
    obs_data_array_release(array);
}

void LivePreviewManager::loadState(obs_data_t *saveData)
{
    std::unordered_set<std::string> loaded;
    obs_data_array_t *array = obs_data_get_array(saveData, kSavedArrayKey);

    if (array) {
        const size_t count = obs_data_array_count(array);
        for (size_t i = 0; i < count; ++i) {
            obs_data_t *entry = obs_data_array_item(array, i);
            if (!entry)
                continue;

            const char *uuid = obs_data_get_string(entry, kSavedUuidKey);
            if (uuid && *uuid)
                loaded.emplace(uuid);

            obs_data_release(entry);
        }
        obs_data_array_release(array);
    }

    {
        std::lock_guard<std::mutex> lock(enabledMutex_);
        enabledUuids_ = std::move(loaded);
    }

    scheduleRefresh(50);
}
