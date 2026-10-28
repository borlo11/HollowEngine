# Collaborator setup

This repository contains the custom Hollow Engine and the Ash Valley game. It is a Windows x64 C++20 project using MSVC, SDL3 (downloaded by CMake FetchContent), Direct3D 11, and CTest.

## Clone and fetch

```powershell
git clone https://github.com/borlo11/HollowEngine.git
Set-Location .\HollowEngine
git fetch --all --prune
git branch --show-current
```

The repository may require GitHub access. Git LFS is required for tracked large source/runtime assets; install and initialize it before checkout when the remote uses LFS:

```powershell
git lfs install
git lfs pull
```

Do not commit credentials, local presets, build trees, IDE state, or generated QA captures. Keep authored source assets, runtime assets, tests, and Docs evidence in the repository.

## Requirements

- Windows 10/11 x64 and a DirectX 11 feature-level 11.0-or-newer GPU for windowed/render tests.
- Visual Studio 2022 or 2026 with Desktop development with C++, MSVC x64, Windows SDK, and FXC.
- CMake 3.24+ (CMake 4.2+ for the VS 2026 preset).
- Internet access on first configure so CMake can download the pinned SDL3 source archive.

## Configure, build, and test

Use the preset matching the installed Visual Studio version. From the repository root:

```powershell
cmake --preset vs2022
cmake --build --preset vs2022-debug
ctest --preset vs2022-debug --output-on-failure
```

For Visual Studio 2026, use `vs2026` in the same commands:

```powershell
cmake --preset vs2026
cmake --build --preset vs2026-debug
ctest --preset vs2026-debug --output-on-failure
```

Release validation uses `vs2022-release` or `vs2026-release`. The generated tree is under `build/` and is intentionally ignored by Git. Rendering/runtime tests need an interactive Windows desktop session and a compatible GPU; CPU-only tests can run without those runtime conditions.

## Branch workflow

1. Start from the current shared branch and fetch before creating work.
2. Create a focused branch from the branch you intend to update:

   ```powershell
   git switch -c feature/<short-name>
   ```

3. Keep commits focused, preserve existing tests and Docs evidence, and run the relevant configure/build/test commands.
4. Review `git status` and `git diff` before requesting review.
5. Rebase or merge only according to the team's agreed integration policy; do not rewrite shared branch history.
6. Open a review/merge request against the agreed target branch. Publication and remote synchronization are deliberate team actions, not part of local setup.

The source tree is intentionally separate from the generated `build/` tree and local authoring caches. Do not modify gameplay, engine, or asset content as part of repository housekeeping.
