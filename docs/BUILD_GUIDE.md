# Build and installation

## Install an archive

Download the appropriate archive from the project's GitHub Releases when available. Extract the whole archive. Run DrumDrive.exe on Windows or DrumDrive on macOS/Linux. Keep assets and docs in the extracted directory. Linux requires the system ALSA client and a working graphical session. Install Zenity if native file dialogs are unavailable in your desktop session.

Builds may be unsigned. Check the release provenance before running anything. If a managed computer blocks unsigned apps, use a trusted build from source or contact the administrator. On macOS, see [Apple's guidance for opening trusted unsigned apps](https://support.apple.com/guide/mac-help/open-a-mac-app-from-an-unidentified-developer-mh40616/mac). Do not disable operating-system security protections globally.

## Build from source

Install CMake 3.24 or later and a C++20 toolchain. Windows can use LLVM-MinGW with Ninja. macOS can use Apple Clang. On Ubuntu install build-essential, cmake, ninja-build, libasound2-dev, libx11-dev, libxext-dev, libxrandr-dev, libxcursor-dev, libxi-dev, libxfixes-dev, libxss-dev, libxkbcommon-dev and libgl-dev.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cpack --config build/CPackConfig.cmake -C Release
```

Dependency source downloads occur at configure time. For offline builds, prefetch source archives and set FETCHCONTENT_SOURCE_DIR_SDL, FETCHCONTENT_SOURCE_DIR_IMGUI FETCHCONTENT_SOURCE_DIR_RTMIDI, FETCHCONTENT_SOURCE_DIR_YMFM, FETCHCONTENT_SOURCE_DIR_TSF and FETCHCONTENT_SOURCE_DIR_MINIZ to the extracted directories. Add -DDRUMDRIVE_DESKTOP=OFF to build and test the core without desktop dependencies.
