# Hollow Engine & Ash Valley

**Ash Valley** è un prototipo giocabile ambientato in una cittadina contemporanea della West
Virginia, realizzato con **Hollow Engine**, C++20, SDL3 e Direct3D 11.

Versioni correnti: **Ash Valley 1.02-dev / Hollow Engine 1.01**. La verifica tecnica del
23 ottobre 2026 supera **49/49 suite Debug e Release**, con avvii reali, profilazione GPU
corretta e cinque OBJ ripuliti. Il ciclo candidato 1.04 **non promuove le versioni**.
[Report e misure](Docs/GPU_VISUAL_QA_1.04/REPORT.md),
[confronti GPU 1080p](Docs/GPU_VISUAL_QA_1.04/comparisons/index.html). [Versione](VERSIONE.md),
[stato reale](STATO_PROGETTO.md), [changelog](CHANGELOG.md), [milestone 1.02](Docs/VISUAL_MILESTONE_1.02.md).

## Avvio e controlli

Aprire `Gioca-Ash-Valley.cmd` nella cartella superiore, oppure
`build/vs2026/bin/Release/AshValley.exe`. WASD/mouse per muoversi e guardare, Space per saltare,
E per interagire, F5/F9 per salvare/caricare, F6 per luce diurna/golden hour, F7 per qualità.
Il [manuale](ASH_VALLEY_1.0_MANUAL.md) descrive progressione e salvataggi versione 1.
`HollowGame.exe` conserva la demo tecnica separata.

## Ambiente e rendering già disponibili

L'area giocabile resta **120×156 metri**, con 27 edifici del piano urbano, cinque strade,
Riverbend/Cedar Lane e tre ponti complessivi. Terreno a patch, rive e boschi distanti estendono
il paesaggio visivo senza ampliare la fisica. Le case e le attività hanno profili architettonici,
portici, finestre profonde e dettagli modulari; gli interni restano da arredare.

Il renderer include normal mapping, alpha-cutout a due facce con ombre, luce emisferica,
cielo/foschia, acqua animata con riflesso del cielo approssimato, frustum culling e instancing.
Gli alberi hanno cinque specie e tre LOD. Low/Medium/High configurano distanze, densità e ombre;
FXAA è attivo nel gioco. **La golden hour già approvata rimane invariata nel ciclo 1.02.**

I materiali usano albedo sRGB e normal map lineari; non è un PBR completo. API estesa compatibile:

```cpp
renderer.CreateMaterial(baseColor, albedo, sampling, specular, normalMap, 0.5f, surfaceSettings);
```

`SurfaceSettings` configura cutout, due facce, velocità UV e riflesso del cielo per l'acqua.
Layout CPU/HLSL correnti: `MaterialConstants` b1 **64 byte**, `FrameConstants` b2 **416 byte**,
post-process b0 **32 byte**. I percorsi opt-in conservano i materiali preesistenti.
Sorgenti Blender, modelli reali e generatori originali: [Assets/README.md](Assets/README.md).

## Intervento 1.02 integrato

Cinque corpi laterali delle case con clapboard e tre coperture, otto segnali, cinque recinzioni,
sei riparazioni stradali e sette piazzole in ghiaia articolano gli spazi esistenti. Tre vetrine
originali e 35 ciuffi d'erba ai piedi delle recinzioni completano il passaggio. La mappa su Main
Street deriva dal piano reale: E dal fronte entro 2,8 m fornisce indicazioni per 12 secondi.
I volumi laterali sono chiusi e collidono; le 27 sedi e i percorsi originali restano quelli del piano.

I nuovi sistemi sono `NeighborhoodGeometry`, `StreetDetailGeometry`, `TownDetailPlan` e
`TownDetailScenery`. Tre suite CPU, cinque casi ciascuna, portano a **46 suite registrate**.
Passano nelle due configurazioni, insieme a una nuova regressione delle tavole e al caso runtime
per la mappa. Golden hour, terreno e chiome/LOD approvati restano invariati.

## Verifica e prestazioni

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
**Build Debug/Release senza warning; 46/46 suite CTest in entrambe**, **60,42 / 13,39 s**.
Ash Valley Debug/Release e HollowGame Release completano 120 frame ciascuno, codice 0.
Tredici catture GPU 1080p sono state ispezionate e corrette. L'audit Debug registra zero
warning/errori D3D11 in 14 controlli con layer disponibile; il benchmark Release ha layer indisponibile.

Benchmark finale a 1920×1080 High su GTX 1080 Ti / Ryzen 7 9800X3D, media CPU/GPU in ms:
Main Street **1,659 / 1,578**, sopraelevata **1,696 / 1,653**, fiume **1,534 / 1,436**.
Rispetto alla baseline, massimo aumento medio High **+0,273 CPU / +0,237 GPU ms** nella vista elevata;
il p95 GPU di quella vista cresce di 0,934 ms. Le nove combinazioni vista/qualità misurate restano
sotto 16,67 ms al p95, senza garantire l'intero mondo. Dettagli, contatori e limiti:
[report finale](Docs/VISUAL_MILESTONE_1.02.md).

Prove conservate in [Docs/VisualMilestone1.02/](Docs/VisualMilestone1.02/), incluse
[Main Street](Docs/VisualMilestone1.02/main-street-golden.png),
[case](Docs/VisualMilestone1.02/residential-side-wing-golden.png),
[fiume](Docs/VisualMilestone1.02/river-road-golden.png), [mappa](Docs/VisualMilestone1.02/town-map-golden.png).
Le catture e i risultati 36/43 suite restano registri precedenti, non prove della 1.02.

Mancano ancora interni arredati, NPC, traffico, HUD interno, audio e puzzle narrativi. Il terreno
fisico resta a box. Gli interventi della 1.02 e il confronto finale sono distinti dalle
funzionalità pianificate nel [milestone 1.02](Docs/VISUAL_MILESTONE_1.02.md).

## Documentazione storica

Le note seguenti descrivono revisioni precedenti; marker di versione, layout e funzioni mancanti
vanno letti nel loro contesto storico. Il riepilogo sopra e `STATO_PROGETTO.md` prevalgono.

## Registro storico: primo passaggio visivo del 22 ottobre 2026

Il successivo passaggio visivo segue la West Virginia contemporanea: terreno, bosco con foglie,
materiali originali, edifici rurali, cielo e nebbia. Un pannello creato in Blender è importato nel
runtime. Vedi [direzione artistica e limiti attuali](ART_DIRECTION.md). Le note del primo prototipo
qui sotto descrivono la base funzionale, prima di questo passaggio di ambiente.

**Verifica di quel passaggio: 32/32 suite passate sia in Debug sia in Release, build senza warning.**
I test del runtime controllano anche gli ingressi degli edifici, i salvataggi nel ruscello e la
presenza delle mesh Blender nella lista realmente disegnata.

![Ambiente aggiornato nel renderer D3D11](Docs/AshValley-west-virginia-outpost.png)

### Registro storico: prima base giocabile

**Ash Valley è un prototipo giocabile con geometrie provvisorie**, con runtime distinto dalla demo
`HollowGame`. Ora si può percorrere la valle in prima persona, camminare con collisioni, saltare,
completare in ordine cinque interazioni e salvare/caricare davvero con F5/F9. Le cinque località
sono rappresentazioni schematiche: edifici, segnalatori e progressione non costituiscono ancora
ambienti finiti o puzzle narrativi. Audio, interfaccia inventario, dialoghi e contenuti definitivi
restano da sviluppare.

Il marker storico `1.00` del motore è conservato: non certifica il completamento della v1 del gioco
né di ogni milestone elencata nel vecchio changelog. Per lo stato reale fanno riferimento
[STATO_PROGETTO.md](STATO_PROGETTO.md) e il [manuale aggiornato](ASH_VALLEY_1.0_MANUAL.md).

Avvio rapido: `build/vs2026/bin/Release/AshValley.exe`, oppure `Gioca-Ash-Valley.cmd` nella cartella
superiore. WASD muove, mouse orienta, Space salta, E interagisce con i segnalatori color ambra;
la barra del titolo mostra tappa, distanza, progressione e risultato di salvataggio/caricamento.

Verifica finale di questo incremento: compilazioni Debug e Release riuscite senza warning;
**27/27 suite CTest passano in entrambe**. Il test runtime percorre tutte le tappe senza teleport,
completa la progressione, ripristina corpo/camera/inventario da disco e renderizza la scena D3D11.

![Prototipo giocabile, fotogramma del renderer D3D11](Docs/AshValley-playable-blockout.png)

## Registro storico delle implementazioni

Engine minimale in C++20 per Windows x64, con Game separato. Le versioni 0.18–0.50 consolidano caching/query di scena, submission renderer, filtri e sensori fisici, dati CPU di animazione, eventi contatto, controller cinematico, profiling leggero, parsing validato della configurazione runtime e l'integrazione finale documentata. Le API restano deterministiche e basate su Result.

## Changelog 0.18–1.00

- 0.18: caching delle trasformazioni gerarchiche e invalidazione propagata.
- 0.19: query scena per layer, nome, tag e attività.
- 0.20–0.25: render queue CPU, ordinamento stabile e statistiche di batching.
- 0.26–0.28: skeleton, clip, validazione e valutazione CPU delle pose.
- 0.29–0.33: estensioni renderer e strumenti di submission compatibili con il percorso D3D11 esistente.
- 0.34–0.40: filtri collisione, sensori, eventi contatto e controller cinematico.
- 0.41–0.47: configurazione runtime versionabile e profiling leggero.
- 0.48–0.49: integrazione e documentazione dell'esempio end-to-end.
- 0.50: fissazione della baseline runtime, post-processing reale e campagna Debug iniziale.
- 0.51–0.58: pipeline asset OBJ/MTL, texture RGBA8, fallback, cache, diagnostica e fondamenta hot-reload.
- 0.59–0.66: rendering stilizzato, ombre, post-process configurabile, instancing e sistemi mondo estendibili.
- 0.67–0.84: runtime di gioco separato, scena Ash Valley, fisica, obiettivi e strumenti di esplorazione.
- 0.85–0.92: configurazione runtime, profiling, manifest, strumenti di sviluppo e salvataggi CPU.
- 0.93–1.00: stabilizzazione, allineamento architetturale, versione pubblica 1.00 e verifica finale.
- 0.51+: RenderQueue mesh/material batching e percorso D3D11 instanced reale con dynamic instance buffer, instanced input layout/shader e DrawIndexedInstanced; fallback mantenuto per batch unitari e geometrie non indicizzate. La **0.12** aggiunge le fondamenta della
**collisione e della fisica**: collider box allineati agli assi (AABB) con sovrapposizione stretta e box
mondiale di un collider trasformato, corpi rigidi con massa, velocità e gravità configurabile, un solver
deterministico asse per asse con sweep (nessun attraversamento dei collider statici, depenetrazione,
`grounded` affidabile), un passo fisso con accumulatore, limite di passi e scarto dichiarato dell'eccesso, e
l'integrazione con le entità (il sistema fisico possiede la posizione dei corpi dinamici). La demo mostra
corpi che cadono su terreno, cassa e piattaforma, uno che scivola contro un ostacolo e una piattaforma
«fantasma» senza collider. La **0.11** aggiunge la **scena a
entità**: `Scene` con identificatori stabili (indice + generazione, quindi un id obsoleto non può
mai agire su un'altra entità), trasformazioni posizione/rotazione/scala, gerarchia padre/figli
completa (cicli rifiutati, distruzione del sottoalbero, attivazione ereditata), generazione della
lista di rendering e un contratto per frame in `Application` (eventi, aggiornamento, preparazione
dei dati di rendering, disegno). La demo è costruita con le entità. La **0.10** aggiunge la pipeline
dei **modelli 3D statici**: un importatore Wavefront OBJ/MTL scritto da zero (poligoni
triangolati, indici positivi e negativi, UV e normali mancanti, più oggetti e gruppi, file non
validi rifiutati con il numero di riga), la deduplicazione dei vertici, la validazione degli
indici prima di creare qualunque risorsa GPU, il caricamento CPU separato dall'upload GPU e
`AssetManager::LoadModel` con cache e modello di ripiego visibile. La demo mostra un obelisco
originale, caricato a runtime da `Assets/Models`, al posto del vecchio cubo scalato. Restano
l'illuminazione per pixel e i materiali della 0.09 (normali nei vertici, luce ambiente più fino
a quattro luci direzionali, diffuso Lambert e speculare Blinn-Phong per materiale, matrice delle
normali corretta anche con scala non uniforme), il caricamento di texture della 0.08 (PNG, JPEG
e BMP con WIC, mip chain, sampler, cache degli asset, pipeline colore sRGB), i fondamenti della
0.07 (mesh immutabili indexed e non-indexed, `RenderItem`, matrici di frame) e input SDL3,
Camera, game loop, logging, VSync, ridimensionamento, depth buffer e gestione RAII.

I sorgenti delle **0.01**, **0.02**, **0.03** e **0.04**, già compilate e verificate
in Debug e Release, sono conservati in `Milestones/HollowEngine-0.01-source.zip`,
`Milestones/HollowEngine-0.02-source.zip`, `Milestones/HollowEngine-0.03-source.zip`
e `Milestones/HollowEngine-0.04-source.zip`.
Gli archivi non includono build, dipendenze scaricate o strumenti locali.

## Ottenere i sorgenti

