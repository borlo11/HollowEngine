# Ash Valley e Hollow Engine — stato reale

Aggiornato al **23 ottobre 2026**, repository `HollowEngine`, branch `hollow-0.13-0.17`.
L'ultimo commit rimane `56c8b6b`; il lavoro successivo è nel working tree. Le modifiche locali
preesistenti vengono conservate; questo ciclo non crea commit o push.

**Versioni correnti: Ash Valley 1.02-dev / Hollow Engine 1.01.** Il gioco è stato promosso
dopo verifica dei contenuti, revisione GPU e campagna finale sui binari con il nuovo marker. Il motore resta a 1.01 perché il ciclo usa sistemi già disponibili.
La numerazione storica non certifica un gioco completo. Formato dei salvataggi: **versione 1**.
Riepilogo: [VERSIONE.md](VERSIONE.md). Dettagli: [milestone 1.02](Docs/VISUAL_MILESTONE_1.02.md).

## Verifica tecnica corrente — candidato 1.04, senza promozione

Il ciclo del 23 ottobre corregge il profiler e gli asset; non avvia un nuovo overhaul artistico.
Le sezioni successive conservano la cronologia dei milestone precedenti.

- Timestamp asincroni consumabili senza perdere completamenti, associazione CPU/GPU per ID,
  contatori espliciti per errori, saturazione e overflow; svuotamento finale nel benchmark.
- **99 casi**, 59.400 frame CPU, **53.207 campioni GPU validi**. I 6.193 mancanti appartengono
  solo all'offscreen senza limite di velocità e sono dichiarati come saturazione delle sei query.
  Tutti i casi presented, serialized e offscreen con limite hanno campionamento completo.
- I circa **4,16 ms** sono riprodotti con VSync attivo. La calibrazione senza rendering prova
  che i timestamp includono pause di invio comprese nei loro estremi: sono tempo trascorso
  sulla timeline GPU, non occupazione fisica della GPU. La causa precisa dello storico
  4,16 ms con VSync dichiarato off rimane non isolata; nessun aumento di velocità è rivendicato.
- Release High presented/VSync off, tre ripetizioni per vista: GPU mediana/P95 aggregati
  Main Street **1,315/1,745 ms**, vista elevata **1,318/1,831**, fiume **1,274/1,905**;
  1.800/1.800 campioni ciascuna. Variazioni fra ripetizioni e picchi rimangono documentati.
- Cinque OBJ: rimossi **632 triangoli di area nulla**, aggiunti **720 riferimenti UV mancanti**.
  Conservati 24.808 triangoli visibili, posizioni, normali, materiali, UV già presenti e ingombri.
  Tre generatori Blender usano un finalizzatore deterministico; Blender non è rieseguito.
- Build Debug/Release senza warning; **49/49 CTest** in entrambe (**59,16/14,82 s**);
  tre smoke da 120 frame conclusi con codice 0. Audit GPU Debug con layer disponibile:
  14 controlli sulle catture e un controllo offscreen serializzato, zero warning/errori D3D11.
- Pacchetto per revisione esterna: 39 immagini GPU originali a 1920×1080, 26 coppie,
  metadati, hash e note di ispezione. Non costituisce approvazione artistica. Restano
  righe sull'acqua, ripetizione della foresta lontana e aliasing sui dettagli sottili.

Report completo, dati grezzi e limiti: [GPU_VISUAL_QA_1.04/REPORT.md](Docs/GPU_VISUAL_QA_1.04/REPORT.md).
Il nome 1.04 identifica questa indagine: marker gioco **1.02-dev**, engine **1.01**,
save **v1**, branch e commit precedente invariati; nessun commit, push o tag.

## Baseline reale prima del candidato 1.02

La documentazione precedente si fermava a 36 suite. I sorgenti e i log dell'ultimo overhaul
confermano invece **43/43 suite CTest** passate in Debug e Release, in **45,76 s / 11,77 s**:
[Debug](build/overhaul-final-debug-tests.log), [Release](build/overhaul-final-release-tests.log).
Questi risultati appartengono alla baseline, non ai file modificati durante il nuovo ciclo.

- Mappa giocabile **120×156 metri**, 27 edifici del piano urbano, 17 case, cinque strade, tre ponti
  complessivi e le cinque tappe originali. Il confine non viene ampliato nella 1.02.
- Terreno in 25 patch visive, circa **1120×1120 metri**, con dorsali oltre la valle. Dislivelli
  dolci e canale fluviale allineato al pelo dell'acqua; ghiaia e scisto seguono le rive.
