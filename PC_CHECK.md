# Controllo PC per Hollow Engine 0.11

Controllo toolchain e hardware della macchina locale. La 0.11 mantiene la
configurazione Windows x64, MSVC, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC,
SDL3 3.4.18 e DirectX 11 della base approvata; dalla 0.08 usa le librerie di sistema
`windowscodecs` e `ole32` del Windows SDK (decodifica WIC delle texture). La 0.09, la 0.10 e la 0.11 non
aggiungono dipendenze: l'illuminazione è codice dell'engine e HLSL compilato da FXC, e l'importatore
OBJ/MTL e la scena a entità sono codice scritto per il progetto (nessuna libreria di terze parti).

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

## Verifica reale della 0.10 su questo PC

Eseguita il **19 ottobre 2026** (tra le 14:08 e le 14:12) con la toolchain della tabella sopra (MSVC
19.51.36260.0 di Visual Studio 2026, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC dello stesso SDK), nel
**clone separato** del repository, in modo che il working tree principale non venisse toccato, e con una
**build da zero**: la cartella `build/vs2026` è stata cancellata e poi sono stati eseguiti i comandi del
README (`cmake --preset vs2026 '-DCMAKE_SYSTEM_VERSION=10.0.26100.0'`, build e `ctest` dei preset
`vs2026-debug` e `vs2026-release`). Il commit portato nel clone è il commit di lavoro `dbea34f` (albero
`bcfd0483ee57a472bc463d7f6f3e3ca7b5a29603`); dopo la verifica sono cambiati soltanto `README.md`,
`PC_CHECK.md` e le catture in `Docs/`, non il codice.

| Passo | Risultato |
|---|---|
| Configurazione | riuscita (38,5 s), FXC dell'SDK 10.0.26100.0 trovato |
| Build Debug | riuscita (39,3 s), nessuna riga di warning o errore nel log |
| Build Release | riuscita (30,9 s), nessuna riga di warning o errore nel log |
| `ctest` Debug | 12/12 (8,5 s) |
| `ctest` Release | 12/12 (3,1 s) |
| `HollowGame.exe` Debug e Release | avviato su desktop, exit code 0 |

I dodici test sono i dieci della 0.09 più `Hollow.MeshTests` (CPU) e `Hollow.ModelRenderTests` (lettura
dei pixel dalla GPU reale, GTX 1080 Ti). Gli shader sono stati compilati da FXC senza messaggi.

L'avvio del gioco è stato fatto su desktop per circa 7 secondi per configurazione, senza inviare alcun
input: la finestra (titolo "Hollow Engine 0.10", 1280 x 720 di area client, VSync attivo, circa 240
aggiornamenti al secondo) è stata catturata con `PrintWindow` (1296 x 759 con i bordi), poi chiusa con una
normale richiesta di chiusura (non con Escape), e il processo è terminato da solo con exit code 0. Il log
del motore mostra "Direct3D 11 hardware device: NVIDIA GeForce GTX 1080 Ti; feature level 11.1" con
**debug layer attivo** in Debug e disattivato in Release, il caricamento delle tre texture e `Model
loaded: Models/hollow_obelisk.obj (4 parts, 88 vertices, 42 triangles, 2 materials).`, nessuna riga
`[WARN]` o `[ERROR]`. Un ascoltatore di `OutputDebugString` (il canale su cui scrive il debug layer
Direct3D), verificato con una stringa di controllo scritta dallo script stesso, non ha ricevuto nessuna
riga dal processo. Nella regione dell'obelisco la cattura Debug e quella Release differiscono di 1 pixel
su 73.600.

![Finestra di HollowGame 0.10 sul desktop di questo PC (PrintWindow, GTX 1080 Ti)](Docs/HollowEngine-0.10-pc.png)

La cattura è la **finestra reale** sul desktop del PC, non un readback GPU dei test: il piano a lastre,
due casse di legno (quella a sinistra gira) e l'obelisco importato da OBJ con basamento, gradino, fusto
rastremato a corsi sfalsati e punta dorata; le facce rivolte al sole sono più chiare di quelle opposte
e la muratura non è specchiata.

