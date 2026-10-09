# Hollow Engine 0.07

Engine minimale in C++20 per Windows x64, con Game separato. La **0.07** aggiunge
la fondazione di rendering della scena: mesh immutabili indexed/non-indexed, index
buffer `uint32_t`, istanze `RenderItem` con world indipendenti, matrici comuni di
frame e submission tramite `std::span<const RenderItem>`. La demo contiene un piano
e tre cubi, con una sola istanza animata. Conserva input SDL3, Camera, game loop,
logging, VSync, ridimensionamento, depth buffer e gestione RAII.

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

**DirectXMath**, disponibile come header nel Windows SDK, calcola le matrici nel
Game. Non aggiunge DLL o librerie scaricate.

**FXC**, incluso nel Windows SDK, compila i due shader HLSL durante la build. Il
bytecode è incorporato nella libreria Engine; l'eseguibile non compila shader a
runtime e non richiede file shader esterni né `d3dcompiler` come dipendenza runtime.

Dear ImGui, Jolt, loader glTF/GLB, audio, terrain, veicoli, NPC e networking non sono
integrati. Le cartelle ancora vuote non contengono classi fittizie.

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
│   └── HollowEngine-0.04.png
├── Milestones/
│   ├── HollowEngine-0.01-source.zip
│   ├── HollowEngine-0.02-source.zip
│   ├── HollowEngine-0.03-source.zip
│   ├── HollowEngine-0.04-source.zip
│   └── HollowEngine-0.05-source.zip
├── Engine/
│   ├── CMakeLists.txt
│   ├── Core/
│   │   ├── Application.h / Application.cpp
│   │   ├── Input.h / Input.cpp
│   │   ├── FrameClock.h / FrameClock.cpp
│   │   ├── Logger.h / Logger.cpp
│   │   ├── SdlContext.h / SdlContext.cpp
│   │   └── Window.h / Window.cpp
│   ├── Renderer/
│   │   ├── D3D11Renderer.h / D3D11Renderer.cpp
│   │   ├── ColoredVertex.h
│   │   ├── FrameMatrices.h
│   │   ├── IndexBuffer.h
│   │   ├── Mesh.h
│   │   ├── RenderItem.h
│   │   ├── RenderTransform.h
│   │   ├── VertexBuffer.h
│   │   └── Shaders/
│   │       ├── ColoredVertex.hlsl
│   │       └── ColoredPixel.hlsl
│   ├── World/
│   │   └── Camera.h / Camera.cpp
│   ├── Assets/
│   ├── Physics/
│   └── Audio/
├── Editor/
├── Game/
│   ├── CMakeLists.txt
│   ├── Main.cpp
│   ├── CubeGeometry.h
│   ├── SceneGeometry.h
│   ├── HollowGame.h
│   └── HollowGame.cpp
├── Assets/
└── Tests/
    ├── CMakeLists.txt
    ├── RuntimeSmoke.cpp
    ├── CameraInputSmoke.cpp
    ├── RendererTestAccess.h
    └── RendererSmoke.cpp
