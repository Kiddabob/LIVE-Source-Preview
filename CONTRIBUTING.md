# Contributing

Bug reports and focused pull requests are welcome.

Before submitting a change:

1. Build against the pinned OBS Studio 32.2.1 dependency set using `BUILD-WINDOWS.cmd`.
2. Test OBS startup and shutdown.
3. Test enabling/disabling Live Preview on a normal video source.
4. Test toggling the scene-item eye while the preview remains enabled.
5. If touching source activation logic, also test a nested Scene or Group source.
6. If touching Sources-list layout code, test a mix of preview-enabled and normal rows.

Please keep changes narrowly scoped and describe the OBS/Windows versions used for testing.