Per clonare il [repository GitHub](https://github.com/borlo11/HollowEngine), usa
Git da PowerShell nella cartella in cui vuoi salvare il progetto:

```powershell
git clone https://github.com/borlo11/HollowEngine.git
Set-Location '.\HollowEngine'
```

Il repository è privato e richiede un account GitHub con accesso. Git serve per
clonare; la compilazione può anche partire dai sorgenti scaricati come archivio.

## Requisiti

- Windows 10/11 x64 con sessione desktop interattiva e GPU DirectX 11 con feature
  level **11.0 o superiore**.
- Visual Studio 2026 oppure Visual Studio 2022, con il workload **Sviluppo di
  applicazioni desktop con C++**, compilatore MSVC x64 e Windows SDK completo,
  incluso il compilatore shader **FXC**.
- CMake **4.2 o superiore per VS 2026**, oppure **3.24 o superiore per VS 2022**.
- Connessione Internet alla prima configurazione, per scaricare SDL3. Git, Ninja,
  vcpkg e altri package manager non sono necessari.

Su questa macchina è disponibile una copia portatile di CMake 4.4.4 in `.tools`.
È uno strumento locale ignorato da Git, non una dipendenza runtime dell'engine.
Il controllo dell'hardware e della toolchain è riportato in [PC_CHECK.md](PC_CHECK.md).

## Dipendenze

La sola libreria esterna scaricata è **SDL3 3.4.18**, compilata dai sorgenti come DLL
con `FetchContent`. Versione e SHA-256 dell'archivio ufficiale sono fissati nel
`CMakeLists.txt`; SDL3 viene scaricata sotto `build/<preset>/_deps`.

SDL fornisce finestra, tastiera/mouse, eventi e timer. I sottosistemi audio, GPU,
render, camera, joystick, haptic, HID, power, sensor, dialog e tray sono disabilitati,
così come OpenGL/OpenGL ES/Vulkan. L'engine inizializza soltanto `SDL_INIT_VIDEO`,
che include gli eventi.

**DirectX 11 e DXGI** usano header e librerie `d3d11`/`dxgi` del Windows SDK e il
runtime presente in Windows. Le risorse COM usano `Microsoft::WRL::ComPtr`, fornito
dall'SDK. Non sono necessari download di librerie aggiuntive.

**Windows Imaging Component (WIC)** decodifica PNG, JPEG e BMP (`windowscodecs.lib`
e `ole32.lib` dal Windows SDK; i codec sono componenti di Windows e non vengono
ridistribuiti). Nessuna libreria di immagini di terze parti (stb, libpng, …) è inclusa.

**DirectXMath**, disponibile come header nel Windows SDK, calcola le matrici nel
Game. Non aggiunge DLL o librerie scaricate.

**FXC**, incluso nel Windows SDK, compila gli shader HLSL di colore, instancing, ombre,
cielo e post-process durante la build. Il
bytecode è incorporato nella libreria Engine; l'eseguibile non compila shader a
runtime e non richiede file shader esterni né `d3dcompiler` come dipendenza runtime.

Dear ImGui, Jolt, loader glTF/GLB, audio, terrain, veicoli, NPC e networking non sono
integrati. Le cartelle ancora vuote non contengono classi fittizie.

Texture e modelli in `Assets/Textures` e `Assets/Models` sono **originali**: gli asset storici sono
generati da `Tools/generate_assets.py`; il paesaggio e la cittadina dai generatori dedicati in
`Tools/`, e i modelli Blender dagli script in `Tools/Blender/`. Python, Pillow, NumPy e Blender
servono solo agli strumenti di produzione; il motore non usa Python. Le reference dell'autore
non sono texture del gioco. L'importatore OBJ/MTL è codice del progetto: non
include tinyobjloader, Assimp né altre librerie di modelli. Dettagli e licenza in
[Assets/README.md](Assets/README.md).

Fonti ufficiali: [release SDL3](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.18),
[integrazione CMake SDL3](https://wiki.libsdl.org/SDL3/README-cmake),
[generatore CMake per VS 2026](https://cmake.org/cmake/help/latest/generator/Visual%20Studio%2018%202026.html),
[compilazione degli shader HLSL](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-part1).
La licenza SDL è riportata in `THIRD_PARTY_NOTICES.md`.

## Struttura

```text
HollowEngine/
├── CMakeLists.txt
├── CMakePresets.json
├── .gitignore
├── .gitattributes
├── README.md
├── PC_CHECK.md
├── THIRD_PARTY_NOTICES.md
├── Docs/
│   ├── HollowEngine-0.03.ppm
│   ├── HollowEngine-0.03.png
│   ├── HollowEngine-0.04.ppm
│   ├── HollowEngine-0.04.png
│   ├── HollowEngine-0.08-wine.png
│   ├── HollowEngine-0.09-wine.png
│   ├── HollowEngine-0.09-pc.png
│   ├── HollowEngine-0.10-wine.png
│   ├── HollowEngine-0.10-pc.png
│   ├── HollowEngine-0.11-pc.png
│   ├── HollowEngine-0.12-pc-falling.png
│   └── HollowEngine-0.12-pc-settled.png
├── Milestones/
│   ├── HollowEngine-0.01-source.zip
│   ├── HollowEngine-0.02-source.zip
│   ├── HollowEngine-0.03-source.zip
│   ├── HollowEngine-0.04-source.zip
│   └── HollowEngine-0.05-source.zip
├── Engine/
│   ├── CMakeLists.txt
│   ├── Assets/
│   │   ├── AssetCache.h
│   │   ├── AssetPath.h / AssetPath.cpp
│   │   ├── AssetResolver.h / AssetResolver.cpp
│   │   ├── ImageContainer.h / ImageContainer.cpp  (integrità PNG/JPEG, CRC-32, solo CPU)
│   │   ├── ImageData.h / ImageData.cpp
│   │   ├── MeshData.h / MeshData.cpp              (mesh CPU, validazione, box: solo CPU)
│   │   ├── MipChain.h / MipChain.cpp
│   │   ├── TextScan.h / TextScan.cpp              (righe, token e numeri: solo CPU)
│   │   ├── ObjParser.h / ObjParser.cpp            (OBJ → parti e triangoli: solo CPU)
│   │   ├── MtlParser.h / MtlParser.cpp            (MTL → materiali: solo CPU)
│   │   ├── ModelLoader.h / ModelLoader.cpp        (file OBJ+MTL → ModelData: solo CPU)
│   │   ├── ImageLoader.h / ImageLoader.cpp        (WIC, solo Windows)
│   │   ├── AssetLocator.h / AssetLocator.cpp      (solo Windows)
│   │   └── AssetManager.h / AssetManager.cpp      (solo Windows)
│   ├── Core/
│   │   ├── Application.h / Application.cpp
│   │   ├── Input.h / Input.cpp
│   │   ├── FrameClock.h / FrameClock.cpp
│   │   ├── Logger.h / Logger.cpp
│   │   ├── Result.h / Result.cpp
│   │   ├── SdlContext.h / SdlContext.cpp
│   │   ├── Version.h
│   │   └── Window.h / Window.cpp
│   ├── Renderer/
│   │   ├── D3D11Renderer.h / D3D11Renderer.cpp
│   │   ├── ColoredVertex.h
│   │   ├── FrameMatrices.h
│   │   ├── IndexBuffer.h
│   │   ├── Lighting.h
│   │   ├── LightingMath.h / LightingMath.cpp
│   │   ├── Material.h
│   │   ├── Mesh.h
│   │   ├── Model.h / Model.cpp
│   │   ├── RenderHandles.h
│   │   ├── RenderItem.h
│   │   ├── ShaderConstants.h
│   │   ├── Texture.h
│   │   ├── TextureTypes.h
│   │   ├── VertexBuffer.h
│   │   └── Shaders/
│   │       ├── ColoredVertex.hlsl
│   │       └── ColoredPixel.hlsl
│   ├── World/
│   │   ├── Camera.h / Camera.cpp
│   │   ├── Scene.h / Scene.cpp                    (entità, gerarchia, lista di rendering: solo CPU)
│   │   └── Transform.h / Transform.cpp            (posizione, rotazione, scala: solo CPU)
│   ├── Physics/
│   │   ├── Aabb.h / Aabb.cpp                      (box, sovrapposizione stretta, box mondiale: solo CPU)
│   │   ├── BodySolver.h / BodySolver.cpp          (un corpo contro box immobili: solo CPU)
│   │   ├── FixedStep.h / FixedStep.cpp            (accumulatore del passo fisso: solo CPU)
│   │   └── PhysicsWorld.h / PhysicsWorld.cpp      (componenti per EntityId sopra la scena: solo CPU)
│   └── Audio/
├── Editor/
├── Game/
│   ├── CMakeLists.txt
│   ├── Main.cpp
│   ├── CubeGeometry.h
│   ├── SceneGeometry.h
│   ├── DemoWorld.h           (la tabella della demo di fisica, condivisa con i test)
│   ├── HollowGame.h
│   └── HollowGame.cpp
├── Assets/
│   ├── README.md
│   ├── Models/
│   │   └── hollow_obelisk.obj / hollow_obelisk.mtl
│   └── Textures/
│       ├── hollow_ground.png   hollow_crate.png   hollow_stone.png
│       └── hollow_uvtest.png/.bmp/.jpg   hollow_gray8.png   hollow_gray16.png
│           hollow_palette.png   hollow_npot.png
├── Tools/
│   ├── generate_assets.py
│   └── interact-game.ps1     (verifica interattiva su desktop: tastiera, mouse, resize, focus, Escape)
└── Tests/
    ├── CMakeLists.txt
    ├── TestSupport.h / TestFiles.h / GpuTestSupport.h
    ├── RuntimeSmoke.cpp
    ├── CameraInputSmoke.cpp
    ├── RendererTestAccess.h
    ├── RendererSmoke.cpp
    ├── TestPaths.h.in
    ├── AssetTests.cpp
    ├── GeometryTests.cpp
    ├── ImageLoaderTests.cpp
    ├── TextureRenderTests.cpp
    ├── LightingOracle.h
    ├── LightingMathTests.cpp
    ├── LightingRenderTests.cpp
    ├── MeshTests.cpp
    ├── ModelRenderTests.cpp
    ├── SceneTests.cpp          (scena, id, trasformazioni, gerarchia: solo CPU)
    ├── SceneRenderTests.cpp    (la lista della scena contro una lista scritta a mano, pixel per pixel)
    ├── PhysicsTests.cpp        (box, solver, passo fisso, PhysicsWorld e mondo della demo: solo CPU)
    └── Fixtures/Models/       (18 file OBJ/MTL di prova, validi e non validi)
```

Le cartelle senza implementazione contengono solo `.gitkeep`. `.tools` e `build`
sono locali e ignorati da Git.

Il motore è diviso in due librerie statiche. **`HollowCore`** (`Hollow::Core`) non
usa SDL, Direct3D né API di Windows: `Result`, versione, logger, `FrameClock`,
`Camera`, scena a entità (`Scene`, `Transform`), collisione e fisica (`Aabb`, `BodySolver`,
`FixedStepAccumulator`, `PhysicsWorld`), percorsi/risolutore/cache degli asset, validazione delle immagini, mip
chain, la matematica dell'illuminazione (`Lighting.h`, `LightingMath`, layout dei constant
buffer in `ShaderConstants.h`), i tipi di dati del renderer (`ColoredVertex`,
`RenderItem`, handle, `Model`) e tutta l'importazione dei modelli sul lato CPU (`MeshData`,
`ObjParser`, `MtlParser`, `ModelLoader`). Per questo i suoi test girano senza GPU né finestra. **`HollowEngine`** (`Hollow::Engine`) contiene
finestra, input, applicazione, renderer Direct3D 11, decodifica WIC e `AssetManager` e
collega `HollowCore` pubblicamente. `HollowGame` è l'eseguibile separato che usa il
motore; l'engine non include file del Game. `Application` possiede SDL, finestra,
input, renderer e `AssetManager`, gestisce eventi e loop, e invoca
`HollowGame::Update(double)`.
Il Game possiede il `ModelHandle` dell'obelisco, una `Scene` (il piano, i due cubi e le parti
dell'obelisco sono entità: a ogni frame `Update` sposta solo l'entità del cubo animato e la scena
genera la lista dei `RenderItem`), un `PhysicsWorld` (collisione e corpi rigidi, dalla 0.12), la Camera, le
`FrameMatrices` e la `FrameLighting`. Il renderer
crea e possiede le risorse D3D11 immutabili nelle mesh; a ogni frame `Application::Run(update,
prepare)` chiama `update`, poi `prepare` (che restituisce un `FrameView` con lista, matrici e luci)
e disegna: la lista viene riletta ogni volta e non deve restare valida oltre il frame. Il
renderer non conserva la submission. Il Game viene distrutto prima di
`Application`, quindi mesh, materiali e texture rilasciano le risorse prima del device
DirectX. Mesh, materiali e texture sono condivisi da più item tramite
`std::shared_ptr<const T>`; le world appartengono agli item per valore.
`FrameClock` usa `std::chrono::steady_clock` e restituisce secondi come `double`.
Il delta time comprende update, rendering e attesa del frame precedente, senza
clamp; il primo valore è vicino a zero.

SDL, finestra e renderer usano RAII. Il renderer viene distrutto prima della
finestra e la finestra prima di `SDL_Quit`, anche quando il Game lancia un'eccezione.
Il logger è passato esplicitamente e vive più a lungo delle risorse. Finestra,
eventi e rendering rimangono sul thread principale.

## Renderer DirectX 11: scene rendering

- Device hardware DirectX 11, con feature level minimo 11.0. Adapter scelto e
  feature level effettivo sono scritti nel log all'avvio.
- Swap chain DXGI per l'handle Windows della finestra SDL: due buffer RGBA8 e
  `DXGI_SWAP_EFFECT_FLIP_DISCARD`.
- Render target view, depth buffer e viewport aggiornati alle dimensioni client in pixel.
  Prima di `ResizeBuffers` sono scollegati e rilasciati i riferimenti al back buffer.
- Clear del colore di fondo verde scuro, RGBA **(0.10, 0.18, 0.16, 1.0)**,
  disegno della geometria fornita dal Game e `Present(1, 0)` con VSync.
- Vertici da 48 byte con posizione `float3`, colore `float4`, coordinate texture `float2`
  (dalla 0.08) e normale `float3` (dalla 0.09, semantica `NORMAL`), input layout corrispondente,
  vertex buffer immutabile e primitive `TRIANGLELIST`. `VertexBuffer` usa RAII e
  può essere spostato, non copiato. `CreateVertexBuffer` rifiuta soltanto uno span
  vuoto; una mesh non-indexed richiede un numero di vertici multiplo di tre.
  `CreateIndexBuffer` richiede una lista non vuota multipla di tre. I buffer
  moved-from vengono rifiutati dalle factory e dalla submission.
- Vertex shader e pixel shader HLSL, profili **`vs_5_0`** e **`ps_5_0`**. FXC
  genera header di bytecode distinti per Debug e Release sotto
  `build/<preset>/Engine/generated/<config>`. La build Debug usa `/Od /Zi`,
  la Release `/O3`; gli errori e i warning shader fanno fallire la build.
  `CreateVertexBuffer` accetta ogni span non vuoto, inclusi quattro vertici; il
  vincolo di conteggio multiplo di tre appartiene alla factory di `Mesh` non-indexed.
  `CreateIndexBuffer` richiede invece una lista non vuota multipla di tre.
- Rasterizzazione solida, facce anteriori in senso orario e back-face culling.
  Il piano usa 4 vertici e 6 indici; il cubo usa 24 vertici e 36 indici. Le due
  mesh sono create una volta all'avvio e il cubo è condiviso da due item; le quattro parti
  dell'obelisco (88 vertici e 42 triangoli in tutto) sono mesh create all'avvio dal file OBJ con
  `CreateMesh(const MeshData&)`, che valida i dati prima di toccare la GPU.
- Tre constant buffer: `b0` per oggetto (vertex shader, 192 byte: world-view-projection,
  world e matrice delle normali), `b1` per materiale (pixel shader, 32 byte: colore base,
  intensità speculare, shininess, abilitazione/forza della normal map) e `b2` per frame (pixel
  shader, 384 byte: posizione camera, ambiente, quattro luci direzionali, ombre, nebbia e cielo;
  i 160 byte originari appartengono alla pipeline storica senza queste estensioni).
  `b0` e `b1` sono aggiornati per item prima
  di ogni draw, `b2` una volta per frame (texture e sampler del materiale vengono
  ricollegati a ogni draw, quindi nessun binding resta "appeso" da un item al successivo).
  `FrameMatrices` fornisce view/projection comuni e il renderer compone
  `world * view * projection`. CPU e HLSL usano matrici row-major e vettori riga, senza
  trasposizione; i layout C++ sono bloccati da `static_assert` e un test li confronta con le
  dichiarazioni dei `cbuffer` nei sorgenti HLSL.
- Depth buffer `D32_FLOAT`, scrittura abilitata e confronto `LESS`; viene
  cancellato a profondità 1 a ogni frame e ricreato insieme al render target
  dopo ogni resize.
- Il Game usa la vista della Camera e una proiezione prospettica con FOV verticale
  di 60°, near plane 0,1 e far plane 100. Il rapporto d'aspetto deriva dalle
  dimensioni attuali della finestra in pixel, prima del disegno. L'item del cubo
  a sinistra ruota a 0,7 rad/s con angolo limitato; piano, cubo centrale e obelisco
  restano statici. Il loop non crea nuove risorse GPU a ogni frame.
- Lo span degli item è facoltativo: con zero item il renderer esegue comunque clear
  e presentazione. Un item nullo è invece invalido e viene rifiutato prima del clear.
- I frame vengono saltati se la finestra è nascosta, minimizzata, senza area client
  o segnalata come occlusa da DXGI. Il loop continua a gestire eventi e update,
  con una pausa di 16 ms quando non viene presentato un frame.
- In Debug viene richiesto il debug layer DirectX. Se manca, viene registrato
  un avviso e l'avvio viene ripetuto senza quel layer.
- Gli errori DirectX includono l'HRESULT esadecimale; gli errori di rimozione del
  device includono anche la relativa causa. Sono fatali: non è implementata la
  ricreazione del device.

## Asset e texture (0.08)

**Percorsi** (`AssetPath`). Un asset è identificato da un percorso *relativo alla
radice* `Assets/`. `/` e `\` sono equivalenti, i segmenti vuoti e `.` sono rimossi e
`..` è risolto lessicalmente senza mai uscire dalla radice. Sono rifiutati (con
`ErrorCode::InvalidArgument` e un messaggio che cita il percorso): percorso vuoto o
oltre 1024 byte, caratteri di controllo, `:` (lettere di unità e stream), `< > " | ? *`,
percorsi assoluti o UNC, segmenti che terminano con `.` o spazio (Windows li scarta
in silenzio, creando alias) e percorsi che si riducono a nulla. La chiave di cache
è lo stesso percorso in minuscolo ASCII: `Textures/A.png` e `textures\.\a.PNG` sono
lo stesso asset; i caratteri non ASCII non vengono normalizzati.

**Radice** (`AssetResolver`, `LocateAssetRoot`). La radice è la cartella `Assets`
accanto all'eseguibile, ricavata da `GetModuleFileNameW`: non dipende dalla directory di
lavoro. Il target CMake `HollowAssets` (parte di `ALL`, dipendenza di Game e test)
copia `Assets/` in `<build>/bin/<config>/Assets` a ogni build; i file eliminati dal
sorgente restano nella cartella di build finché non la si pulisce. Se la cartella manca
l'applicazione parte comunque, scrive un errore nel log e ogni richiesta di texture
restituisce la texture "mancante" descritta sotto.

**Decodifica** (`LoadImageFile`, `DecodeImageMemory`). WIC legge **PNG, JPEG e BMP**; il
formato è identificato dal GUID del container, non dall'estensione (un PNG chiamato
`.jpg` funziona, un GIF chiamato `.png` è rifiutato come `Unsupported`). L'output è
RGBA8 con alpha *straight*, righe compatte (`pitch = larghezza × 4`) e prima riga in
alto. Scala di grigi 8/16 bit e palette sono convertite da WIC. Orientamento EXIF,
profili colore ICC e gamma del file sono ignorati: i pixel sono trattati come sRGB.
Limiti: lato massimo 16384 pixel e 64 Mi pixel totali (256 MiB), con aritmetica a 64 bit
per evitare overflow su intestazioni ostili. File mancanti, cartelle, file vuoti,
troncati o corrotti restituiscono un `Result` con nome del file, passo fallito e HRESULT
(`NotFound`, `InvalidArgument`, `CorruptData`, `Unsupported`, `ResourceLimit`): nessun
input errato lancia un'eccezione. COM è inizializzato per chiamata (MTA; se SDL ha già
impostato un apartment STA il thread viene usato così com'è) e bilanciato in uscita,
quindi il decoder funziona su qualunque thread.

**Integrità dei file** (`VerifyImageContainer`, in `HollowCore`). WIC non basta a riconoscere
un file danneggiato. Misurato con una sonda sul PC di sviluppo (Windows 11, WIC di sistema): un
PNG troncato in qualunque punto dopo l'intestazione — anche privo del solo ultimo byte — viene
decodificato **senza errore** in un'immagine nera da quel punto in poi; byte alterati nei dati
compressi e CRC sbagliati non vengono notati; un JPEG che si interrompe a metà scansione viene
decodificato con grigio al posto della parte mancante. I BMP troncati sono invece rifiutati.
Una texture che diventa nera in silenzio è peggio di un errore chiaro, quindi `LoadImageFile` e
`DecodeImageMemory` controllano prima il contenitore sui byte grezzi (codice puro, provato anche
sotto sanitizer):

- **PNG**: firma; IHDR per primo e lungo 13 byte; ogni chunk dichiarato per intero dentro il file;
  CRC-32 corretto di ogni chunk *critico* (IHDR, PLTE, IDAT, IEND e ogni chunk con la prima
  lettera maiuscola); almeno un IDAT; IEND vuoto. I byte dopo IEND sono ignorati.
- **JPEG**: SOI; ogni segmento di marcatore completo (i segmenti si saltano per lunghezza, quindi
  un `FF D9` dentro una miniatura EXIF non è scambiato per la fine); un frame (SOF) e una
  scansione (SOS) prima del marcatore EOI; l'EOI stesso. I byte dopo l'EOI sono ignorati.
- **BMP e altri formati**: non giudicati qui; decide il decoder (che rifiuta i BMP troncati).

Un file incompleto o danneggiato restituisce `CorruptData` con un messaggio che dice cosa manca e
a quale byte. Il controllo **non** può verificare ciò che solo un decoder sa: il contenuto dei
flussi compressi (zlib, Huffman), i CRC dei chunk ausiliari (metadati che l'engine ignora; libpng
li tollera allo stesso modo) e i pixel. Un file che lo supera è completo e con la struttura
intatta, ma può ancora decodificarsi in rumore se i suoi dati compressi sono stati alterati *e* il
CRC ricalcolato; un file che non lo supera è certamente troncato o danneggiato. I file sono letti
per intero in memoria (massimo 512 MiB, altrimenti `ResourceLimit`) e gli stessi byte vengono
verificati e decodificati.

