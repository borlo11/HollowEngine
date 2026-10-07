# Controllo PC per Hollow Engine

Controllo eseguito il **7 ottobre 2026** tramite informazioni locali di Windows,
Visual Studio e file del Windows SDK. La lettura non ha modificato configurazione
di sistema, driver o installazioni.

## Hardware e sistema rilevati

| Voce | Risultato |
|---|---|
| Sistema operativo | Windows 11 Pro, 64 bit, build 26200 |
| CPU | AMD Ryzen 7 9800X3D |
| Core / processori logici riportati da Windows | 8 / 8 |
| RAM utilizzabile | 31,1 GiB, corrispondenti a circa 32 GB installati |
| GPU NVIDIA | GeForce GTX 1080 Ti, driver 32.0.15.8266 |
| Altro adapter elencato da Windows | Microsoft Basic Display Adapter, driver 10.0.26100.1 |
| Disco C: | 237,5 GiB totali; 50,4 GiB liberi al momento del controllo |
| Disco D: | 465,1 GiB totali; 381,8 GiB liberi al momento del controllo |

L'elenco degli adapter di Windows non identifica da solo quello usato dal renderer.
Il numero di processori logici e la presenza del Basic Display Adapter sono
riportati come rilevati, senza dedurre impostazioni CPU o problemi dei driver.

## Toolchain rilevata

| Strumento | Risultato |
|---|---|
| IDE | Visual Studio Community 2026, 18.10.3 |
| Compilatore | MSVC x64, 19.51.36260 |
| CMake locale | 4.4.4, `.tools/cmake-4.4.4-windows-x86_64/bin/cmake.exe` |
| CMake nel PATH globale | Non disponibile nel controllo; si usa la copia portatile |
| Windows SDK scelto | 10.0.26100.0 |
| DirectX nell'SDK scelto | Header `d3d11.h`, librerie x64 `d3d11.lib` e `dxgi.lib` presenti |
| Directory SDK 10.0.28000.0 | Presente ma incompleta; non selezionata |

La toolchain ha già compilato e verificato **Hollow Engine 0.01** in Debug e Release.
I comandi del [README](README.md) aggiungono CMake al PATH della sola sessione
PowerShell e selezionano esplicitamente l'SDK completo.

## Conferma del renderer

La **0.02** è stata configurata e compilata realmente in Debug e Release, senza
warning di compilazione. I due test di integrazione sono passati in entrambe le
configurazioni, inclusi presentazione, resize, hide/show e minimizzazione/ripristino
senza controlli saltati.

Nei due eseguibili Game il device hardware effettivo è **NVIDIA GeForce GTX 1080 Ti**
con feature level **11.1**. Il debug layer è disponibile e attivo nella build Debug;
la Release non lo richiede. Avvio e chiusura sono riusciti con exit `0`.

Sul display locale sono stati registrati circa **243,6 update/s** e delta time
**4,13–4,17 ms**. Sono misure di questo loop minimo con VSync, non un benchmark di
scene 3D o un obiettivo di prestazioni per il gioco futuro.

Non sono stati indotti errori di rimozione del device o l'occlusione mediante
sovrapposizione di finestre; il colore dei pixel non è stato campionato. Le prove
complete e i comandi per ripeterle sono nel [README](README.md).

La configurazione rilevata ha quindi compilato ed eseguito la 0.02 senza installare
altre dipendenze. I driver e le impostazioni del PC non sono stati modificati.

## Verifica della 0.03

Il **7 ottobre 2026** la stessa toolchain è stata usata per aggiungere il primo
triangolo con colori interpolati. CMake trova il compilatore shader FXC nell'SDK
**10.0.26100.0**; non sono state aggiunte librerie scaricate o dipendenze runtime.
I due shader HLSL vengono compilati durante la build e incorporati nell'Engine.

