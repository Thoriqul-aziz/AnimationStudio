# AI Animation Studio (temporary name), 0.1.0, Phase 0
Windows (VS 2022 + Qt 6.8.3 msvc2022_64 with the Qt Multimedia module; set CMAKE_PREFIX_PATH to the Qt folder):

    cmake --preset windows-msvc
    cmake --build --preset windows
    ctest --preset windows
    windeployqt build\windows\Release\AIAnimationStudio.exe

Linux (development check only): same with preset `linux`.
Speech-sound lip-sync optionally uses Rhubarb Lip Sync (MIT), installed separately.
MP4 export needs a separately installed FFmpeg (an LGPL build is fine on Windows).

Installer (needs NSIS; also built by the GitHub workflow):

    cpack --config build/windows/CPackConfig.cmake -C Release -B build/packages

Put your master prompt in docs/MASTER_SPEC.md. No project license chosen yet.
