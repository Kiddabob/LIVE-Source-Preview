# Live Source Preview 1.3.0

- Use inline previews and quick toggles in the separate Scene Sources Dock plugin as well as the main OBS Sources list.
- Previews no longer disappear and reload when a scene transition completes. Existing previews in other open scene docks remain in place.
- New rows are refreshed promptly, and repeated refresh and layout work is grouped when several previews load.
- Preview and quick-toggle settings remain specific to each scene item. Hidden monitored sources can still produce live frames.

Windows x64. Tested with OBS Studio 32.2.2 and 33.0.1. Scene Sources Dock 0.2.2 is optional and installed separately.

Close OBS before updating. The installer creates an OBS program-folder backup before installing; see `BACKUP-RECOVERY.txt` for recovery details. For a manual installation, copy `obs-plugins/64bit/live-source-preview.dll` from the ZIP to the matching folder in the OBS installation.