```

Le cartelle senza implementazione contengono solo `.gitkeep`. `.tools` e `build`
sono locali e ignorati da Git.

`HollowEngine` è una libreria statica; `HollowGame` è l'eseguibile separato che la
usa. L'engine non include file del Game. `Application` possiede SDL, finestra e
renderer e input, gestisce eventi e loop, e invoca `HollowGame::Update(double)`.
Il Game possiede due `MeshHandle`, quattro `RenderItem`, la Camera e le
`FrameMatrices`. Il renderer crea e possiede le risorse D3D11 immutabili nelle mesh;
`Application::Run` prende in prestito lo span degli item e le matrici per la durata
del loop. Il renderer non conserva la submission. Il Game viene distrutto prima di
`Application`, quindi mesh e item rilasciano le risorse prima del device DirectX.
Le mesh possono essere condivise da più item tramite `std::shared_ptr<const Mesh>`;
le world appartengono agli item per valore.
`FrameClock` usa `std::chrono::steady_clock` e restituisce secondi come `double`.
Il delta time comprende update, rendering e attesa del frame precedente, senza
clamp; il primo valore è vicino a zero.

SDL, finestra e renderer usano RAII. Il renderer viene distrutto prima della
finestra e la finestra prima di `SDL_Quit`, anche quando il Game lancia un'eccezione.
Il logger è passato esplicitamente e vive più a lungo delle risorse. Finestra,
eventi e rendering rimangono sul thread principale.

## Renderer DirectX 11: fondazione scene rendering 0.06

- Device hardware DirectX 11, con feature level minimo 11.0. Adapter scelto e
  feature level effettivo sono scritti nel log all'avvio.
- Swap chain DXGI per l'handle Windows della finestra SDL: due buffer RGBA8 e
  `DXGI_SWAP_EFFECT_FLIP_DISCARD`.
- Render target view, depth buffer e viewport aggiornati alle dimensioni client in pixel.
  Prima di `ResizeBuffers` sono scollegati e rilasciati i riferimenti al back buffer.
- Clear del colore di fondo verde scuro, RGBA **(0.10, 0.18, 0.16, 1.0)**,
  disegno della geometria fornita dal Game e `Present(1, 0)` con VSync.
- Vertici con posizione `float3` e colore `float4`, input layout corrispondente,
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
  mesh sono create una volta all'avvio e il cubo è condiviso da tre item.
- Constant buffer da 64 byte per la matrice world-view-projection, aggiornato per
  item prima di ogni draw. `FrameMatrices` fornisce view/projection comuni e il
  renderer compone `world * view * projection`. CPU e HLSL usano matrici row-major
  e vettori riga, senza trasposizione.
- Depth buffer `D32_FLOAT`, scrittura abilitata e confronto `LESS`; viene
  cancellato a profondità 1 a ogni frame e ricreato insieme al render target
  dopo ogni resize.
- Il Game usa la vista della Camera e una proiezione prospettica con FOV verticale
  di 60°, near plane 0,1 e far plane 100. Il rapporto d'aspetto deriva dalle
  dimensioni attuali della finestra in pixel, prima del disegno. L'item del cubo
  a sinistra ruota a 0,7 rad/s con angolo limitato; piano, cubo centrale e cubo
  scalato restano statici. Il loop non crea nuove risorse GPU a ogni frame.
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

## Scena e controlli 0.07

La scena contiene un piano indexed 100×100 unità e tre cubi condividenti la stessa mesh: centrale a (0, 0.75, 0), animato a (-3, 0.75, 3) e scalato a (3, 1.125, 5).
La Camera parte da (0, 1.5, -4), guarda lungo +Z e usa la prospettiva della 0.04.
I controlli sono:

- **W/S** avanti/indietro, **A/D** strafe sinistra/destra;
- **Space/Ctrl sinistro** salita/discesa;
- mouse relativo per yaw e pitch, con pitch limitato per evitare il flip;
- **Escape**, chiusura finestra o Alt+F4 terminano il loop.

La tastiera è letta come stato persistente dopo il pump degli eventi, quindi il
movimento è continuo e non dipende dal numero di eventi key-down ricevuti. Il
piano e i cubi usano colori uniformi e stilizzati. Solo il cubo animato ruota;
la trasformazione world è indipendente per ogni item e il piano resta statico.
Non sono ancora presenti
illuminazione, texture, mesh loader, NPC, veicoli, multiplayer, inventario,
streaming o terreno procedurale.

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

- Finestra ridimensionabile **Hollow Engine 0.06**, inizialmente 1280×720, con fondo
  verde scuro, piano e tre cubi colorati; la Camera si controlla con tastiera e mouse.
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

I test richiedono un desktop Windows e una GPU compatibile; creano brevemente vere
finestre SDL e device DirectX 11:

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
propagazione degli errori del Game.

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
