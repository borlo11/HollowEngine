# Controllo PC per Hollow Engine 0.08

Controllo toolchain e hardware della macchina locale. La 0.08 mantiene la
configurazione Windows x64, MSVC, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC,
SDL3 3.4.18 e DirectX 11 della base approvata; aggiunge soltanto le librerie di sistema
`windowscodecs` e `ole32` del Windows SDK (decodifica WIC delle texture).

## Hardware e toolchain

| Voce | Risultato |
|---|---|
| Sistema | Windows 11 Pro x64, build 26200 |
| CPU | AMD Ryzen 7 9800X3D |
| GPU | NVIDIA GeForce GTX 1080 Ti |
| IDE/compiler | Visual Studio Community 2026, MSVC x64 |
| CMake | 4.4.4, `.tools/cmake-4.4.4-windows-x86_64/bin` |
| Windows SDK | 10.0.26100.0 |
| DirectX | D3D11/DXGI disponibili; feature level runtime 11.1 |
| Shader compiler | FXC dell'SDK 10.0.26100.0 |

## Verifica della base

La base 0.05 è stata archiviata prima delle modifiche in
`Milestones/HollowEngine-0.05-source.zip`. L'archivio è stato generato dal tree
Git del commit `b5e0a477332c3d4df0cd062337cf64020b125269`, escludendo build,
`.tools` e gli archivi ZIP delle milestone precedenti.

## Verifica reale della 0.06

- Configurazione CMake x64 con SDK 10.0.26100.0 riuscita.
- Build Debug e Release riuscite; FXC ha compilato gli shader senza warning/errori.
- `Hollow.RuntimeSmoke`: PASS in Debug e Release.
- `Hollow.RendererSmoke`: PASS in Debug e Release, con readback GPU reale per
  indexed/non-indexed, quad indicizzato, move, validazione mesh/item, mesh
  condivise, depth, clear, resize e cambio di ordine.
- `Hollow.CameraInputSmoke`: PASS in Debug e Release.
- Risultato CTest: 3/3 Debug e 3/3 Release.
- Cattura GPU Debug generata realmente in
  `build/vs2026/HollowEngine-0.06-debug.ppm`.
- `HollowGame.exe` avviato e chiuso con exit code 0 in Debug e Release.
- Verifica desktop interattiva reale in Debug e Release: piano + tre cubi, WASD,
  mouse, resize, Alt+Tab/focus regain ed Escape.
- Debug Layer Direct3D attivo nella build Debug; device NVIDIA GeForce GTX 1080 Ti,
  feature level 11.1. Non sono comparsi errori Direct3D durante le verifiche.

Il readback GPU campiona il render target prima di `Present` e non sostituisce il
compositore desktop. Le verifiche sono state eseguite nella sessione desktop locale.
La 0.06 non introduce sorting, batching, instancing, materiali, texture,
illuminazione, physics, editor, streaming, NPC, veicoli, multiplayer o inventario.

## Stato della verifica 0.08 su questo PC

Questo file registra solo verifiche eseguite davvero sul PC. Per la **0.08** la build MSVC,
la compilazione degli shader con FXC, `ctest` Debug/Release, l'avvio desktop con debug layer
Direct3D e il controllo interattivo **non sono stati eseguiti su questo PC**: la sessione che ha
sviluppato la 0.08 non disponeva di una shell Windows. Le verifiche effettivamente eseguite
(build MinGW-w64, test sotto Wine con rendering software, sanitizer su Linux) sono descritte
in [README.md](README.md#verifica-della-008) e non sostituiscono questi controlli.

Da eseguire sul PC per chiudere la verifica:

```powershell
cmake --preset vs2026 '-DCMAKE_SYSTEM_VERSION=10.0.26100.0'
cmake --build --preset vs2026-debug --parallel 4
cmake --build --preset vs2026-release --parallel 4
ctest --preset vs2026-debug
ctest --preset vs2026-release
& '.\build\vs2026\bin\Debug\HollowGame.exe'
```