- Cinque specie di albero, tre varianti e tre LOD; chiome vicine con alpha-cutout a due facce,
  profili medi/lontani opachi e masse forestali condivise. Le correzioni a chiome basse e apici
  Far, e le aiuole oltre i portici, appartengono già alla baseline approvata.
- Architettura con profili Porch/Ranch/Craftsman e commerciali/civici, grondaie, finestre profonde,
  camini e dettagli dei tetti. Modelli Blender originali: pannello, cinque prop urbani, idrante
  e cassetta postale; sorgenti `.blend` e generatori conservati.
- Normal mapping, alpha-cutout anche per le ombre, culling del colore/ombre, instancing,
  luce emisferica, cielo/foschia e acqua con UV animate/riflesso del cielo approssimato.
  Golden hour e luce diurna disponibili; **la golden hour approvata non viene cambiata**.
- Qualità Low/Medium/High con distanze/densità e ombre scalabili; FXAA resta abilitato nel gioco.
  Contatori CPU/renderer e timestamp GPU sono reali, con campioni ritardati identificati.
- Layout correnti CPU/HLSL: `MaterialConstants` **64 byte**, `FrameConstants` **416 byte**,
  post-process **32 byte**. Le dimensioni 32/384 citate nei registri storici sono superate.

Catture 1080p precedenti: `build/overhaul-third-captures/`. Benchmark:
`build/overhaul-final-benchmark/benchmark-summary.csv`. Su GTX 1080 Ti / Ryzen 7 9800X3D,
1920×1080 High, VSync off, media CPU/GPU: Main Street **1,649 / 1,633 ms**, vista sopraelevata
**1,423 / 1,417 ms**, fiume **1,412 / 1,409 ms**. Sono tre viste campionate, non una garanzia
per tutta la mappa o una misura della latenza dei controlli.

## Ash Valley 1.02-dev: implementato e verificato

Implementato nel runtime, compilato e verificato in Debug e Release:

- **Cinque corpi laterali residenziali** da 1,55×3 metri su Maple Street, Riverbend e Cedar Lane,
  con tre coperture diverse, clapboard geometrico, finestre realmente aperte nella parete,
  vetri arretrati, plinti e grondaie. Hanno collisioni e sono volumi chiusi, non nuove stanze.
- **Otto segnali** con PNG originali e sostegni fisici; **cinque recinzioni** con singole tavole
  smussate, collocate sui fianchi lasciando liberi gli ingressi; **sei riparazioni dell'asfalto**
  con sagome e UV metriche. `TownDetailPlan` separa le posizioni curate dalle mesh.
- **Sette piazzole carrabili in ghiaia** oltre i portici e accanto ai vialetti, tre pannelli
  originali nelle vetrine di ferramenta, diner e ufficio postale, **35 ciuffi d'erba** ai piedi
  delle recinzioni che usano densità/distanza del sistema vegetativo esistente.
- **Mappa cittadina realmente leggibile** su Main Street: illustrazione generata dal piano
  effettivo di 27 edifici e cinque strade. Riusa cornice/tetto del pannello Blender, filtrando le
  scritte dell'avamposto; nessuna nuova esecuzione Blender è attribuita a questo ciclo.
  E, dal lato frontale entro 2,8 metri, mostra indicazioni nel titolo per 12 secondi senza
  avanzare la quest o cambiare il formato dei salvataggi.
- Tre nuove suite CPU: `NeighborhoodGeometryTests`, `StreetDetailGeometryTests`,
  `TownDetailPlanTests`, **cinque casi ciascuna**. Il totale registrato sale da **43 a 46 suite**;
  i 15 casi CPU passano insieme alla regressione addizionale delle tavole (16 casi nuovi totali).
  Il runtime verifica prossimità/lato della mappa, collisione e compatibilità save.

File e dettagli nel [milestone visivo](Docs/VISUAL_MILESTONE_1.02.md). Nessuna modifica alla luce
approvata, alle chiome/LOD, al confine giocabile o alle cinque tappe originali.

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
**Verifica finale 1.02-dev: build Debug/Release senza warning; 46/46 suite CTest in entrambe**,
**60,42 s Debug / 13,39 s Release**. Log:
[Debug](build/1.02-debug-tests-final.log), [Release](build/1.02-release-tests-final.log),
[build Debug](build/1.02-debug-build-promoted.log), [build Release](build/1.02-release-build-promoted.log).
Ash Valley Debug/Release e HollowGame Release completano **120 frame ciascuno**, codice 0.

