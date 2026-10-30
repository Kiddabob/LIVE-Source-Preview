# Changelog

## 1.3.0 - 2026-10-30

- Added support for inline previews and quick toggles in Scene Sources Dock's additional source lists.
- Stopped clearing a freshly created native preview when an OBS scene transition completes.
- Coalesced refresh requests and batched layout updates to reduce repeated work when several previews load.
- Kept preview settings per scene item and retained hidden-source monitoring.
- Updated the Windows build dependencies to OBS Studio 32.2.2 and its Qt 6.11.1 SDK.

## 1.1.0 - 2026-08-08

- Changed Live Preview persistence from global source UUIDs to OBS scene-item private settings, allowing the same source to have different preview states in different scenes.
- Added an optional one-click Live Preview quick-toggle button beside the native Visibility and Lock controls.
- Refined the unreleased quick-toggle UI so ON is bright, OFF is subdued, and the custom icon is centred to match the native OBS control geometry across themes/DPI settings.
- Added a Live Preview right-click submenu with separate per-scene-item options for enabling the preview and showing the quick button.
- Added one-time migration of v1.0.x UUID-based enabled previews onto matching items in the scene active when v1.1.0 first loads.
- Retained hidden-source activation, nested Scene/Group support, 160x90 previews, per-row sizing and installer backup/recovery behaviour.

## 1.0.1 - 2026-08-08

- Added 6 px of bottom clearance below inline previews.
- Fixed the following Sources-list row separator/border appearing behind the preview's lower edge.
- No intentional changes to live rendering, hidden-source activation, persistence, installer backup or recovery behaviour.

## 1.0.0 - 2026-08-08

- First public release.
- Promoted the tested 0.1.6 implementation to stable version 1.0.0.
- Updated public branding, repository metadata, licensing and release documentation.
- No intentional functional change from the final 0.1.6 behaviour.

## 0.1.6 - 2026-08-08

- Fixed Sources-list row overlap when an inline preview is enabled.
- Added a sizing delegate that preserves OBS's native item delegate behaviour while increasing only the preview-enabled row's `sizeHint`.
- Explicitly disables `uniformItemSizes` while the plugin is active so one tall preview row does not affect normal rows.
- Restores OBS's original delegate and uniform-sizing setting when the plugin unloads.
- Keeps the v0.1.5 hidden/nested-scene activation fix: monitored sources remain active and live even with their scene-item eye off.

## 0.1.5 - 2026-08-08

- Changed live-preview lifetime handling from an auxiliary showing reference to an active reference so nested Scene/Group sources and their children keep updating while hidden.
- Retained the vertically stacked layout with the native OBS source controls above the preview.

## 0.1.4 - 2026-08-08

- Moved the preview onto its own visual band below the normal source controls instead of pushing the source name/eye/lock controls sideways.
- Kept preview rendering independent from the scene-item eye state.

## 0.1.2 - 2026-08-08

- Fixed Qt 6 build failure by adding `Q_OBJECT` to `LivePreviewWidget`.
- Fixed Windows `min`/`max` macro collisions by defining `NOMINMAX` before including `Windows.h`.
- Improved temporary OBS template cleanup with retry handling for transient Dropbox/OneDrive/Git file locks.
- Added an explicit Windows SDK 10.0.22621.0 prerequisite check before starting the build.

## 0.1.1 - 2026-08-08

- Installer now creates a timestamped full backup of the OBS program directory before installing or updating the plugin.
- Adds a recovery mode to the same installer: **Restore the most recent OBS backup**.
- Stores a recovery copy of the installer in ProgramData and adds a Start Menu **Restore OBS Backup** shortcut, so recovery remains available even if OBS cannot launch.
- Automatic rollback restores only the OBS program directory, deliberately leaving current scene collections and profiles untouched.
- Also saves a separate safety copy of the current user's scene collections, profiles and `global.ini` inside the backup folder for manual emergency recovery.
- Installation is aborted if the OBS program backup cannot be completed.
- Backup and restore require OBS to be fully closed.

## 0.1.0 - 2026-08-08

- Initial Windows x64 implementation targeting OBS Studio 32.2.1.
- Adds `Live Preview in Sources List` to video-source right-click menus.
- Adds 160×90 inline live source rendering to enabled rows.
- Preview is independent of scene-item visibility.
- Does not force hidden sources into the OBS `showing` state.
- Saves enabled previews by source UUID with the scene collection.
