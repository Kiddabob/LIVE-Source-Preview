#pragma once

#include <QVariant>
#include <obs.h>
#include <memory>
#include <vector>

// Version 1 public Qt contract for source lists. Each model row provides a
// value-only descriptor, never a private OBS Qt class or a borrowed pointer.
namespace scene_sources_bridge {
constexpr int itemRole = Qt::UserRole + 1;
constexpr const char *viewVersionProperty = "sceneSourcesDockVersion";
constexpr const char *menuIndexProperty = "sceneSourcesContextIndex";

// Returns an owned item reference. Validate the entire path so removed or
// regrouped rows cannot act on a different scene item with the same numeric ID.
inline obs_sceneitem_t *resolve(const QVariantMap &descriptor)
{
    using SourceRef = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;
    using ItemRef = std::unique_ptr<obs_sceneitem_t, decltype(&obs_sceneitem_release)>;
    const auto rootUuid = descriptor.value("root_uuid").toString().toUtf8();
    const auto path = descriptor.value("path").toList();
    if (rootUuid.isEmpty() || path.isEmpty() || path.size() > 32)
        return nullptr;
    SourceRef root(obs_get_source_by_uuid(rootUuid.constData()), obs_source_release);
    auto *scene = root ? obs_scene_from_source(root.get()) : nullptr;
    if (!scene || obs_source_removed(root.get()))
        return nullptr;
    std::vector<ItemRef> retained;
    for (qsizetype i = 0; i < path.size(); ++i) {
        const auto address = path[i].toMap();
        if (!scene || QString::fromUtf8(obs_source_get_uuid(obs_scene_get_source(scene))) != address.value("owner_uuid").toString())
            return nullptr;
        struct Find { obs_scene_t *owner; const QVariantMap *address; obs_sceneitem_t *item = nullptr; } find{scene, &address};
        obs_scene_enum_items(scene, [](obs_scene_t *, obs_sceneitem_t *candidate, void *data) {
            auto &search = *static_cast<Find *>(data);
            auto *source = obs_sceneitem_get_source(candidate);
            if (obs_sceneitem_get_id(candidate) != search.address->value("item_id").toLongLong() ||
                obs_sceneitem_get_scene(candidate) != search.owner || !source || obs_source_removed(source) ||
                QString::fromUtf8(obs_source_get_uuid(source)) != search.address->value("source_uuid").toString()) return true;
            obs_sceneitem_addref(candidate); // Retain while the scene enumeration lock is held.
            search.item = candidate;
            return false;
        }, &find);
        auto *item = find.item;
        auto *source = item ? obs_sceneitem_get_source(item) : nullptr;
        if (!item) return nullptr;
        if (i == path.size() - 1)
            return item;
        retained.emplace_back(item, obs_sceneitem_release);
        scene = obs_sceneitem_is_group(item) ? obs_sceneitem_group_get_scene(item) : obs_scene_from_source(source);
    }
    return nullptr;
}
} // namespace scene_sources_bridge