Configurazione e build x64 **Debug e Release riuscite**, senza warning C++ o
shader. I due test di integrazione sono passati in entrambe le configurazioni:
**2/2 in Debug** (1,13 s) e **2/2 in Release** (1,09 s), inclusa la
minimizzazione senza controlli saltati.

Il test renderer della 0.03 legge i pixel effettivi del render target GPU prima
di `Present`, usando lo stesso percorso di disegno del Game. Controlla fondo e
colore interpolato del triangolo dopo resize e ripristino, oltre alla validazione
dei vertex buffer e alla rimozione del triangolo nei frame senza geometria.
Le risorse staging per questa lettura esistono solo nell'eseguibile di test.

La cattura Release `Docs/HollowEngine-0.03.ppm`, 800×600, è stata scritta dal test
con `--capture` e convertita senza perdita in `Docs/HollowEngine-0.03.png`.
Campioni RGB effettivi: **(127, 64, 64)** al centro del triangolo, entro la
tolleranza del controllo, e **(46, 71, 97)** sul fondo. Il PNG è stato anche
ispezionato visivamente. Il fondo blu/grigio è quello del test; il Game usa il
fondo verde scuro. La lettura verifica il render target prima di `Present`, non
il risultato finale del compositore desktop; la riuscita della presentazione è
controllata separatamente nello stesso test.

Il Game è stato avviato dalla directory del progetto, diversa da quella degli
eseguibili, sia in Debug sia in Release. Titolo **Hollow Engine 0.03**, creazione
del vertex buffer di tre vertici, adapter **NVIDIA GeForce GTX 1080 Ti** e feature
level **11.1** confermati. Debug layer attivo in Debug e disattivato in Release.
Sul display locale: circa **243 update/s** e delta time **4,17–4,19 ms** con
VSync; non è un benchmark di scene 3D.

Chiusura Windows con exit `0` e rilascio di renderer, finestra e SDL confermati
in entrambe le configurazioni. Con `SDL_VIDEO_DRIVER=hollow-invalid-driver`,
log di errore ed exit `1` verificati in entrambe. Non sono emersi errori di
compilazione o runtime. Non sono stati indotti errori di rimozione del device o
l'occlusione mediante sovrapposizione di finestre. Driver e impostazioni del PC
non sono stati modificati.

## Verifica della 0.04

La base 0.04 è stata archiviata prima delle modifiche in
`Milestones/HollowEngine-0.04-source.zip`. I test pre-modifica sono stati rieseguiti
con successo: RuntimeSmoke e RendererSmoke passati in Debug e Release.

Il **7 ottobre 2026** la stessa toolchain ha compilato il cubo 3D con rotazione
basata sul delta time, matrici world-view-projection e depth buffer. La
configurazione VS 2026 usa l'SDK **10.0.26100.0**; DirectXMath è un header già
disponibile nell'SDK. Nessuna nuova libreria scaricata o dipendenza runtime.
La 0.03 è conservata in `Milestones/HollowEngine-0.03-source.zip`.

Build x64 **Debug e Release riuscite**, senza warning C++ o shader. I due test
di integrazione sono passati: **2/2 in Debug** (1,33 s) e **2/2 in Release**
(1,30 s). Il log finale Release non contiene controlli `SKIP`.

Il test renderer legge il render target GPU per verificare matrici identità e
traslazioni, confronto depth `LESS` in entrambi gli ordini di disegno e a
profondità uguale, cancellazione depth tra frame, proiezione prospettica e
proporzioni dopo quattro resize. Usa anche i 36 vertici del cubo del Game.
Restano verificati buffer, presentazione, frame senza geometria, hide/show,
minimizzazione/ripristino e rilascio delle risorse. Le letture sono precedenti a
`Present` e non campionano il risultato finale del compositore desktop.