**Texture GPU** (`D3D11Renderer::CreateTexture`). La mip chain è generata sulla CPU con
un filtro box pesato per area (media esatta 2×2 per dimensioni pari, pesi frazionari per
le dispari; per le texture colore la media avviene in luce lineare, l'alpha è lineare).
La risorsa è immutabile: `R8G8B8A8_UNORM_SRGB` per i colori (`ColorSpace::Srgb`, il
default) o `R8G8B8A8_UNORM` per i dati (`ColorSpace::Linear`). `generateMips = false`
crea un solo livello. Un `ImageData` non valido o fuori dai limiti lancia
`std::invalid_argument` (è un errore di programmazione per chi lo costruisce a mano;
`LoadImageFile`/`MakeImage` lo validano).

**Pipeline colore.** Colori dei vertici e colori base dei materiali sono valori sRGB "di
display", come quelli scritti nel codice. Il campionatore decodifica le texture sRGB in
luce lineare (quindi bilinear/trilinear/anisotropico mediano in luce lineare), il pixel
shader moltiplica `vertice × base × texel` in luce lineare e ricodifica in sRGB per il
back buffer `R8G8B8A8_UNORM`. Senza texture il risultato coincide con il colore scritto
(i test verificano 0 e 1 esattamente e ±1 sui valori intermedi), quindi le scene della
0.07 non cambiano aspetto. L'alpha è il prodotto lineare dei tre alpha; non c'è blending.

**Materiali** (`Material`, `D3D11Renderer::CreateMaterial`). Un materiale immutabile ha un
colore base (finito e non negativo), una texture albedo opzionale e un `TextureSampling`
(`TextureFilter`: Point, Bilinear, Trilinear, Anisotropic 8×; `TextureAddress`: Wrap,
Clamp). Senza texture il renderer collega una texture bianca 1×1 interna; un `RenderItem`
senza materiale usa solo il colore dei vertici. Materiali con texture di un altro device,
valori enum fuori range o colori non finiti sono rifiutati con `std::invalid_argument`.
Tutti i campionatori (4 filtri × 2 modalità di indirizzamento) sono creati una volta
all'avvio; nessuna risorsa GPU viene creata durante i frame.

Il materiale corrente accetta anche `normalMap` e `normalStrength` opzionali dopo `specular`.
La mappa condivide UV e sampler dell'albedo ma deve contenere dati lineari; +X segue U crescente,
+Y segue V crescente e +Z indica la normale della superficie. Forza zero o mappa assente mantengono
il percorso precedente. Le normali di dettaglio sono lette da `t2`, lasciando `t1` alle ombre;
UV degeneri conservano la normale della superficie. Vedi la firma estesa nella sezione iniziale.

**Condivisione e cache** (`AssetManager`). `LoadTexture(percorso, opzioni)` restituisce un
`Result<TextureHandle>`. La chiave è `percorso normalizzato | spazio colore | mip`:
la stessa texture richiesta due volte, anche con grafie diverse del percorso, è decodificata
e caricata una volta sola e tutti i materiali condividono una singola risorsa GPU.
La cache tiene riferimenti deboli: la risorsa vive finché esiste almeno un handle (un
materiale, un item) e viene rilasciata con l'ultimo; `PruneReleasedAssets()` elimina le
voci scadute. Un fallimento non viene mai messo in cache: correggendo il file, la
richiesta successiva riesce. Ogni errore distinto è scritto nel log **una sola volta**,
anche se il Game riprova a ogni frame. `LoadTextureOrFallback` non fallisce mai: dopo aver
riportato l'errore restituisce `D3D11Renderer::FallbackTexture()`, una texture 16×16 a
scacchi magenta/nero (celle da 8 texel) volutamente evidente. Il `AssetManager` è usato
solo dal thread principale.

**Coordinate UV.** Ogni faccia del cubo (24 vertici) elenca gli angoli in alto a sinistra,
alto a destra, basso a destra e basso a sinistra *visti da fuori* (senso orario = faccia
anteriore) con UV (0,0), (1,0), (1,1), (0,1): la texture risulta diritta e non specchiata
su tutte e sei le facce. Il piano 100×100 ha UV da 0 a 25 (la texture si ripete ogni 4
unità con `Wrap`). Test CPU e GPU verificano orientamento e avvolgimento di ogni faccia.

**Asset inclusi.** `hollow_ground.png`, `hollow_crate.png` e (dalla 0.10) `hollow_stone.png`
(128×128, originali, usati dalla demo) e le fixture dei test con pixel esattamente noti: `hollow_uvtest.png/.bmp/.jpg`
(64×64, quattro quadranti colorati, marcatore bianco; il PNG ha anche una zona con alpha
128), `hollow_gray8.png`, `hollow_gray16.png`, `hollow_palette.png` e `hollow_npot.png`
(37×21). Sono riprodotte in modo deterministico da `Tools/generate_assets.py`.

**Limiti della 0.08.** Solo texture 2D immutabili da PNG/JPEG/BMP; nessuna texture
compressa (DDS/BC), normal map, cubemap, sRGB per profilo ICC, generazione dei mip sulla
GPU, caricamento asincrono o hot reload. Il formato della texture non viene scelto in
base al contenuto: chi carica dati non colore deve chiedere `ColorSpace::Linear`.

## Illuminazione e materiali (0.09)

**Modello.** Per ogni pixel il pixel shader calcola, in luce lineare:

```text
lit = albedo · (ambient + Σ colore_i · max(N·L_i, 0))
      + Σ colore_i · specularIntensity · max(N·H_i, 0)^shininess      [solo se N·L_i > 0]
albedo = colore vertice · colore base · texture      H_i = normalize(L_i + V)
```

`N` è la normale interpolata e rinormalizzata, eventualmente modificata dalla normal map opzionale;
`L_i` è il vettore verso la luce, `V` quello verso
la camera. La componente speculare (Blinn-Phong) è bianca: prende il colore della luce e non
quello della superficie. Il risultato è ricodificato in sRGB per il back buffer. Non esistono
HDR o relativo tone mapping (il risultato è saturato a 1), attenuazione, luci puntiformi o spot
né PBR completo; le ombre della prima luce direzionale sono opzionali (sezione «Ombre direzionali»). Le luci direzionali sono al massimo **quattro** (`kMaxDirectionalLights`): lo
shader le calcola sempre tutte e quattro e quelle non usate hanno colore zero.

**Strutture** (`Engine/Renderer/Lighting.h`):

- `DirectionalLight { direction, color, intensity }`. La `direction` è il verso in cui la luce
  *viaggia* (verso il basso = `{0, -1, 0}`), non occorre che sia normalizzata ma deve essere
  finita e non nulla; la CPU la normalizza e la inverte (`L = −direction`).
- `FrameLighting { ambientColor, ambientIntensity, directionalLights[4], directionalLightCount, shadow }`
  (`shadow` è un `ShadowSettings`, vedi «Ombre direzionali»).
  Il valore di default è "senza luce": ambiente bianco con intensità 1 e nessuna luce, che
  riproduce esattamente i colori della 0.08 (verificato dai test pixel per pixel). Si passa a
  `D3D11Renderer::RenderFrame(clear, items, frame, lighting)` e ad `Application::Run`.
- `SpecularParams { intensity, shininess }` nel materiale
  (`CreateMaterial(base, texture, sampling, specular)`): intensità 0 (default, materiale
  opaco) fino a 100, shininess da 1 a 1024.

**Colori e unità.** Tutti i colori scritti nel codice (vertici, materiale, luci, ambiente) sono
valori sRGB di display in [0, 1] e vengono decodificati sulla CPU; le intensità (luci fino a
10000), l'intensità speculare e la shininess sono numeri lineari.

**Convenzioni matematiche.** Matrici row-major e vettori riga (DirectXMath), mondo
left-handed con +Y in alto, `world * view * projection` senza trasposizioni, in CPU e in HLSL.
La **matrice delle normali** è l'inversa trasposta della parte 3×3 della world, calcolata in
doppia precisione (`cofactor(A) / det(A)`, `ComputeNormalMatrix`): le normali restano
perpendicolari con scala non uniforme, ruotano con la world e non si ribaltano con gli
specchiamenti. Se la 3×3 è singolare (scala zero) o non finita la matrice è nulla e lo shader usa
la normale geometrica del triangolo, `normalize(cross(ddx(P), ddy(P)))`; lo stesso ripiego vale
per normali zero, NaN, infinite o di lunghezza non rappresentabile, senza propagare NaN. La
**posizione della camera** per lo speculare non è un parametro del Game: deriva dall'inversa
della matrice view realmente usata per disegnare (errore se non è finita o invertibile).

**Normali nei vertici.** `ColoredVertex` ha 48 byte (`position`, `color`, `uv`, `normal`) e un
costruttore con tutti e quattro i valori: i vecchi inizializzatori a tre campi non compilano più,
così nessun vertice può restare senza normale per distrazione (le fixture dei test e la
geometria di Game sono state migrate esplicitamente). Il cubo ha 24 vertici con la normale
uscente della propria faccia (spigoli netti), il piano ha la normale `(0, 1, 0)`.

**Validazione.** `RenderFrame` (e la cattura dei test) controllano matrici e luci *prima* di
toccare la GPU e lanciano `std::invalid_argument` per valori non finiti, matrice view non
invertibile, colori negativi, intensità fuori range, direzione nulla, più di quattro luci;
`CreateMaterial` rifiuta parametri speculari non validi. Un frame rifiutato non cambia nulla.

**Costanti.** `b0` (`ObjectConstants`, vertex shader, 192 byte), `b1` (`MaterialConstants`,
pixel shader, 32 byte) e `b2` (`FrameConstants`, pixel shader, 384 byte correnti;
240 byte nella precedente versione con sole ombre direzionali) sono definiti in
`Engine/Renderer/ShaderConstants.h` con `static_assert` su dimensioni e offset e allineati a 16
byte; `HollowLightingMathTests` confronta le dichiarazioni dei `cbuffer` in HLSL con queste
struct. Il Game non conosce né i registri né i layout.

**Demo.** Ambiente freddo (0,62; 0,70; 0,85) × 0,30, "sole" caldo (1,00; 0,95; 0,85) con
direzione (0,45; −0,80; 0,40) e intensità 1, luce di riempimento fredda (0,55; 0,65; 0,85)
con direzione (−0,60; −0,30; −0,70) e intensità 0,30. Il cubo centrale ha materiale lucido
(speculare 0,7, shininess 64).

**Limiti della 0.09.** Nessuna attenuazione, luce puntiforme/spot, normal map, tone
mapping, HDR, riflessioni, PBR, blending o trasparenza; massimo quattro luci direzionali; la
matrice delle normali presuppone una world affine; i colori non sono gestiti da profili ICC.
(Le ombre direzionali, assenti nella 0.09, sono descritte nella sezione seguente.)

## Ombre direzionali (shadow mapping)

**Che cosa fa.** La **prima luce direzionale** (`directionalLights[0]`) proietta ombre quando
`FrameLighting::shadow.enabled` è vero (di default è falso: un frame che non le chiede è identico
a prima, pixel per pixel). Ogni frame con ombre esegue in `D3D11Renderer::DrawFrame` (chiamato da
`RenderFrame`, quindi dal normale ciclo di `Application`), prima del passo colore, un **depth pass
reale** che disegna tutti i `RenderItem` in una shadow map **2048 × 2048**; poi il pixel shader lit
confronta ogni punto con la mappa. Della luce 0 viene oscurato solo il contributo diretto (diffuso
**e** speculare): l'ambiente e le altre luci non sono mai oscurati. Il Game (`HollowGame`) le attiva
con `maxDistance` 40.

**La matrice** (`BuildDirectionalShadowMatrix(direzione, frame, maxDistance, risoluzione)` in
`LightingMath`, solo CPU): proiezione ortografica lungo la luce, adattata alla camera reale di quel
frame (posizione e direzione di vista dalla matrice view; campo visivo, aspetto, near e far dalla
proiezione prospettica `XMMatrixPerspectiveFovLH`). Racchiude la fetta del frustum fra near e
`min(far, maxDistance)` in una **sfera** (quindi la mappa non cambia dimensione quando la camera
ruota) e ne **aggancia il centro ai texel** nello spazio luce (le ombre non "tremano" quando la
camera si muove); il raggio è aumentato di `2/risoluzione` perché l'aggancio non spinga fuori nulla.
Stesse convenzioni di ogni altra matrice: vettori riga, mondo left-handed, `posizione · matrice`;
x e y in [−1, 1] (y verso l'alto), z in [0, 1] con 0 = più vicino alla luce; l'intervallo di
profondità è tre raggi (la sfera più un raggio verso la luce). La direzione della luce è normalizzata
in doppia precisione come per l'illuminazione: ogni direzione finita e non nulla che la luce accetta
ha anche la sua ombra.

**Quando non ci sono ombre.** Senza errori, il frame viene disegnato **senza ombre** (fallback
deterministico) se le ombre non sono attive, se non c'è nessuna luce direzionale, se la proiezione
non è prospettica left-handed (ortografica, identità, decentrata), se `maxDistance` non supera il near,
se la camera è così lontana dall'origine (o la fetta così piccola) che il volume della luce non è
rappresentabile in `float`, o se il renderer non ha potuto creare le risorse delle ombre. Matrici non
finite, una view non invertibile o luci non valide restano invece errori dell'intero frame, come
sempre: `std::invalid_argument` prima di qualunque disegno.

**Costanti.** `FrameConstants` (`b2`, 384 byte correnti; 240 nella prima versione delle ombre)
contiene `shadowViewProjection` (offset 160) e
`shadowParams` (offset 224): `x` = 1 se lo shader deve campionare la mappa, `y` = bias costante in
unità di profondità della mappa (il bias in unità del mondo diviso per l'intervallo di profondità),
`z` = lato di un texel in unità del mondo, `w` = 1/risoluzione. Fuori da un frame con ombre tutto è
zero. La matrice della luce arriva ai vertex shader del depth pass in `b3`.

**Il depth pass** (`RenderShadowPass`): scollega lo SRV della mappa (`t1`), imposta come unico
target il DSV della mappa (`D24_UNORM_S8_UINT` sulla stessa texture `R24G8_TYPELESS`), viewport
2048 × 2048, `Clear` della profondità, stato depth normale, rasterizer con culling dei retri,
`DepthBias` 1000, `SlopeScaledDepthBias` 1,5 e **depth clamp** (`DepthClipEnable` falso: un caster
più vicino alla luce del piano near del volume, per esempio una torre lontana dalla parte del sole,
viene scritto con profondità 0 e continua a fare ombra invece di essere tagliato), nessun pixel shader.
I gruppi di item consecutivi con stessa mesh, stesso materiale e mesh indicizzata (≥ 2 item) sono
disegnati con **un solo `DrawIndexedInstanced`**: il vertex shader `ShadowInstancedVertex.hlsl` legge
la world di ogni istanza dallo stesso buffer di istanze del passo colore (`INSTANCE_WORLD`), caricato
**una volta sola** per frame (un solo `Map`, un intervallo per gruppo) e riusato da entrambi i passi.
Gli altri item (singoli, mesh non indicizzate anche se adiacenti e uguali) usano `ShadowVertex.hlsl`
con la world in `b0` e `DrawIndexed` o `Draw`. Non esiste un flag "non proietta ombra": tutti gli item
del frame sono casters (compreso il piano del terreno, che ha una sola faccia). Il motore non ha frustum
culling: le regole di visibilità sono quelle di `Scene::BuildRenderItems` (entità attive).

**Il passo colore** reimposta esplicitamente tutto ciò da cui dipende: render target e depth buffer
ordinari (questo scollega il DSV della mappa *prima* di legarla come input), viewport della finestra,
stati depth e rasterizer, shader, input layout, buffer costanti e, in `t1`/`s1`, la mappa e il
sampler di confronto (con `t1` vuoto se il frame non ha ombre). Il renderer non usa blend state
(quello di default resta per tutti i passi). Una guardia RAII svuota `t1` alla fine di `DrawFrame`
anche se un'eccezione lo attraversa, così il frame successivo può scrivere la mappa senza conflitti
DSV/SRV. Tutto ciò che può fallire (raggruppamento, upload delle istanze) viene prima del primo
cambio di stato; un buffer di istanze che non si riesce a ingrandire lascia intatto quello precedente.

**Il pixel shader** (`ColoredPixel.hlsl`, `ShadowVisibility`): sposta il punto da cercare lungo la
normale (fino a 1,5 texel ai bordi radenti), sottrae il bias costante dalla profondità e fa un
**filtro PCF 3 × 3** con il sampler di confronto (`COMPARISON_MIN_MAG_LINEAR`, bordo = illuminato,
quindi la penombra è una rampa di circa tre texel). Fuori dalla mappa o dall'intervallo di profondità
il punto è illuminato.

**Impostazioni** (`FrameLighting::shadow`, `ShadowSettings`): `enabled`, `maxDistance` (0 escluso …
1000; default 50; il Game usa 40) e `depthBias` (0 … 10 unità del mondo; default 0,05), validati
come le altre luci (`std::invalid_argument` prima di toccare la GPU, solo se `enabled`).
`maxDistance` è la fine della fetta di frustum adattata: fino a lì tutto è nella mappa, e le ombre
continuano oltre fin dove arriva la sfera (circa il doppio con 60° e 16:9), non di più. Un
`depthBias` troppo grande stacca le ombre dai casters (peter-panning: con un foglio 0,5 sopra il terreno
il test vede l'ombra con 0,3 e non più con 0,9).

**Risorse e ciclo di vita.** La mappa, i suoi view, il rasterizer, il buffer `b3`, gli shader e gli
input layout del depth pass sono creati nel costruttore e non dipendono dalla finestra: un
ridimensionamento non li tocca (il viewport viene reimpostato a ogni frame). Se la creazione fallisce
il renderer scrive un avviso, rilascia ciò che aveva creato e continua **senza ombre**. Il sampler di
confronto fa parte della pipeline colore (lo shader lit lo dichiara sempre), quindi resta valido anche
senza le risorse delle ombre e il debug layer non segnala nulla.

**Limiti.** Una sola luce proietta ombre e una sola mappa (nessuna cascata, quindi la nitidezza
dipende da `maxDistance`: a 40 unità un texel è circa 4,6 cm con 60° e 16:9, 3,8 cm con 4:3);
nessuna ombra morbida oltre il PCF; casters sempre opachi (nessun alpha test) e senza opt-out per item;
il depth pass taglia i retri, quindi le mesh a faccia singola proiettano solo se la faccia guarda la
luce; la risoluzione è fissa (2048); nessuna ombra fuori dalla sfera; il far plane viene ricavato da un
elemento `float` della matrice di proiezione (un far plane lontanissimo viene trattato come "infinito"
e lascia decidere `maxDistance`). Alcuni controlli dei test GPU (nessun messaggio del debug layer)
valgono solo dove il debug layer di Direct3D è presente (build Debug con gli SDK layers).

## Mesh statiche e OBJ (0.10)

**Due fasi separate.** *Fase CPU* (`HollowCore`, senza Direct3D, SDL né API di Windows, quindi
testabile senza GPU): `LoadModelData` legge l'OBJ e le librerie MTL tramite l'`AssetResolver`, le
analizza (`ParseObj`, `ParseMtl`) e restituisce un `ModelData` con le parti (ognuna un `MeshData`
già validato), i materiali, i limiti e gli avvisi. *Fase GPU* (`HollowEngine`):
`AssetManager::LoadModel` carica le texture e crea buffer, mesh e materiali **solo dopo** che
l'intera fase CPU è riuscita, quindi un file errato non lascia nessuno stato GPU parziale (un
test lo verifica contando le risorse vive e le righe del log). Il Game non conosce il parser:
chiede `LoadModelOrFallback("Models/hollow_obelisk.obj")` e riceve un `ModelHandle`.

**Formato.** Solo **Wavefront OBJ**, con librerie **MTL**. L'estensione deve essere `.obj` (anche
`.OBJ`); ogni altra dà `ErrorCode::Unsupported` e il formato non viene indovinato dal contenuto.
Il testo può avere fine riga `\n`, `\r\n` o `\r`, un BOM UTF-8 iniziale, spazi e tab in qualsiasi
numero, commenti `#` e righe continuate con `\` finale. Istruzioni lette:

| Istruzione | Effetto |
|---|---|
| `v x y z` / `v x y z w` / `v x y z r g b` | posizione; `w` e i colori sono ignorati e segnalati |
| `vt u [v [w]]` | coordinate texture; `v` mancante = 0, `w` ignorata |
| `vn x y z` | normale di qualsiasi lunghezza (normalizzata); lunghezza zero = nessuna normale |
| `f` | poligono con 3 o più angoli, ognuno `v`, `v/vt`, `v//vn` o `v/vt/vn` |
| `o nome`, `g nome` | inizia una nuova parte (il resto della riga è il nome) |
| `usemtl nome` | materiale delle facce seguenti |
| `mtllib file [file ...]` | librerie di materiali (al massimo 64, i duplicati sono ignorati) |
| `s ...` | accettata ma non applicata: i gruppi di smoothing non vengono usati |

Ogni altra istruzione (`l`, `p`, `curv`, `surf`, `vp`, ...) è **ignorata e riportata** negli avvisi, una
volta per istruzione, con il conteggio e la prima riga.

**Convenzioni dell'importazione.**

- OBJ è destrorso con facce anteriori antiorarie; il motore è mancino con facce anteriori
  orarie. Lo Z di posizioni e normali viene **negato** e l'ordine di ogni triangolo **invertito**:
  il modello non risulta specchiato (un testo resta leggibile), le facce anteriori restano
  anteriori e le normali puntano verso l'esterno.
- La coordinata V è capovolta (`v' = 1 − v`): l'origine di OBJ è in basso a sinistra
  dell'immagine, quella del motore in alto a sinistra.
- I poligoni con più di tre angoli sono triangolati **a ventaglio dal primo angolo**, esatto per
  poligoni convessi e planari. Un poligono concavo o non planare è segnalato negli avvisi e può
  essere disegnato in modo errato: non viene corretto.
- Gli indici partono da 1; quelli negativi contano all'indietro dall'ultimo elemento definito
  *prima* della faccia (−1 è il più recente). Zero e indici fuori range sono errori che nominano la riga.
- Normali mancanti (o di lunghezza zero): il vertice riceve la normale piatta del triangolo. I
  gruppi di smoothing sono ignorati e non si deducono normali lisce, quindi un modello senza `vn` appare
  sfaccettato (avviso). UV mancanti: (0, 0) (avviso).
- I triangoli senza area sono scartati e segnalati: angoli collineari o coincidenti, ma anche un ago
  sottilissimo i cui primi due lati formano un angolo con seno minore di 1e-10 (la sua normale piatta
  sarebbe solo rumore di arrotondamento); una lastra sottile ma reale, per esempio con seno 1e-9,
  resta. Un file che non produce nessun triangolo è un errore.
- I vertici identici (stessa posizione, UV e normale, confronto sui bit con −0 uguale a +0) sono
  memorizzati una sola volta per parte; gli indici sono sempre `uint32_t`, quindi una parte può
  superare i 65535 vertici.
- **Parti.** Le facce sono raggruppate per coppia (ultimo `o`/`g`, ultimo `usemtl`); una parte nasce
  con la sua prima faccia, le facce successive con la stessa coppia vi si aggiungono ovunque
  compaiano nel file, e le parti escono nell'ordine della prima comparsa. Le facce prima di
  qualunque `o`/`g` formano la parte senza nome; una parte senza triangoli utilizzabili è
  scartata. Un modello con più oggetti diventa quindi più `ModelPart`, ognuna con la propria mesh e il
  proprio materiale.

**Materiali MTL.** Si usano soltanto `newmtl`, `Kd` (colore base, valori sRGB in [0, 1]; un solo
valore vale per tutti e tre i canali) e `map_Kd` (texture albedo; le opzioni come `-s`, `-o`,
`-clamp` sono saltate per trovare il nome del file ma non hanno effetto e sono segnalate). Ogni
altra proprietà (`Ka`, `Ks`, `Ke`, `Ns`, `Ni`, `d`, `Tr`, `Tf`, `illum`, mappe bump, displacement
e decal, estensioni PBR) è **ignorata e riportata** una volta per proprietà, con il conteggio:
nessuna viene scartata in silenzio. Un `Kd` oltre 1 è limitato a 1 (avviso), uno negativo o non
finito invalida l'istruzione (avviso, il materiale conserva il valore predefinito); un nome di
materiale duplicato mantiene la prima definizione. Il materiale predefinito `default`
(`Kd 0,8 0,8 0,8`, nessuna texture) è usato per le parti senza `usemtl` e per quelle il cui
materiale non è definito in nessuna libreria (avviso). Le librerie si cercano relative alla cartella
dell'OBJ e vince la prima che definisce il nome; un `map_Kd` è relativo alla cartella della libreria che
lo definisce (`../Textures/hollow_stone.png` funziona) e non può uscire dalla radice degli asset.
Problemi con i materiali **non fanno mai fallire il caricamento** (è la geometria a rendere un
modello): una libreria mancante, illeggibile o non valida dà un avviso e il materiale predefinito;
una texture che non si carica viene sostituita dalla texture di ripiego (a scacchi magenta/nero) con
`[WARN] Model '...': the texture '...' of material '...' could not be loaded; the fallback texture
is shown.`, oltre all'errore del caricamento della texture, scritto una sola volta. Il colore
speculare non viene da MTL: lo sceglie il chiamante con `ModelOptions::specular` (predefinito: opaco).

**Errori e robustezza.** Il caricamento fallisce, con un messaggio che nomina il file e, per il testo,
la riga, se: l'estensione non è `.obj` (`Unsupported`); il file manca, è una cartella o non è
leggibile (`NotFound`, `IoError`); contiene dati binari o UTF-16 (byte NUL) o è vuoto; ha numeri
malformati o non finiti, un numero errato di operandi, indici zero o fuori range, facce con meno di
tre angoli o nessun triangolo utilizzabile (`CorruptData`); supera un limite (`ResourceLimit`).
Nessun dato errato lancia un'eccezione e la validazione dei buffer precede la creazione di
qualunque risorsa Direct3D. I test comprendono file danneggiati a caso (fuzz), flussi casuali di
istruzioni e proprietà (orientamento dei poligoni in piani qualsiasi, indici relativi e assoluti
equivalenti, fine riga e spazi che non cambiano il modello) e girano anche sotto ASan/UBSan.

**Limiti numerici.** File OBJ 256 MiB, file MTL 16 MiB; 4.000.000 posizioni (e altrettante `vt` e
`vn`); 1024 angoli per faccia; 4096 parti; 2.000.000 vertici per parte e 12.000.000 indici (4.000.000
triangoli) per mesh; 4096 materiali per libreria; 64 librerie per file; 64 avvisi (gli ulteriori sono
contati e riassunti da una riga finale). Un limite superato è un errore `ResourceLimit`.

**Modello e disegno.** Un `Model` è immutabile e condiviso (`ModelHandle`): per ogni parte ha nome,
`MeshHandle`, `MaterialHandle` e limiti nello spazio del modello, più i limiti dell'insieme.
`Model::AppendRenderItems(world, items)` aggiunge un `RenderItem` per parte con la **stessa** world
(le parti di un OBJ condividono lo spazio del modello) e non tocca la GPU: il Game costruisce
la lista una volta e poi modifica soltanto le world che cambiano, senza allocazioni per frame.
`Model::Create` rifiuta un modello senza parti, una parte senza mesh o materiale e limiti non
finiti. Il materiale delle parti nasce da `Kd` e `map_Kd` con il campionamento e lo speculare di
`ModelOptions`; le parti con lo stesso materiale MTL condividono lo stesso `MaterialHandle`
e le texture sono condivise con il resto della cache.

**Condivisione e cache.** La chiave di un modello è il percorso normalizzato più le opzioni
(speculare e campionamento): lo stesso file richiesto due volte, anche con grafie diverse del
percorso, dà lo stesso `ModelHandle`; opzioni diverse danno modelli distinti, con mesh e materiali
propri ma texture condivise. Come per le texture la cache tiene riferimenti deboli: il modello vive
finché esiste un handle (`LiveModelCount`) e `PruneReleasedAssets()` elimina le voci scadute. Un
fallimento non viene messo in cache ed è scritto nel log **una sola volta**
(`[ERROR] Asset load failed: ...`); dopo un caricamento riuscito la memoria del fallimento è azzerata,
quindi se il file si rompe di nuovo l'errore compare di nuovo. Gli avvisi del modello
(`[WARN] Model '...': ...`) sono scritti al caricamento, insieme a una riga di riepilogo
(`Model loaded: ... (4 parts, 88 vertices, 42 triangles, 2 materials).`).

**Modello di ripiego.** `LoadModelOrFallback` non fallisce per dati errati: dopo aver riportato
l'errore restituisce `FallbackModel()`, un box 1×1×1 con la base su y = 0 e centrato su x e z,
rivestito dalla texture a scacchi magenta/nero, volutamente evidente. È creato al primo uso e poi
condiviso.

**API.** `ParseObj(testo, opzioni)` e `ParseMtl(testo, limiti)` (testo → dati, senza file né GPU);
`LoadModelData(resolver, percorso, opzioni)` (file → `ModelData`); `ValidateMeshData`,
`ComputeBounds`, `Union` e `MakeBoxMeshData` (`MeshData.h`); `D3D11Renderer::CreateMesh(const
MeshData&)` (valida e carica una mesh indexed immutabile; `std::invalid_argument` con il
motivo se i dati non vanno bene); `Model::Create`, `Model::Parts`, `Model::Bounds`,
`Model::AppendRenderItems`; `AssetManager::LoadModel`, `LoadModelOrFallback`, `FallbackModel`,
`LiveModelCount`, `PruneReleasedAssets`.

**Asset della demo.** `Assets/Models/hollow_obelisk.obj` e `.mtl`: un obelisco a gradoni alto
3,9 m, originale, generato da `Tools/generate_assets.py`. Ha quattro parti chiuse (basamento, gradino,
fusto rastremato e punta piramidale), due materiali (`obelisk_stone` e `obelisk_capstone`, con la tinta
calda della punta) e la texture `hollow_stone.png` (una ripetizione per metro). Origine al centro
della base, unità in metri; il Game lo appoggia sul piano in (3, 0, 5) con rotazione Y di −0,5 rad.

**Limiti della 0.10.** Solo OBJ/MTL (nessun glTF o FBX); solo mesh statiche: nessuno scheletro,
animazione, morph target, LOD, trasformazione per parte, gerarchia o instancing; nessuna normal map
né altre mappe oltre a `map_Kd` (le altre sono ignorate e segnalate); nessun colore speculare da
MTL; nessuna normale liscia dedotta (niente gruppi di smoothing, un modello senza `vn` appare
sfaccettato); triangolazione a ventaglio errata per poligoni concavi o non planari (segnalati, non
corretti); niente superfici curve, linee, punti né tangenti; coordinate texture 3D (`w`) ignorate;
nessun caricamento asincrono né hot reload; l'OBJ e le sue texture sono letti per intero in memoria.

## Scena ed entità (0.11)

**Che cos'è.** Un contenitore piccolo, non un ECS: un'entità è una trasformazione, una coppia
facoltativa mesh + materiale, un flag di attivazione e il suo posto in un albero padre/figli.
`Scene` vive in `HollowCore` (`Engine/World/Scene.h`, `Transform.h`): non conosce Direct3D né SDL
(conserva solo gli handle di rendering di `RenderHandles.h`) e i suoi test girano senza GPU. Il
renderer non conosce la scena, e la fisica della 0.12 terrà i propri dati per entità, chiavi
`EntityId`, chiedendo le trasformazioni alla scena: nessuna dipendenza circolare tra rendering,
scena e fisica.

**Identificatori.** `EntityId` è `{indice, generazione}`. Distruggere un'entità incrementa la
generazione del suo slot e rimette lo slot nella lista libera; ogni chiamata della scena confronta
la generazione, quindi un id rimasto in giro dopo la distruzione risponde `NotFound` e **non può mai
agire sull'entità che riusa lo slot** (un test lo verifica sia con una sequenza scritta a mano sia
con 4000 operazioni pseudo-casuali confrontate con un modello di riferimento). La generazione 0
non è mai usata da un'entità viva: l'id predefinito è l'id nullo (`kNullEntity`), anche padre delle
radici. Uno slot la cui generazione arriverebbe a 2³²−1 viene **ritirato** invece di essere
riciclato, così un contatore che si riavvolge non può far rivivere un id antichissimo. La scena non
consegna mai puntatori né riferimenti alle sue entità, solo id e copie: far crescere, distruggere o
riusare gli slot non può lasciare nulla di pendente. Un id non porta il nome della scena che lo ha
emesso: passarlo a un'altra scena è un errore di programmazione.

**Errori.** Id obsoleto o nullo, trasformazione non valida, ciclo nella gerarchia, limiti superati
si riportano con `Result` (`NotFound`, `InvalidArgument`, `OutOfRange`, `ResourceLimit`) e lasciano
la scena invariata. Al massimo `Scene::kMaxEntities` (1 048 576) entità vive.

**Trasformazione.** `Transform` = posizione, rotazione (quaternione, `RotationAroundY` per il caso
comune) e scala per asse, relative al padre. Convenzione DirectXMath a vettore riga, come il
renderer: matrice locale `S * R * T` (prima la scala nei propri assi, poi la rotazione, poi la
traslazione) e world = `locale * world del padre`. Valori ammessi: tutto finito; |posizione| ≤ 10⁷;
scala per asse in [10⁻⁴, 10⁴]; quaternione non nullo (se non è unitario viene normalizzato). La
**scala negativa non è supportata** (una mesh specchiata inverte l'avvolgimento e verrebbe
eliminata dal culling), e non è supportata nemmeno scala nulla. Con un padre a scala non uniforme e
un figlio ruotato la matrice composta contiene uno shear: viene tenuta come matrice (mai riscomposta
in posizione/rotazione/scala) e la matrice delle normali del renderer (inversa trasposta) mantiene
corretta l'illuminazione. Tutte le validazioni avvengono **prima** di cambiare lo stato:
`SetTransform`/`SetPosition` con valori non validi lasciano l'entità com'era.

**Gerarchia.** `Create` accetta un padre; `SetParent(id, padre)` lo cambia (padre nullo = radice).
Regole: un'entità non è padre di sé stessa né di un proprio antenato (`InvalidArgument`, stato
invariato); al massimo `Scene::kMaxHierarchyDepth` (32) livelli sotto una radice, controllato anche
per l'intero sottoalbero che si sposta (`OutOfRange`); `SetParent` conserva la trasformazione
**locale** (non compensa per mantenere la posizione nel mondo); **distruggere un padre distrugge
tutto il sottoalbero** e rende obsoleti i suoi id; un'entità è disegnata e visitata solo se è attiva
lei e lo sono tutti i suoi antenati (`IsActiveInHierarchy`), mentre il flag proprio (`IsActive`)
non viene toccato dall'attivazione del padre. Nulla è messo in cache: la world si compone a richiesta
risalendo la catena dei padri (al massimo 33 prodotti di matrici), quindi non esiste una matrice
"vecchia" che possa restare dietro a una modifica.

