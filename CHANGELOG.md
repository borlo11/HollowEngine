# Changelog — Ash Valley / Hollow Engine

I numeri indicano incrementi del progetto in sviluppo, non un gioco completo. I risultati delle
revisioni locali sono conservati con i rispettivi log; nessun commit o push è parte di questi cicli.

## Non rilasciato — indagine GPU/QA candidata 1.04, 23 ottobre 2026

**Nessuna promozione: Ash Valley 1.02-dev / Hollow Engine 1.01.**

- Corretto il consumo asincrono del profiler: ogni completamento è conservato con ID e tick
  originali; errori e backpressure sono contati. Decoder verificato, cambio sessione sicuro,
  fasi ordinate, svuotamento finale e tempi CPU Draw/Present distinti.
- Benchmark confrontabili presented/offscreen/serialized, VSync on/off, geometria vuota e
  limiti CPU 120/240 Hz. 99 casi, 53.207/59.400 campioni misurati: tutti i 6.193 mancanti
  sono nell'offscreen non limitato. Nessun errore query, campione disjoint/invalido o overflow.
- Calibrazione reale senza rendering dimostra che GPU elapsed include pause di invio interne;
  4,16 ms è riprodotto con VSync on. Non è una misura di GPU busy; la causa precisa dello
  storico VSync-off non è isolata. Nessuna accelerazione del renderer dichiarata.
- Ripuliti ranger_noticeboard, pickup_truck, fuel_pump, diner_sign e postal_mailbox:
  632 facce degeneri eliminate, 720 riferimenti UV aggiunti, geometria visibile conservata.
  Finalizzatore integrato in tre esportatori Blender, senza rieseguire Blender.
- Due suite nuove: `GpuProfilerTests` (sette casi) e `AshValleyObjAssetTests` (tre casi).
  **49/49 suite Debug/Release**, build senza warning, tre smoke da 120 frame; audit Debug
  con layer disponibile e zero warning/errori D3D11.
- Esportate 39 immagini GPU 1080p/26 coppie per revisione esterna, con provenienza, hash,
  parametri storici mancanti esplicitati e ispezione reale. Nessun nuovo intervento artistico.

[Report completo, risultati per vista e dati grezzi](Docs/GPU_VISUAL_QA_1.04/REPORT.md).

## Ash Valley 1.02-dev — verificata il 22 ottobre 2026

**Versione gioco 1.02-dev verificata. Hollow Engine rimane 1.01.**

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
Implementato, integrato e verificato in Debug e Release:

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
  i 15 casi CPU passano in entrambe le configurazioni insieme alla campagna completa.
  Il runtime aggiunge copertura per prossimità/lato della mappa, collisione e compatibilità save.

Correzioni emerse dalla revisione GPU: corsi clapboard continui sopra porte/finestre, pelle
arretrata di 0,001 unità locali rispetto alle cornici, pannelli delle vetrine con proporzioni
1,6 e pali dei segnali allineati ai collider. Una regressione dedicata porta a 16 nuovi casi CPU.
**Verifica finale sui binari 1.02-dev:** build senza warning e **46/46 suite** in Debug/Release,
**60,42 / 13,39 s**; tre avvii da 120 frame con codice 0. Tredici catture 1080p ispezionate;
audit Debug con layer disponibile e zero warning/errori in 14 controlli. Il layer del benchmark
Release è indisponibile. Media High CPU/GPU: Main **1,659/1,578**, elevata **1,696/1,653**,
fiume **1,534/1,436 ms**. Costo medio High massimo +0,273 CPU/+0,237 GPU ms nella vista elevata;
il p95 GPU cresce fino a +0,934 ms. Misura campionata, non una garanzia prestazionale globale.

Log, 13 immagini, benchmark prima/dopo, p95 e contatori nel [milestone visivo 1.02](Docs/VISUAL_MILESTONE_1.02.md).

Conservati come vincoli: area 120×156 metri, 27 posizioni del piano urbano, cinque tappe,
salvataggi versione 1, golden hour e geometrie approvate di terreno/chiome/LOD.
Il ciclo usa rendering, materiali e pipeline Blender esistenti; non rivendica un nuovo PBR.

## Ash Valley 1.01-dev / Hollow Engine 1.01 — overhaul verificato

- Terreno a patch e paesaggio remoto, corso fluviale e rive allineati all'acqua; pendii addolciti.
- Cinque specie vegetali, varianti, tre LOD, cutout vicino, masse forestali lontane; chiome basse
  e apici Far corretti, aiuole spostate fuori dalle verande.
- Profili architettonici, finestre profonde, camini, grondaie, dettagli dei tetti e riferimento civico.
- Modelli Blender di idrante/cassetta postale, cavi curvi, cordoli e aiuole originali.
- Engine: materiali cutout/a due facce anche nelle ombre, acqua con UV animate/Fresnel del cielo,
  luce emisferica, qualità delle ombre, frustum culling, contatori e timestamp GPU.
- Golden hour e configurazione diurna; qualità Low/Medium/High e controlli F6/F7.
- **43/43 suite CTest** passate Debug/Release (**45,76 / 11,77 s**). Log:
  `build/overhaul-final-debug-tests.log`, `build/overhaul-final-release-tests.log`.
- Catture reali 1080p: `build/overhaul-third-captures/`; benchmark nove combinazioni vista/qualità:
  `build/overhaul-final-benchmark/`. High Main Street: CPU **1,649**, GPU **1,633 ms** medi.

## Ash Valley 1.01-dev — precedente ampliamento urbano

- Mappa giocabile 120×156 metri, 27 edifici e cinque strade; due ponti oltre al ponte originale.
- Cinque prop Blender, materiali urbani, tredici normal map e UV metriche; normal mapping e FXAA.
- **36/36 suite CTest** Debug/Release. Log `build/town-{debug,release}-tests.log`;
  catture `Docs/AshValley-town*.png`. Questo è uno stato precedente all'overhaul 43/43.

## Passaggi storici 1.00

- Ambiente iniziale degli Appalachi e pannello Blender: **32/32 suite** nelle due configurazioni.
- Runtime di Ash Valley separato dalla demo, controller, cinque tappe e salvataggi: **27/27 suite**.
- Il vecchio marker 1.00 era già presente nella demo prima dell'integrazione del gioco.

Dettagli e limiti storici: [MILESTONE_PROGRESS.md](MILESTONE_PROGRESS.md) e
[STATO_PROGETTO.md](STATO_PROGETTO.md).
