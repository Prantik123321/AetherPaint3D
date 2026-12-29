# Building

## Windows (release target)

Needs Visual Studio 2022 (C++ desktop workload), CMake 3.21+ and
[vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set.

    cmake --preset windows-release
    cmake --build --preset windows-release
    ctest --preset windows-release
    powershell -File scripts/package.ps1

The triplet in `packaging/triplets` links every library and the C runtime statically.
`package.ps1` fails if the EXE imports anything that is not a Windows component.

## Linux (development only)

With Debian packages `cmake qt6-base-dev libqt6opengl6-dev libassimp-dev libglm-dev libstb-dev`:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build && ./build/ap_tests

`-DAP_BUILD_APP=OFF` builds only the core and its tests, without Qt.

## Smoke test

    AetherPaint3D --smoke-test <output-folder> [--require-gl]

Imports, paints, saves, reopens, exports, renders and drives the panels, then writes
`smoke.log`. Without OpenGL 3.3 the viewport step is logged as SKIPPED;
`--require-gl` turns that into a failure. It uses Qt's test-mode data folder.