La cattura reale `Docs/HollowEngine-0.04.ppm`, 800×600, è stata convertita senza
perdita in `Docs/HollowEngine-0.04.png` e ispezionata visivamente. Usa geometria e
posa iniziale del Game: rotazione X **0,175 rad**, Y **0,35 rad**, punto di vista
**(0; 1,5; −4)**, prospettiva con FOV verticale **60°**, near **0,1** e far
**100**. Sono visibili le facce arancione, verde e crema. Campioni RGB effettivi:
**(255, 153, 38)** al centro e **(46, 71, 97)** sul fondo blu/grigio del test,
diverso dal verde scuro del Game.

Il Game è stato avviato dalla directory del progetto in Debug e Release.
Titolo **Hollow Engine 0.04**, buffer di **36 vertici**, adapter **NVIDIA GeForce
GTX 1080 Ti**, feature level **11.1** confermati; debug layer attivo in Debug e
disattivato in Release. Sul display locale: **243,00 update/s** in Debug e
**243,24 update/s** in Release, delta time **4,16 ms** con VSync. Sono misure
dell'esempio minimo, non un benchmark del gioco futuro.

Chiusura Windows con exit `0` e rilascio di renderer, finestra e SDL confermati
in entrambe le configurazioni. Con `SDL_VIDEO_DRIVER=hollow-invalid-driver`,
log di errore ed exit `1` verificati in entrambe. Non sono emersi errori di
compilazione o runtime nelle prove finali. Non sono stati indotti errori di
rimozione del device o l'occlusione mediante sovrapposizione di finestre.
Driver e impostazioni del PC non sono stati modificati.

## Verifica della 0.05

La base 0.04 è stata archiviata prima delle modifiche in
`Milestones/HollowEngine-0.04-source.zip`. La soluzione è stata riconfigurata con
CMake usando Windows SDK 10.0.26100.0 e compilata x64 in Debug e Release senza
warning C++ o shader. `Hollow.RuntimeSmoke` e `Hollow.RendererSmoke` sono passati
in entrambe le configurazioni: 2/2 Debug e 2/2 Release.

`HollowGame.exe` è stato avviato realmente in entrambe le configurazioni dalla
cartella dell'eseguibile, mantenuto attivo tre secondi e chiuso con exit code 0.
Il titolo 0.05, il device hardware Direct3D 11, il depth buffer, il resize e il
VSync sono sul percorso esistente; la scena ora usa 42 vertici per piano e cubo.
La verifica manuale della scena richiede una sessione desktop interattiva: W/S/A/D
muovono, Space/Ctrl sinistro muovono verticalmente, il mouse relativo ruota la
Camera ed Escape chiude il gioco. La matrice world è identità, quindi piano e
cubo restano statici. Non sono stati aggiunti NPC, veicoli, multiplayer, inventario, città,
terrain procedurale, editor o streaming.

Risultati registrati il 7 ottobre 2026: build Debug/Release riuscite, test 4/4
complessivi passati e avvio/chiusura Debug/Release riusciti.

### Hardening 0.05

La scena usa `XMMatrixIdentity()` per `world`; il terreno non ruota più insieme al
cubo. `Camera::Move` normalizza il vettore forward/right/vertical e limita soltanto
il delta locale della locomozione a 0,1 s. `Camera::Look` mantiene il pitch clamp e
riporta lo yaw tramite `std::remainder` nell'intervallo [-pi, pi].

`Input` riceve gli eventi focus dal loop centrale, filtra il `windowID`, neutralizza
lo stato durante `SDL_EVENT_WINDOW_FOCUS_LOST`, riattiva il relative mouse mode su
`SDL_EVENT_WINDOW_FOCUS_GAINED` e scarta il delta del primo frame.

Aggiunto `Hollow.CameraInputSmoke`, con test per posizione iniziale, forward/right,
timestep, normalizzazione diagonale e tridimensionale, pitch, yaw, matrice View
finita e focus. Il test viene eseguito in Debug e Release insieme agli smoke test
esistenti. I test automatici
esistenti coprono la base runtime e il renderer GPU; non verificano ancora in
modo specifico movimento Camera e input relativo. La cattura 0.04 descritta
sopra è storica e non mostra la scena interattiva 0.05.
