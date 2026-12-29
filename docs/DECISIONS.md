# Decisions
1. C++20, Qt 6 Widgets (dockable desktop UI); minimum 6.4, CI on 6.8.3.
2. Qt comes from the Qt installer; vcpkg manifest holds later libraries (faster than building Qt).
3. Qt Test, so no extra test dependency.
4. QPainter before Skia.
5. Skia, OpenCV, FFmpeg, SQLite are added only when a task needs them.
6. API keys go in Windows Credential Manager (Phase 4).
