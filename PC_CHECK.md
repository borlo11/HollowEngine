# Controllo PC per Hollow Engine 0.09

Controllo toolchain e hardware della macchina locale. La 0.09 mantiene la
configurazione Windows x64, MSVC, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC,
SDL3 3.4.18 e DirectX 11 della base approvata; dalla 0.08 usa le librerie di sistema
`windowscodecs` e `ole32` del Windows SDK (decodifica WIC delle texture) e la 0.09 non aggiunge
dipendenze (l'illuminazione è codice dell'engine e HLSL compilato da FXC).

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

## Verifica reale della 0.08 e della 0.09 su questo PC

Eseguita il **18 ottobre 2026** su questo PC con la toolchain della tabella sopra (MSVC 19.51.36260.0
di Visual Studio 2026, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC dello stesso SDK), in un **clone
separato** del repository, in modo che il working tree principale non venisse toccato. I comandi sono
quelli del README: `cmake --preset vs2026 '-DCMAKE_SYSTEM_VERSION=10.0.26100.0'`, build e `ctest` dei
preset `vs2026-debug` e `vs2026-release`. Ogni commit è stato portato nel clone ed è stato verificato da
solo, dal suo albero di sorgenti:

| Commit | Build Debug e Release | `ctest` Debug / Release | `HollowGame.exe` Debug e Release |
|---|---|---|---|
| 0.08, *real texture and asset loading* | senza errori né warning, shader compilati da FXC | 8/8 e 8/8 | exit code 0 |
| 0.09, *lighting and material pipeline* | senza errori né warning, shader compilati da FXC | 10/10 e 10/10 | exit code 0 |

L'avvio del gioco è stato fatto su desktop per alcuni secondi per configurazione, senza inviare alcun
input: la finestra (1280 x 720 di area client, VSync attivo, ~240 aggiornamenti al secondo sul
monitor di questo PC) è stata catturata con `PrintWindow`, poi chiusa con una normale richiesta di
chiusura (non con Escape), e il processo è terminato da solo con exit code 0. Il log del motore mostra
"Direct3D 11 hardware device: NVIDIA GeForce GTX 1080 Ti; feature level 11.1" con **debug layer
attivo** in Debug e disattivato in Release, nessuna riga `[ERROR]` e, per la 0.09, il messaggio della
pipeline con illuminazione per pixel. Mentre il gioco girava un ascoltatore di `OutputDebugString`
(il canale su cui scrive il debug layer Direct3D) non ha ricevuto nessuna riga dal processo; l'ascoltatore
è stato verificato con una stringa di controllo scritta dallo script stesso.

![Finestra di HollowGame 0.09 sul desktop di questo PC (PrintWindow, GTX 1080 Ti)](Docs/HollowEngine-0.09-pc.png)

La cattura è la **finestra reale** sul desktop del PC, non un readback GPU dei test: piano a lastre e
tre casse di legno con texture caricate da PNG, facce rivolte al sole più chiare e facce opposte
scure. La stessa prova sulla 0.08 mostra le stesse casse senza ombreggiatura.

**Difetto trovato da questa verifica.** Il commit 0.09 come era stato scritto in origine passava la
build ma non i test: `Hollow.ImageLoaderTests` e `Hollow.TextureRenderTests` fallivano (2 eseguibili
di test su 9, in Debug e in Release, ciascuno con un test fallito) perché il WIC di Windows decodifica senza errore un PNG troncato, mentre la
verifica precedente sotto Wine non lo rivelava (il decoder PNG di Wine, basato su libpng, lo rifiuta).
Il difetto era del caricatore, non dei test: ora `ImageContainer` verifica il contenitore prima della
decodifica (vedi [README.md](README.md#asset-e-texture-008)), e i commit 0.08 e 0.09 sono stati
riscritti localmente (mai pubblicati) perché la correzione stia nella 0.08, dove nasce il
caricamento delle texture. I risultati della tabella sono quelli dei commit corretti.

**Non verificato su questo PC** (non va considerato eseguito):

- il controllo interattivo: WASD, mouse relativo, ridimensionamento, perdita e ripresa del focus ed
  Escape non sono stati provati, perché nessun input è stato inviato alla finestra;
- la reazione del debug layer a un errore reale: l'assenza di messaggi sopra è un'osservazione, non
  una dimostrazione che il canale li avrebbe mostrati, perché non è stato provocato un messaggio vero;
- il preset VS 2022 e altre macchine o GPU.

Le prove eseguite fuori da questo PC (MinGW-w64 e Wine nel container, controllo per mutazione,
sanitizer su Linux) sono descritte in [README.md](README.md#verifica-della-009) e non sostituiscono
quelle sopra.