**13 catture GPU 1920×1080** sono state ispezionate. L'audit Debug ha il debug layer disponibile:
inizializzazione più 13 viste, **14 controlli con zero warning/errori D3D11**. Il benchmark Release
non ha il debug layer disponibile: non viene presentato come un controllo delle sue diagnostiche.
Le correzioni osservate includono corsi clapboard sopra le aperture, arretramento della pelle
per evitare z-fighting, pannelli proporzionati e pali coerenti col collider.

Catture finali e prove: [Docs/VisualMilestone1.02/](Docs/VisualMilestone1.02/), con PNG,
CSV, log e inventario dei file `change-inventory.json`. Origine: `build/1.02-final-captures/`.
Benchmark finale: `build/1.02-final-benchmark/`, stesso metodo della baseline (1920×1080,
VSync off, 20 warmup, 120 frame misurati, tre viste × tre qualità, senza build/test in parallelo).

High, media CPU/GPU in ms: Main Street **1,659 / 1,578**, elevata **1,696 / 1,653**,
fiume **1,534 / 1,436**. Rispetto alla baseline, il costo medio massimo nelle viste High è
**+0,273 ms CPU / +0,237 ms GPU** sulla vista elevata; il suo p95 GPU aumenta di **0,934 ms**.
Il maggior dettaglio aggiunge fino a **50 draw call colore e 69 ombre** nelle viste High.
Tutti i nove casi misurati restano sotto il budget obiettivo 16,67 ms anche al p95; non è una
conclusione su qualsiasi situazione del mondo e la variazione non è attribuita interamente ai
contenuti. Contatori completi e confronto prima/dopo nel [report](Docs/VISUAL_MILESTONE_1.02.md).

SHA-256 dei sei sorgenti congelati (luce, natura, terreno, distribuzione vegetale, piano urbano,
mondo/salvataggi) invariati; l'intera cartella `Engine/` è invariata rispetto alla copia pre-ciclo.
Nessun commit o push; le modifiche locali preesistenti sono conservate.

## Limiti ancora aperti

Il materiale rimane diffuse/Blinn-Phong con normali: roughness, metallic e AO di un PBR completo
non sono implementati. L'acqua è opaca e usa riflessi del cielo approssimati, senza rifrazione o
riflessi della scena. Non ci sono cascaded shadows, TAA, nuvole volumetriche o ciclo giorno-notte.
Le collisioni del percorso sono AABB; le colline esterne non sono un heightfield fisico esplorabile.

Rimane aliasing sui bordi sottili del rivestimento, soprattutto di scorcio; l'eventuale
componente delle ombre non è stata isolata con un confronto dedicato. Il testo
della mappa non è leggibile da lontano: avvicinamento e interazione E sono disponibili.
Allocazioni per frame e uso VRAM completo non sono stati profilati.

Gli edifici hanno accessi, ma gli interni non sono arredati. Mancano NPC, traffico, veicoli
guidabili, HUD/inventario interno, audio end-to-end e puzzle narrativi. I cinque obiettivi sono
ancora una progressione di prova. Filtri/sensori fisici, rotazioni animate, query fisiche e
hot reload degli handle mantengono i limiti indicati nel registro storico; questo ciclo non ne
rivendica la soluzione.

## Registri storici — risultati delle rispettive revisioni

Le sezioni seguenti conservano lo sviluppo precedente. Numeri di test, layout e funzionalità
indicate allora come mancanti descrivono quei passaggi; lo stato corrente è quello riportato sopra.

## Registro storico: primo ambiente della West Virginia contemporanea

L'autore ha confermato l'epoca contemporanea e fornito una reference naturalistica. Direzione
e priorità artistiche sono fissate in [ART_DIRECTION.md](ART_DIRECTION.md); gli originali di confronto
sono in `ArtSource/AshValley/References/` e non sono usati come texture.

Il gioco ora include:

- Terreno visivo con rilievi attorno alla valle, sentiero sterrato, ruscello incassato e ponte a tavole.
- Circa 200 alberi ramificati con foglie geometriche, sottobosco, erba e rocce con variazioni determinate
  dal seed. Le mesh vengono condivise e inviate attraverso l'instancing esistente.
- Edifici in legno con vere aperture, portici allineati alle porte e tetti a due falde di lamiera;
  utenze, radio e pannelli indicano l'ambientazione contemporanea.
