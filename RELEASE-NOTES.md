# Live Source Preview 1.1.0

Feature release focused on scene-specific control and faster day-to-day use.

## Added

- Live Preview is now stored **per scene item**, rather than globally by source UUID.
- The same OBS source can therefore have Live Preview enabled in one scene and disabled in another.
- Added an optional **Quick Toggle** button directly in the Sources list beside the normal Visibility and Lock controls.
- Added a **Live Preview** submenu to the source right-click menu with:
  - **Enable Live Preview in This Scene**
  - **Show Quick Toggle Button**
- The Quick Toggle button shows the current per-scene-item preview state and toggles it with one click.
- Quick Toggle visuals follow OBS-style state cues: ON is bright, OFF is subdued, with the icon centred against the native row controls.
- Quick Toggle visibility is itself saved per scene item.

## Migration from 1.0.x

v1.0.x stored preview state globally by source UUID. On first load of v1.1.0, any enabled v1.0.x previews are migrated onto matching scene items in the scene that is active at that time. Other scenes start with Live Preview disabled, which matches the new scene-specific behaviour.

## Unchanged

- Hidden monitored sources remain active and live while their Live Preview is enabled.
- Nested Scene and Group sources remain supported.
- 160x90 inline preview dimensions and row sizing are unchanged.
- Installer backup and recovery behaviour is unchanged.

## Compatibility

- Windows x64
- Targeted and tested against OBS Studio 32.2.1
