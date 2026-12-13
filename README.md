# Freedom DJ

Professional open-source DJ software for Windows (GPL-3.0). Inspired by the workflow of classic DJ suites; original code, name and identity.

## Requirements
- Windows 10/11 x64
- Visual Studio 2022 Build Tools (C++ workload), CMake ≥ 3.25, Git
- [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set

## Build
```powershell
cmake --preset win-x64
cmake --build --preset release
.\build\tools\audiotest\Release\fdj_audiotest.exe
```

## Status
Phase 0 – scaffolding + audio output smoke test. See `docs/PLAN.md`.