- Otto albedo originali 512×512; generatore riproducibile in `Tools/generate_valley_textures.py`.
- Pannello dell'avamposto creato in Blender 5.2: 3.428 triangoli, otto materiali OBJ/MTL, sorgente
  modificabile `ArtSource/AshValley/ranger_noticeboard.blend`. Importato e disegnato nel runtime.
- Cielo con gradiente, sole e alone e nebbia radiale in luce lineare, entrambi opzionali nell'engine.
  I percorsi disabilitati conservano i risultati precedenti; layout CPU/HLSL del frame a 384 byte.
- Collisioni separate per suolo, letto del ruscello e ponte; salvataggi validi anche nel letto del
  ruscello. Porte e portici sono attraversabili e verificati con il controller reale.

Al termine di quel passaggio l'ambiente era ancora stilizzato, con materiali e vegetazione procedurali. Non
raggiunge la qualità naturalistica della reference. Il terreno fisico rimane a box; materiali PBR
completi, normali di dettaglio, LOD/culling, alpha-cutout e anti-aliasing richiedevano altro lavoro;
normal map e FXAA sono stati aggiunti nell'ampliamento corrente documentato sopra.

Verifica finale sui sorgenti di questo passaggio:

- Build Debug e Release riuscite senza warning.
- **32/32 suite CTest passate in entrambe**, Debug 21,50 s, Release 5,52 s.
- Nuove suite: NatureGeometry (7 casi), RuralGeometry (5), ValleyLandscape (2), FogRender (5), SkyRender (6).
- Runtime esteso a 5 casi: percorso completo, Blender realmente incluso nella lista di disegno,
  ripristino di gioco/camera, file corrotti, confini, letto del ruscello e ingresso nelle due case.
- Corretto il vecchio test dei container immagini per attraversare le sottocartelle e verificare
  anche le nuove texture, anziché tentare di aprire una directory come file.
- Fotogrammi acquisiti dal vero render target e ispezionati: `Docs/AshValley-west-virginia-outpost.png`,
  `Docs/AshValley-west-virginia-bridge.png`, `Docs/AshValley-west-virginia.png`.
- Log: `build/visual-debug-build.log`, `build/visual-debug-tests.log`,
  `build/visual-release-build.log`, `build/visual-release-tests.log`.

La priorità artistica allora prevista era rifinire avamposto e ponte come porzione completa e coerente
del gioco prima di estendere la stessa qualità al resto della valle. I problemi engine elencati
più sotto, non coinvolti da questo passaggio, rimangono aperti.

![Avamposto, fotogramma del runtime aggiornato](Docs/AshValley-west-virginia-outpost.png)

## Registro della precedente base giocabile

## Punto di partenza ricostruito

L'ultimo commit è `56c8b6b`, Hollow Engine 0.12. Tutto il lavoro successivo era locale:
32 file tracciati modificati, circa 2.400 righe di differenza e numerosi sorgenti nuovi non tracciati.
Questi dati descrivono l'inizio della verifica, prima delle modifiche di questo incremento.
Le cartelle `HollowEngine-verify` e `HollowEngine-transfer` non sono state usate come sorgente principale.

Il marker pubblico era già `1.00`, ma `AshValley.exe` e `HollowGame.exe` compilavano gli stessi
sorgenti e costruivano entrambi la demo delle casse. `ValleyWorld` aveva nomi delle zone, inventario,
flag e serializzazione CPU: non era mai istanziato dal gioco. F5/F9 non erano collegati. La base
compilava e superava 25/25 suite Debug; quel risultato non verificava un percorso di gioco completo.

Una copia dei sorgenti preesistenti, inclusi quelli non tracciati, è stata salvata nella cartella
`Backups` superiore: `HollowEngine-before-resume-20261022-151408.zip`. Non sono stati eseguiti reset,
stash, cambi di branch, commit o push.

## Implementato in questo incremento