**Lista di rendering.** `BuildRenderItems()` riscrive nella scena la lista dei `RenderItem`: uno per
ogni entità attiva nella gerarchia che abbia una mesh, **in ordine di slot** (non di creazione, gli
slot vengono riusati), con la world corrente; materiale nullo = aspetto predefinito del renderer.
Mesh e materiali sono handle condivisi: più entità possono usare la stessa mesh, e la stessa mesh
può avere materiali diversi. La lista è riscritta sul posto: la capacità cresce solo (in modo
geometrico) quando il numero di entità vive supera ogni valore precedente, mai a ogni frame
(`RenderListCapacity`, verificato dai test con il puntatore dei dati). Un item la cui world non è
finita (scale estreme impilate in una gerarchia profonda) non viene disegnato ed è contato in
`SkippedItemCount`. Lo span restituito vale fino alla modifica successiva della scena.
`ForEachActive(visitatore)` visita le entità attive in ordine di slot; durante la visita si possono
leggere e modificare trasformazioni, attivazione e dati di rendering, mentre creare, distruggere o
riparentare restituisce `InvalidArgument` (così non si visita mai uno slot riciclato).

**Modelli.** `CreateModel(modello, trasformazione, padre)` crea una radice senza mesh che posiziona
il modello e un figlio per parte (trasformazioni locali identità): spostare, disattivare o distruggere
la radice sposta, nasconde o rimuove tutto il modello. Tutto o niente: se una parte non entra (limite
di profondità o di entità) la radice e le parti già create vengono rimosse.

**Ciclo per frame.** `Application::Run(update, prepare)` (principale, stesso thread di finestra e
D3D11), in quest'ordine a ogni frame: (1) eventi e input; (2) `update(dt)` fa avanzare il gioco
(scena, camera); (3) `prepare()` restituisce un `FrameView` con la lista da disegnare, le matrici e
le luci — letto di nuovo a ogni frame, quindi la lista può essere ricostruita o riallocata tra un
frame e l'altro; (4) il renderer disegna. L'overload precedente `Run(update, items, frame, lighting)`
resta, ma prende in prestito uno span fisso e non è adatto a una lista che può riallocarsi. Il
VSync e il pacing non sono cambiati.

**Nel Game.** `HollowGame` possiede una `Scene`; il costruttore crea il piano, i due cubi e
l'obelisco come entità (`CreateModel` per il modello) e `Update` sposta soltanto l'entità del cubo
che ruota. Aggiungere un oggetto costa una riga:

```cpp
Spawn(scene_, cubeMesh, polishedCrate, {2.0f, 0.75f, 0.0f});   // mesh e materiale condivisi
```

**API.** `EntityId`, `kNullEntity`, `EntityDesc`; `Scene::Create`, `CreateModel`, `Destroy`,
`IsAlive`, `Count`; `GetTransform`, `SetTransform`, `SetPosition`, `WorldMatrix`; `SetParent`,
`Parent`; `SetActive`, `IsActive`, `IsActiveInHierarchy`; `SetRender`, `SetMaterial`,
`BuildRenderItems`, `RenderListCapacity`, `SkippedItemCount`, `ForEachActive`; `Transform`,
`NormalizeTransform`, `LocalMatrix`, `RotationAroundY`, `IsFinite`; `FrameView` e
`Application::Run(update, prepare)`.

**Limiti della 0.11.** Nessun componente generico (solo trasformazione, mesh + materiale,
attivazione; i dati fisici della 0.12 vivranno fuori dalla scena); nessuna scala negativa né
specchiatura; nessuna cache delle matrici (costo O(profondità) per richiesta, al più 33 prodotti);
al massimo 32 livelli di gerarchia e 1 048 576 entità; ordine di rendering = ordine di slot (nessun
ordinamento per trasparenza, nessun culling del frustum, nessun batching o instancing: un draw per
item); nomi, tag, serializzazione, prefab e caricamento di scene da file non esistono; la scena è a
thread singolo; `SetParent` non preserva la posizione nel mondo; gli id non sono legati alla scena
che li ha emessi; la camera non è un'entità.

## Collisione e fisica (0.12)

**Che cos'è, e che cosa no.** Un sistema minimo e deterministico di collisione e corpi rigidi, scritto
da zero in `HollowCore` (`Engine/Physics/`, nessuna GPU, nessuna finestra, nessuna libreria esterna):
box allineati agli assi (AABB), corpi dinamici che cadono e scivolano contro collider **statici**, passo
fisso con accumulatore. **Non è un motore fisico generale**: niente collisione dinamico-contro-dinamico,
niente attrito né rimbalzo, niente rotazione dei corpi né scatole orientate (OBB), niente giunti né
collisione continua generale (c'è solo lo sweep per asse descritto sotto), niente collider diversi dal
box. Tutti i limiti sono elencati in fondo alla sezione.

**Box (`Aabb.h`).** `Aabb` = centro + semiestensioni, nello spazio dell'entità (collider scritto) o del
mondo (derivato). Valido se tutto è finito, |centro| ≤ 10⁷ e ogni semiestensione in [10⁻⁴, 10⁶]: uno
spessore **nullo o negativo è rifiutato** (un box senza volume non ha una risposta alla collisione
definibile; per un foglio si usa un box sottile). `Overlaps` è **stretto**: due box che si toccano per una
faccia, uno spigolo o un angolo *non* si sovrappongono (serve una penetrazione positiva su tutti e tre gli
assi). `WorldAabb(locale, world)` porta il box nello spazio mondo attraverso la matrice world
dell'entità (traslazione, scala, rotazione e shear, esatto: semiestensione_k = Σᵢ |Mᵢₖ| · semiestensioneᵢ):
**un collider ruotato si ingrandisce** (un quadrato ruotato di 45° diventa circa il 41 % più largo in x e
z) perché non esiste un box orientato; il box del mondo è il più piccolo box allineato agli assi che
contiene quello ruotato, e un test lo verifica su 300 matrici casuali (ogni spigolo dentro, e il box è
aderente).

**Componenti (`PhysicsWorld`).** I dati fisici stanno nel `PhysicsWorld`, indicizzati per `EntityId`:
la scena non ne sa nulla, e il sistema fisico guarda una sola `Scene` (che deve vivergli più a lungo).
Un'entità può avere (a) un **collider statico**: un box su un'entità qualsiasi della gerarchia, portato
dalla sua matrice world (se il Game sposta l'entità, il collider la segue; non spinge però i corpi: un
corpo in cui il collider si infila viene semplicemente spinto fuori al passo dopo), oppure (b) un **corpo
dinamico**: un'entità **radice** (senza padre) con un box, una massa, una velocità e una scala della
gravità. Non entrambi. I componenti delle entità distrutte nella scena vengono rimossi in
automatico (al successivo `Advance`, `Add*` o `Prune`), e un id obsoleto non corrisponde mai a un
componente, nemmeno quando lo slot è stato riusato da un'altra entità. Un collider o un corpo partecipa
solo se sono attivi sia il suo flag sia la sua entità (con tutti i suoi antenati).

**Chi possiede la trasformazione.** Per un corpo dinamico **la posizione è del sistema fisico**: tiene la
posizione autorevole e la scrive nella scena dopo ogni passo simulato. Il Game non deve spostare
quell'entità con `Scene::SetPosition`/`SetTransform`: la posizione verrebbe sovrascritta al passo
successivo (un test lo verifica). Per posizionare un corpo si usa `Teleport` (valida la posizione e la
scrive subito nella scena; la velocità resta), per muoverlo `SetVelocity` o `ApplyImpulse`
(velocità += impulso / massa: la massa ha **solo** questo effetto, perché i corpi collidono soltanto
con collider immobili). Rotazione e scala restano del Game: si leggono dalla scena a ogni passo e
dimensionano il box. Un corpo reparentato dopo la registrazione non può più possedere la sua posizione
nel mondo: viene spento e contato in `Stats().disabledBodies`, così come un corpo che esce dall'intervallo
di posizioni accettato dalla scena (caduta per ore nel vuoto). Valori accettati: massa finita in
(0, 10⁹], velocità finita con ogni componente ≤ 10⁴ m/s, scala della gravità finita in ±100, gravità del
mondo in ±1000 per componente.

**Il solver (`BodySolver.h`).** Una funzione pura (nessuno stato globale, nessun caso: la stessa
sequenza di ingressi dà gli stessi bit) che fa avanzare un box contro un insieme di box immobili. Per
ogni passo, in quest'ordine:

1. *Depenetrazione.* Ogni ostacolo che il corpo penetra di più di `kContactSkin` su tutti e tre gli assi
   lo spinge fuori lungo l'asse di **penetrazione minima**, verso il lato in cui sta il centro del corpo
   (a centri uguali verso +); a parità fra assi vince nell'ordine y, x, z (un corpo ugualmente
   affondato nel pavimento e in un muro esce dal pavimento). La componente di velocità diretta
   nell'ostacolo viene annullata. Fino a 4 passate su tutti gli ostacoli; se resta penetrazione
   (corpo incastrato fra ostacoli in disaccordo) `unresolved` è vero e il corpo resta dov'è
   (contato in `Stats().unresolvedPenetrations`).