**Difetto trovato da questa verifica (era del test, non del motore).** La prima esecuzione sul commit
`73dc8e5` ha compilato e superato 11 test su 12, ma `Hollow.ModelRenderTests` falliva (1 test su 19,
in Debug e in Release): `Quad_ObjWithTextureRendersLikeTheHandBuiltQuad` confronta pixel per pixel il quad
importato da OBJ con quello costruito a mano e trovava **50 pixel diversi** (sotto Wine erano 0). Una
traccia diagnostica temporanea, applicata solo al clone di verifica e poi rimossa, ha mostrato che sono
tutti nella riga y = 412, da x = 550 a x = 599: il quad importato dava (255, 255, 0, 128), quello a mano
(255, 255, 0, 255). In quella riga il centro del pixel cade esattamente sul bordo fra due texel
(v = 56/64, il bordo superiore della zona con alpha 128 della texture di prova) e con il campionamento a
punto la GPU può scegliere l'uno o l'altro a seconda dell'ultimo bit della coordinata interpolata, che
dipende dalla triangolazione: il ventaglio dell'importatore parte dall'angolo in basso a sinistra, il quad
a mano da quello in alto a sinistra. Un rasterizzatore software si era trovato d'accordo per caso. Il test
ora esclude soltanto i pixel con lookup ambiguo (4 righe e 16 colonne, 6336 pixel su 120000, calcolati
dalla geometria e verificati con un'asserzione) e confronta tutto il resto, compresi i pixel fuori dal
quad, esattamente. Il commit `dbea34f` è quello con il test corretto, e i risultati della tabella sono i
suoi.

**Non verificato su questo PC** (non va considerato eseguito):

- il controllo interattivo: WASD, mouse relativo, ridimensionamento, perdita e ripresa del focus ed
  Escape non sono stati provati, perché nessun input è stato inviato alla finestra;
- la reazione del debug layer a un errore reale: l'assenza di messaggi sopra è un'osservazione, non
  una dimostrazione che il canale li avrebbe mostrati, perché non è stato provocato un messaggio vero;
- il preset VS 2022 e altre macchine o GPU: il comportamento del campionamento sui bordi dei texel di
  GPU AMD o Intel non è stato osservato (per questo il test esclude quei pixel invece di fidarsi
  dell'accordo trovato qui);
- una nuova build dei file di documentazione dell'ultimo commit: non contengono codice.

Il repository principale su questo PC non è stato toccato: resta sul ramo `main`, al commit 0.07, e non
contiene i commit della 0.08–0.10. Questi esistono per ora nel clone di verifica (rami `verify-*`) e nel
container, dove vive il ramo di lavoro `hollow-0.08-0.12`; nulla è stato inviato al repository remoto.

Le prove eseguite fuori da questo PC (MinGW-w64 e Wine nel container, controllo per mutazione,
sanitizer su Linux) sono descritte in [README.md](README.md#verifica-della-010) e non sostituiscono
quelle sopra.

## Verifica reale della 0.11 su questo PC

Eseguita il **19 ottobre 2026** (tra le 15:09 e le 15:21) con la toolchain della tabella sopra (MSVC
19.51.36260.0 di Visual Studio 2026, CMake 4.4.4, Windows SDK 10.0.26100.0, FXC dello stesso SDK), nel
**clone separato** del repository (`HollowEngine-verify`, in modo che il working tree principale non
venisse toccato) e con una **build da zero**: `build/vs2026` cancellata e poi, con il preset `vs2026`, i
comandi del README (configurazione, build e `ctest` Debug e Release). Il commit portato nel clone è il
commit di lavoro `8db8f4c` (albero `de89ff7e9d83f12a1b2d4f2eb5e4df0035cd23ac`); dopo la verifica sono
cambiati soltanto `README.md`, `PC_CHECK.md`, `Tools/interact-game.ps1` (lo script del controllo
interattivo, eseguito dal working tree) e `Docs/HollowEngine-0.11-pc.png`, non il codice.

| Passo | Risultato |
|---|---|
| Configurazione | riuscita (47,9 s), FXC dell'SDK 10.0.26100.0 trovato |
| Build Debug | riuscita (136,4 s), nessuna riga di warning o errore nel log |
| Build Release | riuscita (57,7 s), nessuna riga di warning o errore nel log |
| `ctest` Debug | 14/14 (11,1 s) |
| `ctest` Release | 14/14 (3,9 s) |
| `HollowGame.exe` Debug e Release | avviato su desktop, exit code 0 |
| Controllo interattivo, Debug e Release | 29 controlli su 29 in ciascuna configurazione |

I quattordici test sono i dodici della 0.10 più `Hollow.SceneTests` (CPU) e `Hollow.SceneRenderTests`
(lettura dei pixel dalla GPU reale, GTX 1080 Ti); `Hollow.RuntimeSmoke` prova anche il nuovo contratto
per frame di `Application`. Le durate di build sono più lunghe di quelle della 0.10 perché la macchina
stava compilando anche altro in parallelo.

**Avvio su desktop.** Circa 7 secondi per configurazione, con lo stesso script della 0.10 (nessun input):
finestra "Hollow Engine 0.11", 1280 x 720 di area client, VSync attivo, circa 240 aggiornamenti al
secondo, catturata con `PrintWindow` e chiusa con una normale richiesta di chiusura; exit code 0. Il log
mostra "Direct3D 11 hardware device: NVIDIA GeForce GTX 1080 Ti; feature level 11.1" con **debug layer
attivo** in Debug e disattivato in Release, il caricamento delle tre texture e `Model loaded:
Models/hollow_obelisk.obj (4 parts, 88 vertices, 42 triangles, 2 materials).`, nessuna riga `[WARN]` o
`[ERROR]`; l'ascoltatore di `OutputDebugString` (verificato con una stringa di controllo) non ha ricevuto
nessuna riga dal processo. La scena costruita con le entità appare identica a quella della 0.10.

![Finestra di HollowGame 0.11 sul desktop di questo PC (PrintWindow, GTX 1080 Ti)](Docs/HollowEngine-0.11-pc.png)

**Controllo interattivo (nuovo: è la prima volta che viene eseguito).** `Tools/interact-game.ps1`
avvia il gioco, invia tastiera e mouse veri con `SendInput` (codici di scansione) controllando prima di
ogni invio che la finestra del gioco sia quella in primo piano, cattura la finestra dopo ogni azione e
misura la frazione di pixel cambiati. Tutti i 29 controlli passano in entrambe le configurazioni:
W/S, D/A e Space/Ctrl muovono la camera e il tasto opposto la riporta dov'era; il mouse la gira e il
pitch si ferma al limite; il ridimensionamento (900x620, 1500x900, ritorno a 1296x759) mantiene il
rendering; minimizzare e ripristinare lascia il gioco vivo e visibile; la perdita del focus con W
premuto ferma la camera, il ritorno del focus non la fa muovere né saltare e la tastiera riprende a
funzionare; Escape chiude il gioco da solo con exit code 0. I numeri completi sono nel [README](README.md#verifica-della-011).

**Non verificato su questo PC** (non va considerato eseguito):

- la reazione del debug layer a un errore reale: l'assenza di messaggi sopra è un'osservazione, non
  una dimostrazione che il canale li avrebbe mostrati, perché non è stato provocato un messaggio vero;
- il preset VS 2022 e altre macchine o GPU;
- ASan/UBSan: nessun sanitizer è stato eseguito in questa sessione;
- una nuova build dei file di documentazione e dello script dell'ultimo commit: non fanno parte del
  codice compilato.

Il controllo per mutazione di `Scene` e `Transform` (59 difetti iniettati, tutti rilevati) è descritto nel
[README](README.md#verifica-della-011). Il repository principale su questo PC è sul ramo di lavoro
`hollow-0.08-0.12`; nulla è stato inviato al repository remoto.