| Area | Comportamento verificato |
| --- | --- |
| Runtime separato | `AshValley` usa `AshValleyGame`; `HollowGame` mantiene la demo tecnica |
| Mondo | Strada, avamposto, ponte coperto, fattoria, binari, torre e alberi con mesh/materiali condivisi |
| Giocatore | Corpo cinematico AABB, movimento normalizzato relativo allo yaw, gravità, salto, muri, suolo e soffitti |
| Camera | Segue il corpo e interpola tra passi fisici; non altera la posizione autorevole salvata |
| Progressione | Cinque interazioni ordinate entro portata; inventario/flag aggiornati, segnalatori spenti |
| Riscontro visibile | Titolo con zona, avanzamento, prossima tappa, distanza ed esito F5/F9 |
| Persistenza | Salvataggio su disco versionato; creazione cartella, sostituzione atomica Windows e ripristino del corpo/camera |
| Caricamento | Validazione completa prima di cambiare partita; rifiuto corruzione e posizioni fuori mappa; confini fisici inclusi |
| Post-processing | Corrette UV che prima ritagliavano e capovolgevano il fotogramma; regressioni GPU con confronto pixel |
| Avvio | Configurazione e salvataggi relativi all'eseguibile; smoke test fallisce se non renderizza un frame |

Le cinque località sono blockout da esplorare, con interazioni dimostrative. Non sono cinque livelli
finiti: mancano puzzle concreti, narrazione, strumenti utilizzabili, audio e contenuti artistici finali.
Il marker storico `1.00` è conservato senza dichiarare il gioco completo.

## Verifiche effettive

- Compilazione Debug e Release riuscita; nessun warning nei log finali.
- **Debug: 27/27 suite CTest passate** in 19,48 secondi.
- **Release: 27/27 suite CTest passate** in 4,63 secondi.
- `PlayerControllerTests`: 9 casi, inclusi collisioni, salto, soffitto, teleport, diagonali e 30/60/144 fps.
- `AshValleyGameTests`: 11 casi, inclusi percorso ordinato, portata, formato/versioni, precisione float,
  file corrotti, lettura/scrittura, sostituzione e conservazione del vecchio file su errore.
- `AshValleyRuntimeTests`: 3 casi, inclusi cammino senza teleport attraverso tutti gli obiettivi,
  salvataggio da cartella inesistente, ripristino reale, caricamenti respinti e salvataggio al confine.
- `PostProcessTests`: 5 casi con identità dell'intero frame, esposizione/contrasto, alpha, toggle e resize.
- Acquisizione e ispezione visiva del vero render target: `Docs/AshValley-playable-blockout.png`.
- Avvio automatico di `AshValley` Debug/Release e `HollowGame` Release dalla cartella superiore:
  tutti completano due frame e chiudono con codice 0, trovando gli asset accanto all'eseguibile.

I log locali sono `build/resume-debug-build.log`, `build/resume-debug-tests.log`,
`build/resume-release-build.log`, `build/resume-release-tests.log`. Il test GPU runtime controlla
anche l'assenza di warning/errori D3D11 quando il debug layer è disponibile.

## Hollow Engine: cosa c'è e cosa resta

Sono presenti scena gerarchica, trasformazioni in cache, importazione OBJ/MTL, texture, materiali,
illuminazione, instancing D3D11, ombre direzionali, post-process opzionale e fisica a box con passo
fisso. Il nuovo gioco usa questi percorsi reali.

L'audit ha trovato lavoro da completare, da non confondere con feature finite:

1. **Filtri collisione e sensori**: lo sweep contro gli statici non applica ancora in modo coerente
   le maschere; il solver sovrascrive l'azzeramento della massa effettiva dei sensori. Inoltre rimozione
   e pruning non puliscono tutti i contatti sensore. Servono una regola condivisa per i solidi e test
   che attraversino davvero un sensore e un collider mascherato. Il prototipo usa solidi ordinari.
2. **Animazione**: esiste valutazione CPU, ma la rotazione dei keyframe non è interpolata; manca GPU skinning.
3. **Query fisiche**: `RaycastAabb` è dichiarata senza implementazione; il gioco non la usa.
4. **Audio e strumenti**: audio end-to-end, editor completo e terreno heightfield sono assenti.
5. **Hot reload**: invalidazione della cache; gli handle già assegnati non si aggiornano automaticamente.

## Lavori aperti della base funzionale

1. Chiudere filtri/sensori e query fisiche con regressioni sul comportamento reale.
2. Aggiungere HUD interno, inventario e testi d'interazione; rendere utilizzabili lanterna/radio/diario.
3. Trasformare le cinque interazioni in puzzle e cambiamenti visibili del mondo.
4. Definire e produrre gli asset definitivi, poi audio e atmosfera.
5. Stabilire criteri espliciti per chiamare il risultato "v1 giocabile" e verificarli sul percorso completo.

Per provare subito: [manuale](ASH_VALLEY_1.0_MANUAL.md) e launcher `Gioca-Ash-Valley.cmd` nella cartella superiore.