2. *Eulero semi-implicito:* `v += a · dt`, poi `x += v · dt`.
3. *Movimento un asse alla volta, nell'ordine x, z, y*, ognuno come **sweep**: il corpo avanza finché
   tocca l'ostacolo più vicino davanti a sé (uno la cui proiezione si sovrappone a quella del corpo di più
   di `kContactSkin` sugli altri due assi) e si ferma lì. La velocità dell'asse bloccato diventa zero
   (urto anelastico: niente rimbalzo né attrito), e un corpo bloccato mentre scende su y è `grounded`.
   Con più ostacoli sulla traiettoria vince il più vicino su quell'asse, **qualunque sia l'ordine** in
   lista.

Poiché ogni movimento per asse è uno sweep contro tutti gli ostacoli, **un corpo non attraversa mai un
box statico, qualunque sia la sua velocità** (provato con 600 m/s contro un muro di 10 cm e a
10 000 m/s verso il pavimento). `grounded` significa «è stato bloccato mentre scendeva nell'ultimo passo»:
un corpo fermo su una superficie **senza gravità** non è grounded perché niente lo preme, e uno che urta il
soffitto non lo è. Il movimento in diagonale non è un'unica ricerca continua: i tre assi si muovono in
sequenza, quindi contro un angolo il corpo scivola lungo la faccia colpita per ultima (e uno che sfiora
uno spigolo convesso può finire da una parte o dall'altra a seconda dell'ordine fisso degli assi: x
prima di z prima di y, fissato da un test).

**Tolleranza di contatto.** `kContactSkin` = 10⁻⁴ unità. Due box più vicini di così, o sovrapposti di
meno, sono «a contatto»: evita il tremolio dovuto al rumore degli `float` su un corpo in quiete. Un
corpo fermo su una superficie sta quindi alla quota della superficie più la sua semiestensione **entro
10⁻⁴**. Il test sul mondo della demo lo prova: dopo l'atterraggio ogni corpo resta immobile per 8
secondi senza variare di più di 10⁻⁵ in nessun asse, senza oscillare né affondare.

**Passo fisso (`FixedStepAccumulator`).** `PhysicsWorld::Advance(tempo del frame)` somma il tempo reale
**così com'è** (mai ridotto né falsificato), concede un passo di `fixedStepSeconds` (1/60 s di
default) finché l'accumulatore ne contiene uno, **al massimo `maxStepsPerFrame` per frame** (5 di
default) e porta il resto frazionario al frame dopo. **Politica per l'eccesso:** i passi interi che non
ci stanno vengono **scartati** (la simulazione resta indietro rispetto al tempo reale invece di
inseguirlo in un frame sempre più lungo), la durata scartata è restituita in `AdvanceReport` e
accumulata in `Stats()`, e il Game la scrive nel log come avviso. Nessun ciclo dipende dal tempo
trascorso: al massimo `maxStepsPerFrame` iterazioni, qualunque sia l'ingresso (provato con 10⁹ s).
Tempi negativi, non finiti o assurdi sono rifiutati senza cambiare nulla. Il numero di passi di una
sequenza di frame non dipende da come il tempo è suddiviso (test con frazioni binarie esatte: uno, 64 e
256 frame danno lo stesso stato bit per bit). Il rendering legge l'ultimo stato e non interpola tra i
passi.

**Ordine di un frame nel Game.** Eventi e input → logica (camera, rotazione del cubo) → `Advance` della
fisica (0..N passi fissi, ognuno scrive le posizioni dei corpi nella scena) → matrici della camera →
`BuildRenderItems` → disegno. Tutto sul thread principale.

**La demo** (`Game/DemoWorld.h`: la tabella `kParts`, condivisa tra Game e test, così i test provano il
mondo che vede il giocatore). Cinque corpi e quattro oggetti fissi; ogni 8 secondi i corpi tornano alla
posizione iniziale e ricadono:

| Parte | Collider | Dove parte | Dove si ferma (centro) |
|---|---|---|---|
| terreno | statico, faccia superiore a y = 0 (la superficie del piano visibile) | – | – |
| cassa centrale | statico, 1,5 m di lato, faccia superiore a y = 1,5 | – | – |
| piattaforma solida | statico, 1,8 × 0,3 × 1,8 m, a (−2,2; 0,15; 1,0) | – | – |
| piattaforma fantasma | **nessuno** (stessa forma e dimensione, tinta rossastra) | – | – |
| corpo sulla cassa | dinamico, cubo da 0,6 m | (0,2; 6; 0,1) | y = **1,8** (sopra la cassa) |
| corpo sulla piattaforma solida | dinamico | (−2,2; 5; 1,0) | y = **0,6** (sopra la piattaforma) |
| corpo sopra la piattaforma fantasma | dinamico | (2,2; 5; 1,0) | y = **0,3** (a terra, *dentro* la piattaforma) |
| corpo a terra | dinamico | (0; 7; −2) | y = **0,3** |
| corpo che scivola | dinamico, velocità (0; 0; 2) m/s | (−1,6; 0,3; −2,0) | z = **−0,2** (fermo contro la faccia vicina della piattaforma solida, che sta a z = 0,1) |

Le quote sono quelle all'equilibrio, tutte entro la tolleranza di contatto (10⁻⁴); a 60 passi al
secondo l'ultimo corpo arriva a riposo in meno di 2 secondi. **La piattaforma fantasma è la
dimostrazione della differenza fra collisione e compenetrazione grafica:** è disegnata come quella solida,
ma il corpo che le cade sopra la attraversa e finisce a terra, con 0,3 m del suo cubo dentro (e fuori) la
piattaforma; il test `DemoShowsCollisionAgainstGraphicInterpenetration` lo misura con i box del mondo. Il
cubo che gira e l'obelisco sono solo grafici (un cubo che ruota richiederebbe un box orientato). La camera
non collide e WASD, mouse, Space e Ctrl funzionano come prima.

**API.** `Aabb`, `ValidateAabb`, `Penetration`, `Overlaps`, `WorldAabb`; `BodyMotion`, `Depenetrate`,
`StepBody`, `kContactSkin`; `FixedStepAccumulator`; `PhysicsSettings`, `DynamicBodyDesc`, `BodyState`,
`AdvanceReport`, `PhysicsStats`; `PhysicsWorld::AddStaticCollider`, `AddDynamicBody`, `Remove`,
`Contains`, `GetBody`, `SetVelocity`, `ApplyImpulse`, `Teleport`, `SetActive`, `Advance`, `Prune`,
`StaticColliderCount`, `DynamicBodyCount`, `Stats`, `Settings`; per la demo `demo::kParts`, `SpawnPart`,
`AttachPhysics`, `RestartBody`.

**Limiti della 0.12.** Solo collider AABB (nessuna sfera, capsula o mesh); nessuna rotazione del collider
(un collider ruotato si ingrandisce, vedi sopra); **i corpi dinamici non collidono fra loro** (si
attraversano; un test lo documenta); i collider statici non spingono i corpi e non sono continui (uno che
si sposta in un corpo lo penetra per un passo, poi il corpo viene spinto fuori); nessun attrito, rimbalzo,
rotazione, forza continua (solo impulsi), trigger, filtro per livello o raycast; la collisione è continua
solo come sweep per asse contro i box statici, non per un movimento diagonale generale, e le collisioni
simultanee si risolvono asse per asse (il più vicino vince, ma contro un angolo l'esito dipende
dall'ordine fisso x, z, y); un corpo che parte incastrato fra ostacoli in disaccordo (più di 4 passate) resta
dov'è ed è contato come irrisolto; un corpo senza gravità fermo su una superficie non è `grounded`; il
rendering non interpola tra i passi fissi (con VSync e schermi che non sono multipli di 60 Hz il moto può
mostrare un lieve scatto); i corpi sono radici (nessuna gerarchia di corpi); nessun thread (tutto sul
thread principale); `float` a precisione singola: lontano dall'origine (migliaia di unità) la tolleranza di
contatto fisso 10⁻⁴ si avvicina alla risoluzione dei numeri.

## Scena e controlli

Dalla 0.11 la scena è costruita con le entità (vedi «Scena ed entità (0.11)»): ogni oggetto sotto
è un'entità di `Scene`, e la lista di rendering viene generata dalla scena a ogni frame. Dalla 0.12 la
cassa centrale, il terreno e una piattaforma sono anche **collider statici**, cinque cubi azzurri sono
**corpi dinamici** che cadono e scivolano ogni 8 secondi (vedi «Collisione e fisica (0.12)») e una
seconda piattaforma, rossastra, è graficamente identica alla prima ma **senza collider**; il cubo che gira
e l'obelisco restano solo grafici.
La scena contiene un piano indexed 100×100 unità con la texture di pavimentazione
`hollow_ground.png`, due cubi che condividono la stessa mesh e la texture della cassa
(`hollow_crate.png`) — centrale a (0, 0.75, 0) e animato a (-3, 0.75, 3) — e, dalla 0.10, un
**obelisco** importato a runtime da `Assets/Models/hollow_obelisk.obj`, appoggiato sul piano in
(3, 0, 5) con rotazione Y di −0,5 rad al posto del cubo scalato delle versioni precedenti. Dalla
0.09 la scena è illuminata (vedi sopra) e i materiali procedurali sono tre: piano quasi opaco, cassa
"lucida" per il cubo centrale (speculare 0,7, shininess 64) e cassa opaca per il cubo animato
(speculare 0,12, shininess 8); i due materiali dell'obelisco (pietra e punta calda) hanno una
lieve lucentezza (speculare 0,15, shininess 16) scelta dal Game con `ModelOptions`. La Camera parte da
(0, 1.5, -4), guarda lungo +Z e usa la prospettiva della 0.04. I cubi conservano una leggera tinta per
faccia nel colore dei vertici, che moltiplica la texture della cassa (ogni faccia resta
riconoscibile e la texture leggibile). I controlli sono:

- **W/S** avanti/indietro, **A/D** strafe sinistra/destra;
- **Space/Ctrl sinistro** salita/discesa;
- mouse relativo per yaw e pitch, con pitch limitato per evitare il flip;
- **Escape**, chiusura finestra o Alt+F4 terminano il loop.

La tastiera è letta come stato persistente dopo il pump degli eventi, quindi il
movimento è continuo e non dipende dal numero di eventi key-down ricevuti. Solo il cubo
animato ruota (il Game cambia solo la rotazione della sua entità); ogni entità ha una
trasformazione propria e il piano resta statico. Se un file texture manca o è corrotto, l'oggetto appare a scacchi magenta/nero
e l'errore compare una volta nel log; se manca o è corrotto il file dell'obelisco, al suo posto
appare un box a scacchi magenta/nero (sempre con l'errore nel log). Non sono ancora presenti
NPC, veicoli, multiplayer, inventario, streaming o terreno procedurale, e la camera non collide.

Riferimenti ufficiali dell'integrazione:
[handle nativo SDL](https://wiki.libsdl.org/SDL3/SDL_GetWindowProperties),
[CreateSwapChainForHwnd](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgifactory2-createswapchainforhwnd),
[ResizeBuffers](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-resizebuffers),
[Present](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present).

Per la 0.04: [proiezione prospettica DirectXMath](https://learn.microsoft.com/en-us/windows/win32/api/directxmath/nf-directxmath-xmmatrixperspectivefovlh),
[matrici HLSL](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-per-component-math),
[depth buffer DirectX 11](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-depth-stencil).

## Configurazione e compilazione su questa macchina

Apri PowerShell e usa questi comandi esatti. La modifica al PATH vale soltanto per
questa sessione di terminale:

```powershell
Set-Location 'D:\Andrea\Lavoro\Ash Valley\HollowEngine'
$taskCmakeBin = Join-Path (Get-Location) '.tools\cmake-4.4.4-windows-x86_64\bin'
$env:Path = "$taskCmakeBin;$env:Path"
cmake --version

cmake --preset vs2026 '-DCMAKE_SYSTEM_VERSION=10.0.26100.0'
cmake --build --preset vs2026-debug --parallel 4
cmake --build --preset vs2026-release --parallel 4
```

È selezionato Windows SDK **10.0.26100.0**, completo su questa macchina. La directory
SDK 10.0.28000.0 presente non contiene tutti i file necessari. Le virgolette
nell'argomento `-D` evitano interpretazioni del valore da parte di PowerShell.
I preset selezionano x64 e una cartella di build distinta per ogni versione di VS.
La configurazione stampa il percorso FXC scelto; su questo PC proviene dall'SDK
10.0.26100.0.

## Configurazione su un'altra macchina

Dopo aver installato i requisiti e aggiunto CMake al PATH, apri PowerShell nella
cartella `HollowEngine`. Per Visual Studio 2026:

```powershell
cmake --preset vs2026
cmake --build --preset vs2026-debug --parallel 4
cmake --build --preset vs2026-release --parallel 4
```

Per Visual Studio 2022:

```powershell
cmake --preset vs2022
cmake --build --preset vs2022-debug --parallel 4
cmake --build --preset vs2022-release --parallel 4
```

Comandi equivalenti senza preset, per VS 2026:

```powershell
cmake -S . -B build/vs2026 -G 'Visual Studio 18 2026' -A x64
cmake --build build/vs2026 --config Debug --parallel 4
cmake --build build/vs2026 --config Release --parallel 4
```

Visual Studio gestisce entrambe le configurazioni nella stessa cartella: usa
`--config Debug`/`Release`, non `CMAKE_BUILD_TYPE`. Per omettere gli eseguibili di
test aggiungi `-DBUILD_TESTING=OFF` alla configurazione.

Se l'SDK è installato in un percorso personalizzato, indica esplicitamente FXC
alla configurazione. Esempio PowerShell per il percorso standard dell'SDK scelto:

```powershell
cmake --preset vs2026 '-DCMAKE_SYSTEM_VERSION=10.0.26100.0' '-DHOLLOW_FXC:FILEPATH=C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe'
```

Mantieni tra virgolette l'intero argomento `-DHOLLOW_FXC:FILEPATH=...` quando il
percorso contiene spazi. L'override deve puntare a un eseguibile FXC esistente.

## Esecuzione

Da PowerShell nella cartella del progetto, scegli Debug oppure Release:

```powershell
& '.\build\vs2026\bin\Debug\HollowGame.exe'
```

```powershell
& '.\build\vs2026\bin\Release\HollowGame.exe'
```

Per VS 2022 sostituisci `vs2026` con `vs2022`. Puoi anche usare Esplora file.
`SDL3.dll` viene copiata accanto all'eseguibile: mantieni insieme i due file.

Comportamento atteso:

- Finestra ridimensionabile **Hollow Engine 0.12**, inizialmente 1280×720, con fondo
  verde scuro, piano, due cubi texturizzati e un obelisco di pietra con la punta calda, tutti
  illuminati (facce rivolte al sole più chiare, facce in ombra più scure, un riflesso sul cubo
  centrale); la Camera si controlla con tastiera e mouse.
- Console con messaggi `[INFO]`/`[ERROR]`, adapter DirectX e feature level, e circa
  ogni secondo frequenza degli update e delta time in millisecondi.
- La frequenza dei frame segue il VSync del display; non è più fissata dal limite
  software a circa 60 update/s della 0.01.
- Ridimensionamento, minimizzazione e ripristino conservano il rendering.
  La prospettiva mantiene le proporzioni del cubo al cambio del rapporto
  tra larghezza e altezza.
- **Escape**, chiusura della finestra o **Alt+F4** terminano il loop e rilasciano le
  risorse. Exit `0` in caso di successo, `1` in caso di errore di avvio/runtime.

Per conservare i log (il logger usa `std::clog`, quindi stderr):

```powershell
& '.\build\vs2026\bin\Debug\HollowGame.exe' 2> HollowEngine.log
```

In Visual Studio 2026 apri `build/vs2026/HollowEngine.slnx`, seleziona **HollowGame**
come progetto di avvio se necessario, scegli **Debug** o **Release** e premi **F5**.
Con VS 2022 apri la soluzione generata in `build/vs2022`, normalmente
`HollowEngine.sln`. Puoi anche aprire le sorgenti come cartella CMake nell'IDE.

## Verifica

I test richiedono un desktop Windows e una GPU compatibile (le suite solo CPU, `Hollow.AssetTests`,
`Hollow.GeometryTests`, `Hollow.ImageContainerTests`, `Hollow.LightingMathTests`, `Hollow.MeshTests`,
`Hollow.SceneTests` e `Hollow.PhysicsTests`, non ne hanno bisogno); creano brevemente vere finestre SDL e device DirectX 11:

```powershell
ctest --preset vs2026-debug
ctest --preset vs2026-release
```

Per VS 2022 usa `vs2022-debug`/`vs2022-release`. Senza preset:

```powershell
ctest --test-dir build/vs2026 -C Debug --output-on-failure
ctest --test-dir build/vs2026 -C Release --output-on-failure
```

`Hollow.RuntimeSmoke` verifica ciclo di vita, eventi quit/chiusura/Escape, filtro
di key repeat e finestre estranee, avanzamento del delta time e conservazione dei
frame lenti, callback vuota, dimensioni non valide, video driver non disponibile e
propagazione degli errori del Game; dalla 0.11 anche il contratto per frame di `Application::Run(update,
prepare)`: `update` e `prepare` si alternano una volta per frame con `update` per primo, una lista il cui
spazio viene liberato e riallocato a ogni frame viene riletta correttamente, l'overload a lista fissa
continua a funzionare, le callback vuote sono rifiutate e le eccezioni di `prepare` si propagano.

`Hollow.RendererSmoke` legge i pixel effettivi del render target GPU per verificare:

- index buffer `uint32_t`, mesh indexed e non-indexed, quad a quattro vertici e
  DrawIndexed reale;
- move dei buffer, mesh immutabili, validazione di conteggi e indici fuori range;
- più RenderItem, mesh condivise, world indipendenti e cambio dell'ordine;
- depth tra oggetti distinti, clear depth tra frame e frame vuoto;
- cambio indexed/non-indexed nello stesso frame;
- resize 640×480, 1024×576, 800×600 e 640×480;
- rifiuto di item senza mesh, readback GPU, hide/show e rilascio RAII.

La lettura avviene prima di `Present`, che può scartare il contenuto dei buffer
flip; le risorse staging appartengono soltanto al test. La riuscita della
presentazione tramite l'API pubblica viene verificata separatamente nello stesso
test. Queste letture non campionano il risultato finale del compositore desktop.
Se Windows non espone lo stato minimizzato richiesto, quel singolo controllo è
indicato come `SKIP`. I controlli sono attivi anche in Release.

Dalla 0.08 esistono quattro suite aggiuntive, con un harness minimo condiviso
(`Tests/TestSupport.h`, un caso fallito non nasconde gli altri; un argomento filtra i
casi per nome, ad esempio `HollowAssetTests.exe Mip`):

- `Hollow.AssetTests` (solo CPU, nessuna finestra): `Result`, coerenza fra versione
  CMake e `kEngineVersion`, normalizzazione e rifiuto dei percorsi asset, risolutore
  indipendente dalla directory di lavoro, cache (condivisione, scadenza, prune), limiti
  e overflow delle immagini, funzioni sRGB e mip chain (conteggi, layout, medie esatte in
  spazio lineare, dimensioni dispari, scacchiera → grigio 188).
- `Hollow.GeometryTests` (solo CPU): ogni faccia del cubo è avvolta verso l'esterno con UV
  diritte e non specchiate, 12 triangoli in uscita, piano orientato verso l'alto con
  ripetizione ogni 4 unità.
- `Hollow.ImageContainerTests` (solo CPU, provati anche sotto ASan/UBSan): CRC-32 contro valori
  pubblicati e contro un'implementazione bit a bit indipendente, anche in modo incrementale;
  PNG e JPEG completi (chunk ausiliari, più IDAT, JPEG progressivo, marcatori senza payload,
  byte di riempimento, byte dopo la fine) accettati; **ogni** troncamento di un PNG reale e di
  un JPEG reale rifiutato, e i troncamenti di un PNG da 28 KB nei punti critici; ogni singolo
  bit alterato nei chunk critici rifiutato e le alterazioni nei chunk ausiliari tollerate; ogni
  difetto strutturale (niente IEND/IDAT, IHDR sbagliato, lunghezze oltre il file o oltre 2³¹−1,
  tipo non valido, CRC sbagliato, JPEG senza EOI/SOF/SOS, segmenti con lunghezza assurda, un
  `FF D9` dentro un segmento) rifiutato con il motivo e l'offset; un chunk da 16 MiB; i dati
  non PNG/JPEG non giudicati.
- `Hollow.ImageLoaderTests` (WIC): pixel esatti di PNG e BMP, JPEG entro la tolleranza di
  compressione, grigio 8/16 bit, palette, dimensioni non potenza di due, decodifica da
  memoria identica a quella da file, formato dedotto dal contenuto e non dall'estensione,
  file mancanti, cartelle, vuoti, rumore, GIF non supportato, dimensioni dichiarate assurde
  (PNG completo con IHDR 40000×40000), COM bilanciato su thread senza COM, STA e MTA, e — dalla
  scoperta sul PC reale — file PNG/JPEG/BMP troncati in ~20 punti ciascuno (da file e da
  memoria, stesso codice d'errore; per PNG/JPEG il messaggio deve dire "truncated"), PNG con un
  byte alterato (il messaggio nomina il CRC-32), byte dopo la fine dell'immagine ignorati e file
  oltre il limite rifiutato senza leggerlo.
- `Hollow.TextureRenderTests` (GPU reale): texture PNG/BMP/JPEG e formati convertiti
  mostrati pixel per pixel su un quad (ogni pixel confrontato con il texel atteso),
  orientamento e alpha, Wrap e Clamp, filtro point/bilinear/trilinear/anisotropico in luce
  lineare, mip su una scacchiera minimizzata (188), texture sRGB e lineari, moltiplicazione
  vertice × base × texture, alpha, condivisione di una texture fra molti materiali senza
  nuove risorse GPU, binding rinnovati a ogni draw, durata delle risorse, texture
  "mancante", `AssetManager` (grafie multiple, opzioni, rilascio, errori una sola volta,
  file corrotti/non supportati/directory, nessuna radice, percorsi malformati), validazione
  di materiali e immagini, device estranei e tutte e sei le facce del cubo di produzione.

Dalla 0.09 esistono altre due suite:

- `Hollow.LightingMathTests` (solo CPU, 23 test): layout e intervallo delle normali dei vertici,
  layout dei constant buffer e confronto con i `cbuffer` degli shader HLSL, matrice delle
  normali (identità e rigidi, valori calcolati a mano con scala uniforme e non uniforme, 200
  matrici affini casuali con verifica di perpendicolarità e verso, convenzione a vettori
  riga con shear, specchiamenti, matrici singolari/non finite/denormali che danno la matrice
  nulla, scale estreme ma invertibili), posizione della camera da matrici view (identità,
  traslazione, 100 pose casuali della `Camera`), impacchettamento di `FrameConstants`
  (direzioni normalizzate e invertite anche per valori enormi o minuscoli, colori sRGB
  decodificati × intensità, luci inutilizzate ignorate anche se non valide) e validazione di
  luci, materiali e matrici (limiti accettati, ogni caso non valido, indice della luce citato).
- `Hollow.LightingRenderTests` (GPU reale, 29 test): ogni pixel è confrontato con un oracolo
  indipendente in doppia precisione (`Tests/LightingOracle.h`, scritto dalle formule, senza
  codice del motore). Coprono: frame di default identico ai colori scritti, ambiente, diffuso
  (sette angoli), colore e intensità, somma di più luci, solo le luci dichiarate, alpha non
  influenzato, normali non unitarie, interpolazione e rinormalizzazione per pixel, highlight
  Blinn-Phong con luce a specchio, colore dell'highlight dalla luce, nessun highlight senza
  superficie illuminata (anche con luce radente *dietro* la superficie) né con intensità 0,
  shininess, posizione della camera dalla view, uso della posizione world del pixel, scala
  non uniforme tramite inversa trasposta, rotazione della world, ripiego sulla normale piatta
  (zero, NaN, infinito, overflow, per triangolo, in prospettiva e in spazio world), materiali
  per item, assenza di "perdite" fra frame, rifiuto di luci/matrici non valide prima del
  disegno, validazione dei materiali e le sei facce dei cubi di produzione e il piano.

Dalla 0.10 esistono altre due suite:

- `Hollow.MeshTests` (solo CPU, 64 test, provata anche sotto ASan/UBSan): scanner di testo (righe,
  continuazioni, token e numeri rigorosi), validazione e limiti di `MeshData`, box con geometria
  esatta; parser OBJ (triangolo minimo nella convenzione del motore, mano e avvolgimento
  convertiti con modelli non specchiati, poligoni a ventaglio con orientamento mantenuto, ogni
  forma di angolo, indici negativi, indici e istruzioni errati con la riga nel messaggio, ogni
  layout di testo, parti per oggetto e materiale, vertici identici memorizzati una volta, normali
  generate e normalizzate, triangoli degeneri, istruzioni non supportate segnalate una volta,
  poligoni concavi, colori dei vertici, dati binari/UTF-16/vuoti, ogni limite, librerie in ordine,
  determinismo); parser MTL (Kd, texture, valori predefiniti, proprietà ignorate segnalate una
  volta, Kd fuori range, opzioni di `map_Kd`, duplicati, layout, binari e limiti); `LoadModelData`
  sulle fixture di `Tests/Fixtures/Models` (modello minimo, quad, cubo con libreria e texture,
  indici relativi, normali e UV mancanti, più oggetti con materiali propri, file non supportato,
  libreria o materiale mancante, texture non controllata a questo livello, degeneri, errori precisi,
  limiti di file e di parser, percorsi relativi alla cartella della libreria, la prima libreria
  vince, avvisi limitati, estensione in qualunque caso, ripetibilità); fuzz su file OBJ e MTL
  danneggiati e su flussi casuali di istruzioni (nessun crash e ogni successo è valido), proprietà
  su poligoni casuali, indici relativi/assoluti, fine riga e spazi; l'obelisco fornito è
  pulito, chiuso e rivolto verso l'esterno.
- `Hollow.ModelRenderTests` (GPU reale, 19 test): modelli importati disegnati e confrontati pixel per
  pixel con un quad costruito a mano e con l'oracolo di illuminazione indipendente
  (`Tests/LightingOracle.h`). Coprono: texture e `Kd` che si moltiplicano in luce lineare, un cubo
  OBJ con i colori delle facce in prospettiva, le normali importate che illuminano le facce giuste,
  un modello condiviso disegnato con più world, l'opzione speculare che arriva ai materiali e
  all'highlight, una griglia con più di 65535 vertici senza buchi, cache per percorso e opzioni,
  mesh, materiali e texture rilasciati con l'ultimo utente, file mancante riportato una volta e
  sostituito dal modello di ripiego, file malformati senza stato GPU residuo né log doppi, texture
  o libreria mancante che danno comunque un modello visibile, percorsi, opzioni e radice
  asset non validi rifiutati, il modello di ripiego documentato, l'obelisco fornito (struttura,
  sagoma, texture e tinta, normali e illuminazione), `CreateMesh` che valida prima di toccare la GPU e
  `Model::Create` che rifiuta le parti non disegnabili.

Dalla 0.11 esistono altre due suite:

- `Hollow.SceneTests` (solo CPU, 44 test): `Transform` (matrice `S * R * T` verificata a mano, quaternione
  normalizzato, ogni componente di posizione, scala e rotazione non valido rifiutato e i limiti
  accettati, `IsFinite` su tutte le 16 voci); identificatori (id nullo, obsoleto, fuori tabella,
  generazione errata, slot riciclato con id vecchio che resta morto, slot ritirato invece del
  riavvolgimento della generazione con un accesso di test, limite di entità); world di radice, figlio,
  tre livelli, rotazione del padre, scala non uniforme con shear; padre, cambio di padre, `SetParent`
  che conserva il locale, autoparentela e cicli rifiutati con stato invariato, limite di profondità
  anche per l'intero sottoalbero; distruzione del sottoalbero, dell'elemento centrale/di testa/di coda
  di una lista di fratelli in tutti i 24 ordini, rilascio degli handle di mesh e materiale; attivazione
  ereditata; `ForEachActive` in ordine di slot e blocco di creare/distruggere/riparentare durante la
  visita (anche dopo un'eccezione del visitatore e con visite annidate); lista di rendering (una voce per
  entità disegnabile, world composta, mesh condivise con materiali diversi, dati modificabili e
  rimovibili, aggiornamento e rimozione, memoria riusata tra i frame con il puntatore dei dati, crescita
  solo oltre il massimo, matrici non finite saltate e contate); `CreateModel` (radice più una parte per
  figlio, tutto o niente, limiti); e un test **a modello di riferimento** che esegue 4000 operazioni
  pseudo-casuali (creazione, distruzione di id vivi e obsoleti, cambio di padre, attivazione) accanto a
  un modello ingenuo e ne confronta ogni risposta. Le entità usano handle finti (la scena non li
  dereferenzia mai), quindi non serve nessuna GPU.
- `Hollow.SceneRenderTests` (GPU reale, 5 test): la lista generata dalla scena viene disegnata e
  confrontata pixel per pixel con una lista scritta a mano (matrici esplicite, nessuna scena) e con le
  impronte calcolate sulla CPU: due radici che condividono una mesh con materiali diversi, due figli di
  un nodo scalato, entità disattivate (anche ereditando dal padre), distrutte e spostate che
  spariscono o si spostano di esattamente 100 e 200 pixel, 400 entità con una mesh e quattro materiali,
  e un modello a due parti posizionato dalla scena che si disegna identico ai suoi `RenderItem`, con
  illuminazione e prospettiva. I quadrati hanno colore pieno e nessuna texture, quindi nessun pixel sta
  su un bordo di texel (la lezione della 0.10).

Dalla 0.12 esiste un'altra suite:

- `Hollow.PhysicsTests` (solo CPU, 63 test): `Aabb` (validazione di ogni asse e dei limiti inclusi, sovrapposizione
  stretta con tutti i contatti su faccia, spigolo e angolo che *non* si sovrappongono, `WorldAabb` con
  traslazione, scala, quarti di giro e un test su 300 matrici casuali che ogni spigolo trasformato sta dentro
  il box e che il box è aderente, l'ingrandimento di un collider ruotato); il solver (caduta libera contro
  la formula di Eulero semi-implicito, atterraggio e quiete per 1000 passi senza tremolio, appoggio su un
  ostacolo, muro che ferma solo l'asse bloccato, uscita da un bordo, **nessun attraversamento** di un muro
  di 10 cm a 600 m/s e del pavimento a 10 000 m/s, angolo interno, l'ostacolo più vicino vince in qualsiasi ordine
  della lista, contatto a filo che non blocca lo scivolamento, depenetrazione lungo l'asse minimo con
  spareggio y, x, z, velocità verso l'ostacolo rimossa e quella opposta conservata, una seconda passata
  necessaria con l'ordine sfavorevole, corpo incastrato segnalato, `grounded` solo se bloccato scendendo,
  ordine x, z, y, gravità su ogni asse, determinismo bit per bit); `FixedStepAccumulator` (passi interi e
  resto frazionario, ingressi non validi senza modificare lo stato, scarto dell'eccesso con conservazione
  del tempo, nessun ciclo più lungo del limite, risultato indipendente da come il tempo è suddiviso);
  `PhysicsWorld` (registrazione e validazione di ogni componente su ogni asse e ai limiti, un componente per
  entità, corpo che cade e si ferma con la scena che mostra esattamente la sua posizione, su un ostacolo,
  contro un muro, impulsi e scala della gravità, gravità configurabile, posizione posseduta dalla fisica
  mentre rotazione e scala restano della scena, collider che seguono le entità e la loro scala, flag di
  attivazione propri e della scena, distruzione di entità con componenti fisici e slot riusati subito
  dopo, rimozione di un solo componente, tempo del frame con limite di passi e scarto riportato, due
  esecuzioni identiche bit per bit, simulazione indipendente dalla suddivisione dei frame, corpi spenti se
  reparentati o fuori intervallo, corpi incastrati contati); e il mondo della demo (forma, quote di
  riposo documentate nel README entro la tolleranza di contatto e stabili per 8 secondi, differenza fra
  collisione e compenetrazione grafica misurata sui box, riavvio che ripete la stessa caduta).

Per salvare una cattura reale del render target del test, in formato PPM 800×600:

```powershell
& '.\build\vs2026\bin\Debug\HollowRendererSmoke.exe' --capture '.\build\vs2026\cube-debug.ppm'
```

Il test usa un fondo proprio, RGBA **(0.18, 0.28, 0.38, 1.0)**; la cattura quindi
mostra un fondo diverso da quello del Game. Non è una ricostruzione del cubo
generata fuori dal renderer.

**Cattura storica della 0.04**, dal render target del test di integrazione Release,
800×600, con il cubo nella posa iniziale del Game della 0.04: faccia anteriore
arancione, destra verde e superiore crema. Il fondo blu/grigio appartiene al test.
Il PNG è una conversione senza perdita del PPM letto dalla GPU, prima di
`Present`; non mostra la scena interattiva della 0.05:

![Cubo 3D della 0.04 nel test renderer](Docs/HollowEngine-0.04.png)

Verifiche storiche della **0.04**, eseguite il **7 ottobre 2026** con la toolchain
riportata in [PC_CHECK.md](PC_CHECK.md):

- Configurazione CMake e build x64 **Debug e Release riuscite**, senza warning
  C++ o shader; i due shader HLSL sono stati compilati con FXC.
- `Hollow.RuntimeSmoke` e `Hollow.RendererSmoke` passati: **2/2 test in Debug**
  (1,33 s) e **2/2 in Release** (1,30 s). Il log finale Release non contiene
  controlli `SKIP`.
- Cattura GPU Release salvata realmente con `--capture` in
  `Docs/HollowEngine-0.04.ppm`, 800×600, e convertita senza perdita nel PNG mostrato
  sopra. La cattura usa geometria e posa iniziale del Game: rotazione X **0,175
  rad**, Y **0,35 rad**, punto di vista **(0; 1,5; −4)**. Campioni RGB effettivi:
  **(255, 153, 38)** al centro, **(46, 71, 97)** sul fondo. Il PNG è stato anche
  ispezionato visivamente.
- `HollowGame.exe` avviato realmente in Debug e Release dalla cartella del
  progetto, quindi con directory di lavoro diversa da quella dell'eseguibile.
  Titolo **Hollow Engine 0.04**, vertex buffer di **36 vertici** creato;
  adapter **NVIDIA GeForce GTX 1080 Ti**, feature level **11.1**;
  debug layer attivo in Debug e disattivato in Release.
- Log sul display locale: **243,00 update/s** in Debug e **243,24 update/s** in
  Release, delta time **4,16 ms** con VSync. Sono misure di questo esempio minimo,
  non un benchmark del gioco futuro. I log sono in
  `build/vs2026/Game-Debug-0.04-normal.log` e
  `build/vs2026/Game-Release-0.04-normal.log`.
- Chiusura Windows con exit `0` in entrambe le configurazioni; ordine di rilascio
  confermato: renderer, finestra, SDL. Avvio con
  `SDL_VIDEO_DRIVER=hollow-invalid-driver`: log di errore e exit `1` confermati
  in Debug e Release.

Le verifiche delle 0.02 e 0.03 restano documentate in [PC_CHECK.md](PC_CHECK.md);
i rispettivi sorgenti sono conservati negli archivi dei milestone.
Non sono emersi errori di compilazione o runtime nelle prove finali. Non sono
stati indotti errori di rimozione del device o l'occlusione mediante
sovrapposizione di finestre.

## Verifica della 0.08

Prima delle modifiche il repository era al commit `f785306` (0.07), con l'albero di lavoro
pulito. Le verifiche qui sotto sono state eseguite il **18 ottobre 2026** in un ambiente di
sviluppo **Linux, non sul PC Windows di sviluppo**: CMake 3.28.3 + Ninja Multi-Config con
una toolchain MinGW-w64 (GCC 13, `-Wall -Wextra -Wshadow -Wconversion -Wsign-conversion`),
gli stessi `CMakeLists.txt` del repository, esecuzione sotto Wine 9.0 con X virtuale e
Mesa llvmpipe (Direct3D 11 tradotto da wined3d su OpenGL software) e gli shader compilati
dal compilatore HLSL di Wine invece che da FXC. È un controllo reale del codice e della
pipeline, ma **non equivale** a MSVC, a FXC, al runtime Direct3D di Windows o alla GTX 1080 Ti.

- Configurazione e build **Debug e Release** riuscite, senza errori e senza warning nel codice
  nuovo (GCC segnala soltanto warning già presenti in `RendererSmoke.cpp` e in
  `D3D11Renderer.cpp` riga 121, non toccati).
- Le sette eseguibili di test di allora passano in entrambe le configurazioni: `HollowAssetTests`
  26/26, `HollowGeometryTests` 3/3, `HollowImageLoaderTests` 15/15, `HollowTextureRenderTests`
  24/24, più `RuntimeSmoke`, `RendererSmoke` e `CameraInputSmoke`, invariati (conteggi precedenti
  alla correzione descritta più sotto, che ha aggiunto `HollowImageContainerTests` e tre test a
  `HollowImageLoaderTests`).
- Le due suite solo CPU (`HollowAssetTests`, `HollowGeometryTests`) passano anche compilate
  nativamente su Linux con **AddressSanitizer e UBSan**, senza segnalazioni.
- Controllo di sensibilità dei test: introdotti di proposito tre difetti (lo shader non
  ricodifica in sRGB, texture colore create come UNORM, coordinata U specchiata su una faccia
  del cubo), 8 test GPU e 1 test di geometria falliscono con messaggi mirati; ripristinato il
  codice, tornano tutti verdi.
- `HollowGame.exe` avviato per 9 secondi in Debug e Release sotto Wine: radice asset trovata
  accanto all'eseguibile, texture `hollow_ground.png` e `hollow_crate.png` caricate e
  nessuna riga `[ERROR]`. L'adapter nel log (una "GeForce GTX 470") è l'emulazione di
  wined3d, non la GPU reale. La schermata sotto, catturata dal display virtuale, è
  stata ispezionata: piano a lastre e casse di legno con rinforzo diagonale, orientate
  correttamente. È una cattura di rendering software nel container, non una cattura GPU
  dei test né del desktop del PC.

![Demo 0.08 (Wine + rendering software, container)](Docs/HollowEngine-0.08-wine.png)

**Non eseguito in questo ambiente**: build MSVC con il preset `vs2026`, compilazione degli shader
con FXC, `ctest` Debug e Release, avvio desktop con debug layer Direct3D e controllo interattivo
(WASD, mouse, ridimensionamento, focus). Il resto di questa sezione e la sezione della 0.09
riportano ciò che è stato eseguito poi sul PC.

**Differenza scoperta sul PC reale.** Sotto Wine il test `Decoder_RejectsTruncatedFiles`
passava perché il decoder PNG di Wine rifiuta i file troncati. Una verifica successiva sul PC
di sviluppo (Windows 11, WIC di sistema) lo faceva fallire: WIC decodifica senza errore un PNG
troncato in un'immagine nera. Una sonda con troncamenti in ~20 punti e byte alterati su PNG,
JPEG e BMP ha mostrato che PNG e JPEG troncati (e PNG con CRC sbagliato) sono accettati, mentre
i BMP troncati sono rifiutati. Il difetto era dell'engine, non del test: il caricamento ora
verifica il contenitore prima di decodificare (sezione "Integrità dei file" sopra), con i test
`Hollow.ImageContainerTests` e quelli estesi di `Hollow.ImageLoaderTests`.

**Sul PC reale, dopo la correzione.** Il commit 0.08 è stato verificato da solo nel clone separato:
configurazione con il preset `vs2026`, build **Debug e Release senza errori né warning** (MSVC
19.51.36260.0), shader compilati da FXC dell'SDK 10.0.26100.0, `ctest` **8/8 in Debug e 8/8 in
Release**, `HollowGame.exe` avviato in entrambe le configurazioni e chiuso con exit code 0 (device
NVIDIA GeForce GTX 1080 Ti, feature level 11.1, debug layer attivo in Debug, nessuna riga `[ERROR]`).
La finestra catturata mostra piano a lastre e casse di legno con le texture dei PNG, senza
illuminazione. Il controllo interattivo (WASD, mouse, ridimensionamento, focus, Escape) **non è stato
provato**: nessun input è stato inviato alla finestra. Dettagli e limiti in [PC_CHECK.md](PC_CHECK.md).

## Verifica della 0.09

Il repository partiva dal commit 0.08 (*Hollow Engine 0.08: real texture and asset loading*) sul ramo di
lavoro `hollow-0.08-0.12`. Come per la 0.08, le prove del container sono state eseguite il **18 ottobre 2026** in un ambiente **Linux, non sul PC
Windows di sviluppo**: CMake + Ninja Multi-Config con una toolchain MinGW-w64 (GCC 13,
`-Wall -Wextra -Wshadow -Wconversion -Wsign-conversion`) sugli stessi `CMakeLists.txt`, esecuzione
sotto Wine 9.0 con X virtuale e Mesa llvmpipe (Direct3D 11 tradotto da wined3d su OpenGL software)
e shader compilati dal compilatore HLSL di Wine invece che da FXC. È un controllo reale del codice
e della pipeline, ma **non equivale** a MSVC, a FXC, al runtime Direct3D di Windows né alla
GTX 1080 Ti.

- Build **Debug e Release** riuscite, senza errori e senza warning nel codice nuovo (GCC segnala
  soltanto i warning già presenti in `RendererSmoke.cpp` e in `D3D11Renderer.cpp`, non toccati).
- Le dieci eseguibili di test passano in entrambe le configurazioni: `HollowLightingMathTests`
  23/23, `HollowLightingRenderTests` 29/29, `HollowGeometryTests` 5/5, `HollowAssetTests` 26/26,
  `HollowImageContainerTests` 16/16, `HollowImageLoaderTests` 18/18, `HollowTextureRenderTests`
  24/24, più `RuntimeSmoke`, `RendererSmoke` e `CameraInputSmoke`, invariati. Le suite della 0.08 passano senza modifiche alle
  asserzioni: con l'illuminazione di default il rendering è identico.
- **Controllo per mutazione.** Sono stati iniettati 26 difetti, uno alla volta, rimettendo a posto il
  codice dopo ciascuno: normali trasformate con la world invece che con l'inversa trasposta, matrice
  delle normali trasposta o con orientamento perso, nessuna normalizzazione, luce con verso
  sbagliato (nello shader e nella CPU), speculare senza la condizione `N·L > 0` o con esponente
  sbagliato, vettore half sbagliato, diffuso non saturato, ambiente dimenticato, colori delle luci non
  decodificati da sRGB, camera ricavata dalla traslazione della view, posizione del pixel in spazio
  oggetto, normale geometrica col segno sbagliato, NaN accettati dal test di validità, costanti di
  frame o di materiale caricate una volta sola, buffer legati allo slot sbagliato o non legati,
  luci inutilizzate non azzerate, limiti e validazioni rimossi. All'inizio **due sopravvivevano**
  (la condizione `N·L > 0` dello speculare e l'uso della posizione world del pixel): i test non
  coprivano quei casi, quindi ne sono stati scritti di nuovi (luce radente dietro la superficie con
  controllo positivo, speculare su un quad traslato, normale piatta in spazio world, luce dietro la
  superficie con ambiente). Dopo l'aggiunta tutti i 26 difetti vengono rilevati con messaggi
  mirati.
- `HollowLightingMathTests`, `HollowGeometryTests` e `HollowAssetTests` passano anche compilate
  nativamente su Linux con **AddressSanitizer e UBSan**, senza segnalazioni.
- `HollowGame.exe` avviato per 10 secondi in Debug sotto Wine: log "Starting Hollow Engine 0.09",
  pipeline con illuminazione, texture caricate e nessuna riga `[ERROR]`. La schermata sotto,
  catturata dal display virtuale, è stata ispezionata: le facce rivolte al sole sono più chiare, quelle
  opposte restano scure e il piano è leggermente modulato. È una cattura di rendering software nel
  container, non una cattura GPU dei test né del desktop del PC.

![Demo 0.09 (Wine + rendering software, container)](Docs/HollowEngine-0.09-wine.png)

**Sul PC reale.** Il commit 0.09 è stato verificato da solo nel clone separato, con gli stessi
comandi di questo file: configurazione con il preset `vs2026`, build **Debug e Release senza errori né
warning** (MSVC 19.51.36260.0), shader compilati da FXC dell'SDK 10.0.26100.0, `ctest` **10/10 in
Debug e 10/10 in Release**, `HollowGame.exe` avviato in entrambe le configurazioni e chiuso con exit
code 0 (NVIDIA GeForce GTX 1080 Ti, feature level 11.1, debug layer attivo in Debug, nessuna riga
`[ERROR]`, nessun messaggio `OutputDebugString` dal processo). La finestra, catturata con
`PrintWindow`, mostra le casse e il piano illuminati dalle luci direzionali: è la **finestra reale
sul desktop**, non un readback GPU dei test.

![Demo 0.09 sul desktop del PC (finestra reale, GTX 1080 Ti)](Docs/HollowEngine-0.09-pc.png)

Il commit 0.09 *come scritto in origine* aveva fallito `Hollow.ImageLoaderTests` e
`Hollow.TextureRenderTests` su questo PC (vedi "Differenza scoperta sul PC reale" nella sezione
della 0.08): la correzione è nella 0.08 e i risultati sopra sono quelli dei commit corretti. **Non
provato**: il controllo interattivo (WASD, mouse, ridimensionamento, focus, Escape), perché nessun
input è stato inviato alla finestra, e la reazione del debug layer a un errore reale. Dettagli in
[PC_CHECK.md](PC_CHECK.md).

## Verifica della 0.10

Il repository partiva dal commit 0.09 (*Hollow Engine 0.09: lighting and material pipeline*, `03e2b9f`)
sul ramo di lavoro `hollow-0.08-0.12`. Le prove del container sono state eseguite tra il **18 e il 19 ottobre
2026** in un ambiente **Linux, non sul PC Windows di sviluppo**: CMake + Ninja Multi-Config con una
toolchain MinGW-w64 (GCC 13, `-Wall -Wextra -Wshadow -Wconversion -Wsign-conversion`) sugli stessi
`CMakeLists.txt`, esecuzione sotto Wine 9.0 con X virtuale e Mesa llvmpipe (Direct3D 11 tradotto da
wined3d su OpenGL software) e shader compilati dal compilatore HLSL di Wine invece che da FXC. È un
controllo reale del codice e della pipeline, ma **non equivale** a MSVC, a FXC, al runtime Direct3D di
Windows né alla GTX 1080 Ti.

- Build **Debug e Release** riuscite, senza errori e senza warning nel codice nuovo (GCC segnala
  soltanto i warning già presenti in `RendererSmoke.cpp` e in `D3D11Renderer.cpp` riga 115, non
  toccati).
- Le dodici eseguibili di test passano in entrambe le configurazioni: `HollowMeshTests` 64/64,
  `HollowModelRenderTests` 19/19, `HollowLightingMathTests` 23/23, `HollowLightingRenderTests` 29/29,
  `HollowGeometryTests` 5/5, `HollowAssetTests` 26/26, `HollowImageContainerTests` 16/16,
  `HollowImageLoaderTests` 18/18, `HollowTextureRenderTests` 24/24, più `RuntimeSmoke`, `RendererSmoke` e
  `CameraInputSmoke`, senza modifiche alle asserzioni esistenti.
- **La Release ha trovato un difetto di un helper di test, non del motore.** Con `-O2`/`-O3` sette
  test di `HollowModelRenderTests` fallivano in Release (matrice view non finita o sbagliata) e passavano
  in Debug. Causa, ricostruita con un programma minimo: `XMLoadFloat3` di DirectXMath legge x e y insieme
  attraverso un puntatore a `double`, e l'ottimizzazione basata sul tipo (strict aliasing) di GCC può
  ordinare quella lettura prima delle scritture che avevano riempito `eye` (con `-fno-strict-aliasing` il
  risultato è corretto; MSVC non fa questa ottimizzazione). L'helper `PerspectiveFrame` ora usa
  `XMVectorSet`, senza dipendere da quel comportamento; dopo la correzione i 19 test passano in Debug e
  in Release. Nel codice dell'engine l'unico `XMLoadFloat3` (`Camera.cpp`) legge un membro, fuori dal
  caso a rischio.
- Le suite solo CPU `HollowMeshTests`, `HollowAssetTests`, `HollowGeometryTests`,
  `HollowLightingMathTests` e `HollowImageContainerTests` passano anche compilate nativamente su Linux
  con **AddressSanitizer e UBSan**, senza segnalazioni.
- **Controllo per mutazione dei test GPU.** Sono stati iniettati 25 difetti, uno alla volta, nel codice
  di importazione, caricamento e disegno e negli asset, rimettendo a posto i file dopo ciascuno (hash
  verificati): Z non negata (posizioni e normali), avvolgimento non invertito, V non capovolta, U
  specchiata, rosso e blu di Kd scambiati, opzioni speculare e campionamento perse, chiave di cache che
  ignora speculare o campionamento, modello mai messo in cache, errori scritti a ogni tentativo, memoria
  dell'errore mai azzerata dopo un successo, texture mancante non sostituita, opzioni non validate,
  indici troncati a 16 bit, `MeshData` non validato dal renderer, world del modello ignorata, materiale
  non copiato, prima mesh usata per ogni parte, UV specchiate del modello di ripiego, materiale
  predefinito cambiato e tre difetti introdotti nel file dell'obelisco (normali del fusto inclinate, tinta
  della punta rimossa, avvolgimento di una faccia invertito). All'inizio **uno sopravviveva**: dimenticare
  di azzerare la memoria degli errori dopo un caricamento riuscito non cambiava nessun test. È stata
  aggiunta un'asserzione (dopo la riparazione e il rilascio, un nuovo guasto dello stesso file viene
  riportato di nuovo) e ora tutti i 25 difetti vengono rilevati con messaggi mirati.
- **Controllo per mutazione dei test CPU.** Sono stati iniettati 120 difetti, uno alla volta, in copie
  private dei sorgenti (l'albero di lavoro non è stato toccato): 58 nel parser OBJ, 18 in quello MTL,
  18 nel caricatore, 15 nella validazione e nei box di `MeshData` e 11 nello scanner di testo (indici
  fuori di uno e limiti, segno di Z e avvolgimento, V non capovolta, deduplicazione, normali piatte e UV
  predefinite, triangoli e poligoni degeneri, suddivisione in parti, commenti, continuazioni, numeri
  troppo permissivi, `Kd`, opzioni di `map_Kd`, prima libreria che vince, estensioni, limiti di
  dimensione). Alla prima esecuzione 111 su 116 sono stati rilevati e **cinque sono sopravvissuti**;
  ognuno ha indicato un buco reale o una ridondanza:
  1. il limite di vertici di `ValidateMeshData` non era provato sul valore esatto;
  2. il limite di vertici per parte del parser era provato con un quadrilatero "a farfalla" che
     fallisce con qualunque limite vicino, quindi non toccava il confine (ora un quadrato di due
     triangoli con esattamente 4 vertici: con limite 3 è rifiutato, con 4 è accettato, e il limite vale
     per parte);
  3. nessun test aveva un triangolo quasi collineare ma non esattamente (ora aghi con seno 1e-13 e
     1e-11 sono rimossi e uno con 1e-9 è mantenuto);
  4. tutte le continuazioni con `\` avevano uno spazio prima della barra, quindi incollare "a\" e "b"
     in "ab" non veniva notato (ora ci sono test su testo, OBJ e MTL);
  5. `v//` accettato era un mutante **equivalente**: il controllo `normalText.empty()` era ridondante
     perché `ParseInteger` rifiuta già il testo vuoto (e `3/4`). Il controllo è stato tolto, con un
     commento, e i casi `1/2/`, `1/2/3/` e `1///1` sono entrati nei test.

  Dopo le correzioni, con quattro mutanti in più sulla soglia dei triangoli sottili e tre adattati al
  codice semplificato, **tutti i 120 vengono rilevati**. Uno di essi (un indice di normale accettato
  oltre la fine, cioè una lettura fuori dai limiti) è rilevato perché la suite si interrompe con un
  crash e non con un'asserzione.
- `HollowGame.exe` avviato sotto Wine in Debug e Release (12 secondi ciascuna): log "Starting Hollow
  Engine 0.10", texture `hollow_stone.png` e modello caricati
  (`Model loaded: Models/hollow_obelisk.obj (4 parts, 88 vertices, 42 triangles, 2 materials).`), nessuna
  riga `[ERROR]` né `[WARN]`. La schermata sotto, catturata dal display virtuale, è stata ispezionata:
  l'obelisco appoggia sul piano con basamento, gradino, fusto rastremato a corsi sfalsati e punta
  dorata; le facce rivolte alla luce sono più chiare di quelle opposte, la muratura non è specchiata e
  le facce sono rivolte verso l'esterno. Nella regione dell'obelisco la schermata Debug e quella Release
  sono identiche. È una cattura di rendering software nel container, non una cattura GPU dei test né
  del desktop del PC.

![Demo 0.10 (Wine + rendering software, container)](Docs/HollowEngine-0.10-wine.png)

**Non eseguito nel container** (eseguito sul PC reale, vedi sotto): build MSVC con il preset `vs2026`,
compilazione degli shader con FXC, `ctest` Debug e Release e avvio desktop con debug layer Direct3D.

**Sul PC reale** (19 ottobre 2026). L'albero di sorgenti del commit di lavoro `dbea34f` (poi ritoccato
soltanto in `README.md`, `PC_CHECK.md` e nelle catture in `Docs/`) è stato verificato da solo, con una
build **da zero** (cartella di build cancellata) nel clone separato e con gli stessi comandi di questo
file: configurazione con il preset `vs2026`, build **Debug e Release senza una sola riga di warning o
errore** (MSVC 19.51.36260.0), shader compilati da FXC dell'SDK 10.0.26100.0 e `ctest` **12/12 in Debug e
12/12 in Release**, comprese `HollowMeshTests` e `HollowModelRenderTests`, che leggono i pixel dei modelli
importati dalla GPU reale. `HollowGame.exe` è stato avviato su desktop in Debug (debug layer attivo) e in
Release, a circa 240 aggiornamenti al secondo con VSync, e chiuso con una normale richiesta di chiusura:
exit code 0, nessuna riga `[WARN]` o `[ERROR]`, il log riporta `Model loaded: Models/hollow_obelisk.obj
(4 parts, 88 vertices, 42 triangles, 2 materials).` e dal processo non è arrivato nessun messaggio
`OutputDebugString` (NVIDIA GeForce GTX 1080 Ti, feature level 11.1). La cattura sotto è la **finestra
reale** sul desktop (`PrintWindow`), non un readback GPU dei test; nella regione dell'obelisco Debug e
Release differiscono di 1 pixel su 73.600.

![Demo 0.10 sul desktop del PC (finestra reale, GTX 1080 Ti)](Docs/HollowEngine-0.10-pc.png)

**Difetto trovato da questa verifica (era del test, non del motore).** La prima esecuzione sul PC, sul
commit `73dc8e5`, ha fatto fallire `Hollow.ModelRenderTests` (1 test su 19): il confronto pixel per
pixel fra il quad importato da OBJ e quello costruito a mano trovava 50 pixel diversi, tutti nella riga
y = 412, mentre sotto Wine erano 0. Quella riga ha il centro del pixel esattamente sul bordo fra due
texel (v = 56/64, il bordo superiore della zona con alpha 128) e con il campionamento a punto la GPU
può scegliere l'uno o l'altro a seconda dell'ultimo bit della coordinata interpolata, che dipende
dalla triangolazione (il ventaglio dell'importatore parte dall'angolo in basso a sinistra, il quad a
mano da quello in alto a sinistra); un rasterizzatore software si era trovato d'accordo per caso. Il
test ora esclude soltanto i pixel il cui lookup è ambiguo (4 righe e 16 colonne, 6336 pixel su 120000,
calcolati dalla geometria e verificati con un'asserzione) e confronta tutto il resto, compresi i pixel
fuori dal quad, esattamente. I 25 difetti iniettati nel percorso GPU sono stati rilanciati con il test
corretto (vedi sopra).

**Non provato sul PC**: il controllo interattivo (WASD, mouse, ridimensionamento, focus, Escape),
perché nessun input è stato inviato alla finestra; la reazione del debug layer a un errore reale; il
preset VS 2022; altre GPU (il comportamento sui bordi dei texel di AMD o Intel non è stato osservato).
Dettagli in [PC_CHECK.md](PC_CHECK.md).

## Verifica della 0.11

Tutta la verifica della 0.11 è stata eseguita **su questo PC** (Windows 11, MSVC 19.51 di Visual Studio
2026, CMake 4.4.4, SDK 10.0.26100.0, GTX 1080 Ti), non nel container: i dettagli e le catture stanno in
[PC_CHECK.md](PC_CHECK.md). In sintesi, sul commit di lavoro `8db8f4c` e da una cartella di build
cancellata e ricreata:

| Passo | Risultato |
|---|---|
| Configurazione, build Debug, build Release | riuscite, nessuna riga di warning o errore nei log (shader compilati da FXC) |
| `ctest` Debug / Release | 14/14 e 14/14 (le 12 suite della 0.10 più `Hollow.SceneTests` e `Hollow.SceneRenderTests`; `Hollow.RuntimeSmoke` ora prova anche il contratto per frame) |
| `HollowGame.exe` Debug (debug layer) e Release | avviato su desktop, catturato, chiuso, exit code 0 |
| Controllo interattivo (`Tools/interact-game.ps1`) | 29 controlli su 29 in Debug e 29 su 29 in Release |

**Controllo per mutazione di `Scene` e `Transform`.** Dopo i primi test sono stati iniettati nel codice
59 difetti, uno alla volta (limiti al contorno, ordine delle matrici, generazioni, ritiro degli slot,
cicli, profondità, liste di fratelli, attivazione, lista di rendering, rollback dei modelli, limiti di
entità, rilascio degli handle...), con la ricompilazione e l'esecuzione di `Hollow.SceneTests` a ogni
difetto. Ne sono stati rilevati 55; i 4 sopravvissuti erano lacune reali dei test (un materiale
trattenuto da un'entità senza mesh, in due punti; un contatore di elementi saltati che non distingueva
1 da 2; la lista dei fratelli dopo la rimozione di un elemento centrale) e sono stati coperti con test nuovi
(tutti gli ordini di rimozione di quattro fratelli, un modello a riferimento con genitori molto
popolari). Rieseguiti i quattro, sono rilevati tutti: **59 su 59**. Scrivendo i mutanti è emerso anche che
un controllo di `NormalizeTransform` (lunghezza al quadrato del quaternione non finita) non poteva mai
scattare, perché è calcolata in `double` da componenti `float` già verificati finiti: è stato rimosso.

**Controllo interattivo reale.** `Tools/interact-game.ps1` avvia il gioco e invia tastiera e mouse veri con
`SendInput` (codici di scansione), controllando prima di ogni invio che la finestra del gioco sia in primo
piano (altrimenti si ferma), cattura la finestra con `PrintWindow` dopo ogni azione e misura quanto
l'immagine cambia. Tutti i controlli passano in Debug e in Release; i valori sotto sono quelli della
Release (quelli della Debug differiscono di pochi decimi). W sposta la camera in avanti
(48,7 % dei pixel cambia) e S la riporta dov'era (2,1 %, solo il cubo che gira); D e A, Space e Ctrl allo
stesso modo (30,8 % / 3,3 % e 28,9 % / 3,3 %); il mouse a destra gira la camera (34,3 %) e a sinistra la
riporta (3,2 %); il pitch si ferma al limite (ancora 1500 punti di mouse verso l'alto non cambiano nulla:
0,0 % di pixel cambiati) e si può riabbassare; il ridimensionamento a 900×620, 1500×900 e di nuovo
1296×759 continua a disegnare alla nuova dimensione; minimizzazione e ripristino lasciano il gioco vivo e
di nuovo visibile; con W tenuto premuto un'altra finestra prende il focus e la camera si ferma (1,9 %), al
ritorno del focus non si muove da sola né salta, e la tastiera torna a funzionare; Escape chiude il
gioco da solo con exit code 0. Nessuna riga `[WARN]` o `[ERROR]` nel log e nessuna riga
`OutputDebugString` dal processo.

![Demo 0.11 sul desktop del PC (finestra reale, GTX 1080 Ti)](Docs/HollowEngine-0.11-pc.png)

**Non verificato.** Sanitizer (nessuna toolchain Linux né ASan/UBSan in questa sessione; i test usano
però la heap di debug di Windows in Debug); il preset VS 2022; altre GPU e driver; l'uso di `SetParent`
con scene molto grandi (il limite di 1 048 576 entità è provato, le prestazioni a quella scala no).

## Verifica della 0.12

Tutta la verifica della 0.12 è stata eseguita **su questo PC** (Windows 11, MSVC 19.51 di Visual Studio
2026, CMake 4.4.4, SDK 10.0.26100.0, GTX 1080 Ti); i dettagli e le catture stanno in
[PC_CHECK.md](PC_CHECK.md). Sul commit di lavoro `d6ef7a8` (albero `e5abca82e9c605cce9d88adec4121311761f9e98`),
da una cartella di build cancellata e ricreata:

| Passo | Risultato |
|---|---|
| Configurazione, build Debug, build Release | riuscite, nessuna riga di warning o errore nei log (shader compilati da FXC) |
| `ctest` Debug / Release | 15/15 e 15/15 (le 14 suite della 0.11 più `Hollow.PhysicsTests`) |
| `HollowGame.exe` Debug (debug layer) e Release | avviato su desktop, catturato, chiuso, exit code 0, nessuna riga `[WARN]`/`[ERROR]` |
| Controllo interattivo (`Tools/interact-game.ps1`) | 31 controlli su 31 in Debug e 31 su 31 in Release |
| AddressSanitizer (`/fsanitize=address`), 7 suite solo CPU, Debug | tutte pulite, exit code 0 |
| Demo di fisica sulla finestra reale | riavvio dei corpi e ricaduta osservati fotogramma per fotogramma, in Debug e in Release |

**Controllo per mutazione della fisica.** Nei quattro sorgenti di `Engine/Physics` sono stati iniettati
**112 difetti**, uno alla volta (limiti al contorno di ogni validazione, assi scambiati, ordine di
risoluzione e di movimento, soglia di contatto, segno degli spostamenti, formula dello spazio libero, passate di
depenetrazione, `grounded`, accumulatore e scarto dell'eccesso, ogni componente di gravità, impulso e
velocità, registro dei componenti, riuso degli slot, flag di attivazione, scrittura della posizione nella
scena...), con la ricompilazione e l'esecuzione di `Hollow.PhysicsTests` a ogni difetto. Il primo giro ne ha
rilevati 102 e ha lasciato **10 sopravvissuti**: 8 erano lacune reali dei test (il flag `grounded` che non
veniva azzerato a ogni passo; uno spazio libero negativo entro la tolleranza che sposterebbe il corpo; un
arrivo esattamente a filo che bloccherebbe il corpo un passo prima; un urto contro il soffitto che
conterebbe come terreno; lo scarto dell'eccesso che includeva la frazione di passo o la perdeva; la scala
della gravità ignorata sugli assi x e z) e sono stati coperti con test nuovi (e quello sul soffitto reso più
severo); 1 era un controllo ridondante in `AddDynamicBody` (la finitezza della massa è già implicita nei
due confronti successivi) ed è stato **rimosso**; 1 è un'**equivalenza** (`if (displacement == 0.0f) continue;`
in `StepBody` è solo una scorciatoia: un movimento nullo non può essere bloccato, quindi saltarlo o no dà gli
stessi risultati; ora lo dice un commento). Rieseguiti solo i nove sopravvissuti ancora applicabili (il decimo, il controllo
ridondante, non esiste più; i test nuovi si sono solo aggiunti), gli otto non equivalenti sono rilevati: **tutti i difetti non equivalenti
sono stati rilevati**.

**Controllo interattivo reale.** Come per la 0.11, `Tools/interact-game.ps1` invia tastiera e mouse veri
con `SendInput` (controllando prima di ogni invio che la finestra del gioco sia in primo piano), cattura
la finestra con `PrintWindow` e misura la frazione di pixel cambiati. Dalla 0.12 lo script comincia
**voltando le spalle alla demo** con mezzo giro del mouse, perché i corpi che ricadono ogni 8 secondi
cambierebbero l'immagine da soli e falserebbero i confronti: tutti i controlli successivi guardano il
terreno e l'orizzonte, dove con la camera ferma l'immagine è **identica** (0,0 % di pixel cambiati).
Esito identico in Debug e in Release (valori della Release): W sposta la camera (9,1 % dei pixel cambia) e S la
riporta vicino al punto di partenza (0,5 %), D e A (8,7 % / 0,5 %), Space e Ctrl (15,8 % / 0,5 %), il mouse
a destra e a sinistra (14,3 % / 0,5 %); il pitch si ferma al limite (0,0 % di variazione con altri 1500 punti di
mouse) e si può riabbassare; il ridimensionamento a 900×620, 1500×900 e a 1296×759 continua a disegnare;
minimizzazione e ripristino lasciano il gioco vivo e visibile; con W tenuto premuto un'altra finestra
prende il focus e la camera si ferma (0,0 %), al ritorno del focus non si muove né salta (0,0 %) e la
tastiera riprende; Escape chiude il gioco da solo con exit code 0. Nessuna riga `[WARN]` o `[ERROR]` nel log e
nessuna riga `OutputDebugString` dal processo. **Nota onesta:** la prima esecuzione dello script sulla
0.12 dava 3 controlli falliti per configurazione, tutti dovuti allo script stesso (confrontava immagini
che includevano i corpi in caduta) e non al gioco; lo script è stato corretto come descritto sopra e poi
rieseguito per intero. Le soglie dei controlli «tornato al punto di partenza» sono relative (meno del
75 % della differenza dell'immagine spostata e meno del 15 %), perché un tasto tenuto «per 0,5 s» è
temporizzato dal sistema operativo e il tasto opposto atterra a pochi centimetri dalla partenza, non
esattamente sopra. I controlli della 0.11 (29 su 29) furono ottenuti con la versione precedente dello
script, che sta nel commit della 0.11.

**La demo di fisica sulla finestra reale.** Una sequenza di catture della finestra con `PrintWindow`
ogni 0,2 s attorno al riavvio (a circa 8,7 s dall'avvio) mostra, in percentuale di pixel cambiati rispetto
al fotogramma precedente: 0,4–0,5 % (solo il cubo che gira), **7,3 %** (i corpi tornano in alto), quattro
fotogrammi da circa il 4 % (i corpi cadono), poi di nuovo 0,3–0,6 % (a riposo); sia in Debug sia in
Release. I fotogrammi mostrano i corpi in aria e poi fermi: sulla cassa, sulla piattaforma solida, a terra,
quello che è scivolato fino alla faccia della piattaforma e, **dentro la piattaforma fantasma**, quello che
l'ha attraversata.

![Demo 0.12: i corpi ricadono dopo il riavvio (finestra reale, GTX 1080 Ti)](Docs/HollowEngine-0.12-pc-falling.png)

![Demo 0.12: i corpi a riposo (finestra reale, GTX 1080 Ti)](Docs/HollowEngine-0.12-pc-settled.png)

**AddressSanitizer sulle suite solo CPU.** Le sette suite che non hanno bisogno di GPU (`Hollow.AssetTests`,
`GeometryTests`, `ImageContainerTests`, `LightingMathTests`, `MeshTests`, `SceneTests` e `PhysicsTests`) sono state compilate
con l'AddressSanitizer di MSVC (`/fsanitize=address`, configurazione Debug, in una cartella di build separata
con `CMAKE_CXX_FLAGS_DEBUG` senza `/RTC1`, che è incompatibile) e sono passate tutte con exit code 0, senza
nessuna segnalazione (26, 5, 16, 23, 64, 44 e 63 test). Che il sanitizer fosse davvero attivo lo prova il fatto
che gli eseguibili dipendono da `clang_rt.asan_dynamic-x86_64.dll` e senza quella libreria nel `PATH`
non partono. Non è stato eseguito UBSan (MSVC non ne ha uno), né ASan sulle suite con GPU e finestra o sul gioco.

**Debug layer: una prova vera.** Le righe `OutputDebugString` nulle dei log di gioco sono un'osservazione,
quindi è stato provato che il canale mostrerebbe un errore reale: un programma di prova usa e getta
(non nel repository) ha creato un device Direct3D 11 con il debug layer e ha fatto **una sola chiamata
non valida** (`CreateBuffer` con `ByteWidth = 0`); lo stesso ascoltatore dei controlli ha ricevuto
`D3D11 ERROR: ID3D11Device::CreateBuffer: The Dimensions are invalid. ByteWidth cannot be 0. [ STATE_CREATION
ERROR #66: CREATEBUFFER_INVALIDDIMENSIONS]` e un secondo errore (#69). Il silenzio durante le esecuzioni di
HollowGame in Debug significa quindi che il debug layer non ha trovato nulla da segnalare.

**Ricostruzione da zero a hash esatto delle milestone precedenti.** Per chiudere il punto lasciato aperto dalla nota di passaggio (la 0.08, la 0.09 e la 0.10 erano state provate su un commit di lavoro diverso da quello finale), **i commit finali delle quattro milestone precedenti sono stati ricostruiti da zero e provati allo stesso modo sul loro hash esatto**, uno dopo l'altro nel clone di verifica (configurazione, build Debug e Release, `ctest` Debug e Release): tutti e quattro riusciti, senza una riga di warning o errore. Gli hash e i tempi sono in [PC_CHECK.md](PC_CHECK.md#verifica-reale-della-012-su-questo-pc). Il commit finale della 0.12 non può contenere l'esito della propria ricostruzione: il suo codice è quello di `d6ef7a8` e cambiano soltanto i documenti, lo script, le catture e un commento in `PhysicsWorld.h`.

**Non verificato.** UBSan, e ASan sulle suite che usano GPU e finestra e sul gioco (nessuna toolchain Linux in questa
sessione); il preset VS 2022; altre GPU, driver e macchine; il percorso di scarto dell'eccesso e il limite
di passi **nel gioco in esecuzione** (sono provati dai test automatici, ma nessun frame lungo è stato
provocato sul desktop); esecuzioni molto lunghe (ore); il comportamento a frequenze di aggiornamento
molto diverse da quella di questo schermo (circa 240 aggiornamenti al secondo).

## Limiti e risoluzione problemi

- Se CMake non trova Visual Studio o MSVC, installa il workload C++ e un SDK completo.
- Se il generatore VS 2026 non esiste, serve CMake 4.2 o successivo.
- Se il download SDL fallisce, verifica Internet/proxy e ripeti la configurazione.
  Con la dipendenza già estratta puoi riconfigurare senza scaricarla di nuovo.
- Se mancano header o librerie Windows, scegli un SDK completo con
  `'-DCMAKE_SYSTEM_VERSION=10.0.26100.0'` oppure ripara l'installazione SDK.
- Se CMake non trova FXC, verifica che il Windows SDK includa il compilatore
  shader oppure passa `-DHOLLOW_FXC:FILEPATH=...` come mostrato sopra.
- Se manca `SDL3.dll`, ricompila e avvia dalla cartella `bin/<config>` generata.
- Se il linker non riesce a scrivere `HollowGame.exe` perché è in uso, chiudi
  la finestra del Game e ripeti la build della stessa configurazione.
- Il debug layer è facoltativo: la sua assenza non impedisce l'avvio. Gli altri
  errori DirectX vengono riportati nei log e arrestano l'applicazione.
- Il renderer richiede un device hardware: non usa WARP o un renderer software
  come ripiego. Una sessione remota o una GPU diversa può cambiare il device scelto.
- La Release su altre macchine richiede il Microsoft Visual C++ Redistributable
  x64 compatibile con la toolchain; la Debug richiede il runtime di sviluppo MSVC.
- Non è ancora un pacchetto di distribuzione: niente installer o regole di install.
- Il preset VS 2022 è fornito ma non verificato su questa macchina, dove è presente
  soltanto Visual Studio 2026.

## Verifica reale della 0.06

La base 0.05 è stata archiviata prima delle modifiche in
`Milestones/HollowEngine-0.05-source.zip`. CMake è stato configurato con SDK
10.0.26100.0; Debug e Release compilano con FXC e senza warning C++ o shader.
Le tre suite CTest passano in entrambe le configurazioni (3/3 Debug e 3/3 Release).
`HollowRendererSmoke` esegue readback GPU reale per mesh indexed/non-indexed, quad
indicizzato, item condivisi, depth, clear, resize, move e validazione. La cattura
Debug `build/vs2026/HollowEngine-0.06-debug.ppm` è stata generata realmente.

`HollowGame.exe` è stato avviato e chiuso con exit code 0 in Debug e Release. La
verifica interattiva desktop ha coperto piano + tre cubi, WASD, mouse, resize,
Alt+Tab/focus regain ed Escape in entrambe le configurazioni. In Debug il log
conferma il device NVIDIA GeForce GTX 1080 Ti, feature level 11.1 e Debug Layer
attivo; non sono comparsi errori Direct3D durante i test GPU o l'avvio Game.

I test automatici esistenti verificano la base runtime e il renderer GPU; non
includono ancora controlli specifici per movimento Camera e input relativo.

File modificati o aggiunti: `CMakeLists.txt`, `README.md`, `PC_CHECK.md`,
`Engine/CMakeLists.txt`, `Engine/Core/Application.cpp`, `Engine/Core/Application.h`,
`Engine/Core/Input.cpp`, `Engine/Core/Input.h`, `Engine/World/Camera.cpp`,
`Engine/World/Camera.h`, `Game/CMakeLists.txt`, `Game/Main.cpp`,
`Game/HollowGame.cpp`, `Game/HollowGame.h`, `Game/SceneGeometry.h` e
`Engine/Core/Window.h`. L'archivio 0.04 è stato creato prima delle modifiche.

### Hardening ereditato dalla 0.05

La scena è ora statica: `world = XMMatrixIdentity()` e terreno/cubo non ruotano.
La locomozione normalizza il vettore tridimensionale locale, quindi diagonali e
movimento verticale mantengono la stessa velocità. La Camera limita localmente il
delta della locomozione a **0,1 secondi**: questo limite non modifica il delta globale
di `FrameClock` e impedisce teletrasporti dopo stall, debugger o transizioni di focus.
Il limite è abbastanza breve da coprire un singolo frame perso, ma abbastanza ampio
da non alterare il movimento normale a 60/144/240 Hz.

Gli eventi `SDL_EVENT_WINDOW_FOCUS_LOST/GAINED` sono filtrati sulla finestra del gioco.
Durante la perdita di focus tastiera e mouse sono neutralizzati; al recupero il mouse
relativo viene riattivato e il primo delta pendente viene scartato per evitare input
stuck o scatti della visuale.

La suite `Hollow.CameraInputSmoke` verifica posizione iniziale, movimento forward/right,
timestep, normalizzazione 2D/3D, pitch clamp, yaw wrapping, finitezza della View e
neutralizzazione dopo perdita di focus.

La milestone 0.06 mantiene fuori scope NPC, veicoli, multiplayer, inventario, editor,
streaming, culling, sorting, batching, instancing, texture, illuminazione e physics.
