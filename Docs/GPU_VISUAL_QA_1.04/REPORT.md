# Ash Valley — indagine GPU e QA visiva finale, candidato 1.04

**23 ottobre 2026. Implementazione tecnica completata e verificata; nessuna promozione di versione.**
Marker effettivi: **Ash Valley 1.02-dev / Hollow Engine 1.01**, CMake principale `1.1.0`, save v1.
Branch `hollow-0.13-0.17`, HEAD `56c8b6b`, modifiche nel working tree. Il nome 1.04 identifica
questa richiesta e le prove esportate. Non sono eseguiti commit, push, reset, clean, stash,
cambi di branch o tag. Nessun nuovo overhaul artistico.

Il profiler ora conserva tutti i completamenti disponibili e li associa al frame CPU corretto.
I circa 4,16 ms possono rappresentare un intervallo condizionato dal pacing, non puro lavoro
grafico. Una calibrazione senza rendering dimostra che una pausa di invio interna ai timestamp
è inclusa nella misura. **La precisa causa esterna dello storico 4,16 ms con VSync dichiarato
off rimane non isolata.** Non viene rivendicata un'accelerazione del renderer.

## Consegne consultabili

- [Galleria prima/dopo 1080p](comparisons/index.html), [ispezione reale](comparisons/visual-inspection.md),
  [manifest di provenienza](comparisons/manifest.json).
- [Pacchetto visivo per revisione esterna](../AshValley-Visual-QA-1.04-review.zip): 39 PNG originali,
  26 coppie, HTML autonomo, metadati e log; 75.020.977 byte, 53 file.
  SHA-256 `4887c5d2b4becfb4af396941baaa9d610f2ff1c17bf107000f2837a0bd23990a`.
- [Pacchetto tecnico esportato](../AshValley-GPU-Profiling-1.04-evidence.zip): report, tutte le
  misure, calibrazione, log, prove asset, inventario e sorgenti degli strumenti diagnostici.
  Hash e contenuto in [package-manifest.json](package-manifest.json).
- [Tutti i risultati per caso](profiling/all-results.csv), [ripetizioni e aggregati](profiling/repeat-summary.json),
  [riconciliazione indipendente](profiling/validation.json), [istogrammi a 0,1 ms](profiling/histograms-0.1ms.json),
  [grafico delle distribuzioni](profiling/gpu-timing-distributions.svg).
- [Revisione tecnica indipendente](validation/independent-review.md),
  [inventario completo dei cambiamenti](change-inventory.json), [conservazione dello stato](preservation-check.json).

## A. Correzioni confermate e ambito delle misure

### Difetti trovati

1. La vecchia raccolta poteva risolvere diverse query nello stesso giro, pubblicando soltanto
   il campione più recente in `Latest()`. I completamenti precedenti erano persi per le
   distribuzioni del benchmark. Il benchmark finale usava inoltre solo `Latest()` e non
   svuotava la coda alla fine: la baseline ripetuta in questa indagine conserva 597/600 campioni
   per ciascuno dei nove casi, senza i tre frame finali.
2. Gli errori delle letture dei timestamp potevano essere trattati come dati non ancora pronti,
   lasciando occupato lo slot indefinitamente. Ora gli HRESULT falliti liberano lo slot e
   incrementano un contatore distinto.
3. Ripetere `Enable(true)` poteva abbandonare un intervallo aperto; i cambi di stato sono ora
   idempotenti. Disabilitare nel mezzo di un intervallo viene rifiutato esplicitamente.
4. Fasi omesse o ripetute potevano lasciare timestamp della precedente occupazione dello slot.
   Le fasi omesse ricevono un nuovo estremo ordinato; richiami duplicati/inversi sono contati
   e non sovrascrivono una misura già emessa.

### Implementazione integrata

`GpuProfiler::Poll()` usa soltanto `GetData(DONOTFLUSH)`: non attende e non invia lavoro forzatamente.
`ConsumeCompleted(span)` espone una coda fissa di 256 campioni, senza allocazioni per pubblicazione,
conservando anche completamenti più vecchi arrivati dopo uno recente. `Latest()` resta compatibile
come istantanea da visualizzare. Sei slot query originali, nessun aumento nascosto della capacità.
Saturazione degli slot, overflow della coda, errori, disjoint, timestamp invalidi e fasi errate
sono contati separatamente. Tick a 64 bit e frequenza originali vengono esportati; la sottrazione
intera precede la conversione in virgola mobile.

Il renderer aggiunge tempo CPU di Draw e Present separati. Swap chain e `Present(vsync ? 1 : 0, 0)`
restano invariati. Il benchmark raccoglie ogni completamento, esegue il join sul suo ID sorgente,
registra la latenza di osservazione e svuota le query con timeout dopo la campagna. CSV e readback
sono scritti fuori dagli intervalli misurati. Ogni nuovo caso azzera sessione e cronologia LOD.

Sono disponibili tre modalità diagnostiche complete:

| Modalità | Invio / sincronizzazione | Significato |
|---|---|---|
| presented | Passaggi originali e Present | Comportamento della finestra e interazione con pacing/compositor |
| offscreen | Stessi passaggi verso una texture distinta; Flush, nessun Present/readback | Controllo senza backbuffer da presentare; senza cap può saturare le query |
| serialized | Offscreen e completamento atteso dopo ogni frame | Campionamento completo; il tempo CPU include l'attesa diagnostica esplicita |

Il GPU interval comprende ombre, scena e post-process, termina **prima di Present**, e non
comprende gli attesi CPU/cap inseriti dopo quel confine. Tuttavia è un intervallo trascorso
fra comandi sulla timeline GPU: può includere attese di risorse, sincronizzazione o vuoti
di invio CPU/driver compresi fra i due estremi. **Non è un contatore di occupazione fisica GPU.**
Present CPU e GPU elapsed possono sovrapporsi: sottrarli uno dall'altro non è corretto.

`cpu_ms` misura il lavoro CPU del ciclo, con eventi/input, hot reload, Tick, Prepare e rendering,
escludendo le attese diagnostiche e il cap. `cpu_frame_ms` include raccolta query, eventuale
attesa serializzata e cap. `cpu_interval_ms` misura la distanza fra due inizi consecutivi.
Le tabelle seguenti usano **cpu_frame_ms**, salvo dove indicato diversamente. Il cap è separato
anche in `pace_wait_ms`. Le prove con geometria vuota mantengono Prepare del mondo, cielo,
clear e post-process: non sono un controllo di CPU vuota.

### Calibrazione diretta del significato dei timestamp

`GpuTimestampCalibration` crea solo un device hardware D3D11 e il profiler di produzione:
nessuna finestra, swap chain, draw call, shader o rendering. Prima della pausa interna controlla
che il timestamp iniziale sia realmente eseguito, così il vuoto di invio cade dentro gli estremi.
La stessa osservazione è eseguita nei controlli. Richiesta pausa 4 ms, durata effettiva esportata
senza arrotondarla alla richiesta; nessun test portabile impone soglie temporali sull'hardware.

| Caso | Validi | Pausa CPU effettiva mediana / P95 | GPU elapsed mediana / P95 |
|---|---:|---:|---:|
| Nessuna pausa | 120/120 | 0 / 0 ms | 0,031856 / 0,073099 ms |
| Pausa dentro gli estremi GPU | 120/120 | 4,483600 / 4,994235 ms | 4,571696 / 5,103514 ms |
| Pausa dopo gli estremi GPU | 120/120 | 4,455150 / 4,977905 ms | 0,060400 / 0,189645 ms |

Tutti i 360 campioni validi, zero errori/disjoint/invalidi/overflow/query pendenti.
Questa prova dimostra direttamente l'inclusione di un vuoto interno anche senza lavoro grafico;
la pausa esterna non viene sommata meccanicamente. [Dati grezzi](profiling/calibration/calibration-frames.csv),
[riepilogo](profiling/calibration/calibration-summary.csv), [log](profiling/calibration/calibration.log).

## Misurazioni Release 1080p

Hardware effettivo: NVIDIA GTX 1080 Ti, driver **582.66**; AMD Ryzen 7 9800X3D;
31,056 GiB di memoria fisica disponibili al sistema. Output nominale **240 Hz**; DWM registra
`10000000/41710` Hz, circa 239,75 Hz. Swap chain windowed FLIP_DISCARD, due buffer, flags 0.
Non sono modificati impostazioni driver, refresh, modalità di presentazione o clock.

Tre camere fissate, qualità Low/Medium/High, golden hour esistente, tempo visivo 5 s,
1920×1080 realmente verificati sul viewport; 120 frame di warmup e 600 misurati per caso.
Nessun'altra campagna GPU eseguita in parallelo. I clock non sono bloccati: nei tre run offscreen
con cap aggiunti, prima/dopo sono 1518→1835, 1835→1885, 1885→1885 MHz, memoria 5508 MHz.
Questa osservazione sostiene un contributo dello stato energetico alla variabilità; non isola
la causa di ogni campione lento. Tutti i run freddi e i picchi sono conservati.

### Completezza e correttezza

**99 casi, 59.400 record CPU, 53.207 campioni GPU misurati associati correttamente.**
I raw CSV includono anche warmup: **64.790 completamenti** controllati indipendentemente,
frequenza osservata 1.000.000.000 Hz, estremi monotoni, conversione tick/ms riconciliata.
Zero errori query, disjoint, invalidi, overflow, query/campioni pendenti dopo drain,
campioni duplicati/non associati o fasi errate in questa campagna.

Le 6.193 misure mancanti sono **tutte** nei 27 casi offscreen non limitati; le sei query
vengono occupate più velocemente di quanto i risultati diventino disponibili. Sono omissioni
esplicite per backpressure, non completamenti nascosti o stime interpolate. Esempio Main High:
109/600, 354/600 e 112/600 validi nei tre run non limitati. Queste distribuzioni selezionate
sono archiviate ma **escluse dalle conclusioni principali di confronto**. Tutti gli altri casi
presented, serialized e con cap hanno 600/600 campioni validi. Non si dichiara completa la
campagna offscreen senza limite. [Verifica di tutti i casi](profiling/validation.json).

### Presented, VSync off: tre ripetizioni complete

Mediana / P95 in millisecondi su tutti i 1.800 campioni per vista; nessun trimming.
GPU elapsed e CPU frame sono misure diverse, non sommate per dedurre FPS.

| Camera High | GPU elapsed mediana / P95 | CPU frame mediana / P95 | Validi | Draw colore / ombre | Triangoli colore / ombre |
|---|---:|---:|---:|---:|---:|
| Main Street | 1,315 / 1,745 | 1,370 / 1,734 | 1800/1800 | 657 / 788 | 560.870 / 607.438 |
| Vista sopraelevata | 1,318 / 1,831 | 1,358 / 1,574 | 1800/1800 | 660 / 788 | 367.728 / 598.246 |
| Hollow Creek / strada | 1,274 / 1,905 | 1,345 / 1,685 | 1800/1800 | 444 / 801 | 480.854 / 643.636 |

I contatori di geometria coincidono esattamente fra tutte le nuove modalità e ripetizioni per
la stessa camera/qualità. Sono draw di geometria dei passaggi colore/ombre, non un conteggio
comprensivo di ogni clear, cielo o fullscreen pass.

| High, variazione fra i tre run | Intervallo delle mediane GPU | Intervallo dei P95 GPU | Massimo conservato |
|---|---:|---:|---:|
| Main Street | 1,259–1,364 ms | 1,382–2,003 ms | 12,183 ms |
| Vista sopraelevata | 1,241–1,346 ms | 1,367–1,928 ms | 6,728 ms |
| Fiume | 1,263–1,348 ms | 1,303–2,044 ms | 7,652 ms |

Quindi le mediane non restano bloccate a 4,16 ms, ma non ogni ripetizione è stabile allo stesso
livello: code e variazioni restano. Main repeat-1 distribuisce 585 campioni sotto 2 ms,
14 fra 2–3,8 e uno oltre 4,6; repeat-2 ne ha 600 sotto 2; repeat-3 ne ha 569 sotto 2,
27 fra 2–3,8, uno fra 3,8–4,6 e tre oltre 4,6. Non viene cancellata una seconda popolazione
o un outlier per costruire un benchmark migliore. Le distribuzioni a 0,1 ms di tutti i 99 casi
sono esportate per esaminare code/multimodalità, senza imporre un modello statistico bimodale.

### Controlli di pacing e presentazione

| Controllo Main High | GPU mediana / P95 ms | CPU frame mediana / P95 ms | Validi |
|---|---:|---:|---:|
| Presented, VSync on | 4,164 / 4,223 | 4,183 / 4,232 | 600/600 |
| Offscreen cap CPU 240 Hz, tre run | 1,448 / 1,832 | 4,167 / 4,622 | 1800/1800 |
| Offscreen cap CPU 120 Hz | 1,811 / 1,834 | 8,334 / 8,380 | 600/600 |
| Presented cap CPU 120 Hz, VSync off | 1,912 / 1,928 | 8,334 / 8,705 | 600/600 |
| Presented VSync off, geometria vuota | 0,071648 / 0,071680 | 4,184 / 4,237 | 600/600 |
| Offscreen, geometria vuota | 0,079840 / 0,079939 | 0,815 / 0,947 | 600/600 |

VSync on riproduce 4,159–4,164 ms mediani GPU nelle tre viste, senza cambiare draw/triangoli.
Present CPU mediano è 2,708–2,728 ms, misurato separatamente. In Main High repeat-1 VSync off,
Draw CPU mediano è 0,450 ms e Present 0,027 ms; con VSync on Draw è 0,434 e Present 2,721 ms.
Il post-process GPU mediano è 0,062464 ms off / 0,052256 on: non è il responsabile del valore
di 4,16 ms. L'aumento principale nel controllo VSync on cade nell'intervallo scena
(3,627 ms contro 0,877 del primo run off), coerente con una pausa interna, non con una semplice
scala sbagliata della frequenza. Non si attribuisce la pausa a uno specifico comando solo da questi dati.

La geometria vuota con Present ha CPU/Present circa 4,182/3,260 ms ma GPU solo 0,072 ms:
l'attesa Present non è sommata universalmente all'intervallo GPU. Il controllo con cap 120 Hz
ha frame CPU di 8,334 ms e GPU circa 1,8–1,9 ms: il cap esterno non viene incluso automaticamente.

Offscreen cap 240 High: Main nei tre run misura 1,821/2,112, 1,448/1,456 e 1,435/1,447 ms
(mediana/P95). Il primo run, più freddo, è incluso. Le altre viste aggregate misurano
1,353/1,605 e 1,383/1,489 ms; 1.800/1.800 ciascuna. La cadenza CPU è circa 4,167 ms,
diversa dal GPU elapsed, e nessuna query va persa.

Serialized High su tre run completi: Main 1,493/2,132, elevata 1,354/1,705,
fiume 1,384/2,001 ms GPU; CPU frame rispettivamente 3,110/4,078, 3,082/3,728 e
3,100/3,710 ms, perché include l'attesa diagnostica. Non rappresenta throughput del gioco.

### Prima/dopo: cosa si può concludere

La [baseline ripetuta con il vecchio profiler](profiling/old-profiler-baseline/benchmark-summary.csv)
misura circa 4,16 ms in tutte le qualità/viste, VSync dichiarato off, 597/600 campioni.
È conservata integralmente, anche nei log, senza reinterpretarla come VSync on.
La nuova campagna fissa tempo visivo e cronologia LOD: i contatori sono equivalenti fra i suoi
99 casi, ma alcuni differiscono dal vecchio harness. Perciò **vecchio/nuovo non è un confronto
isolato di velocità a identico workload**. Il miglioramento certo è l'affidabilità della raccolta
e l'esplicitazione dei limiti; nessuna ottimizzazione degli shader viene attribuita a questa indagine.

L'allineamento con il periodo del display suggeriva pacing e il controllo VSync on lo riproduce.
Calibrazione e offscreen ne chiariscono il significato. La specifica impostazione driver,
compositor o condizione di scheduling responsabile del vecchio run off non è stata isolata;
resta un limite dichiarato. Misurare GPU busy, attribuire ogni stall o garantire FPS globali
richiede un profiler hardware esterno e campagne dedicate, non implementati qui.

## B. Evidenza visiva verificabile

Tre insiemi distinti, 13 prospettive ciascuno:

1. `build/1.03-release-captures`: archivio precedente ai batch di correzione visiva già completati.
2. `build/gpu-qa-investigation/baseline-captures`: scena corretta prima delle modifiche di questa indagine.
3. `build/gpu-qa-investigation/final-captures`: GPU readback finale Debug con layer attivo.

Comprendono Main Street diurna/golden hour, panoramica della valle, vegetazione ripariale,
Hollow Creek, ponte coperto, vista urbana elevata, storefront, residenziale, edificio civico,
mappa, corpo laterale e segnaletica. Tutte **1920×1080**, camera/qualità/preset registrati.
I 39 PNG esportati conservano ogni byte RGB dei PPM originali: nessun ritocco, crop, resize,
correzione colore o immagine sintetica. Galleria HTML portatile senza rete.

Sono stati realmente aperti e ispezionati tutti i 13 baseline e i 13 finali, più i sei storici
dei soggetti richiesti. L'agente principale ha inoltre ricontrollato Main Street e Creek finali.
Nelle viste campionate non sono emerse nuove grandi superfici mancanti, spostamenti di edifici
o prop sospesi. Lo screenshot non certifica collisioni o stabilità temporale dei LOD.

I metadati storici omettono tempo di simulazione/proiezione e valori effettivi del preset:
restano **sconosciuti**, senza fingere un confronto isolato per singolo effetto. Il baseline
immediato è corroborato anche dal sorgente salvato; questo è distinto da un campo runtime
realmente registrato. La cattura finale registra tempo 5 s, FOV verticale circa 1,0472 rad,
aspect 1,77778, near 0,1, far 1100. Entrambe le sessioni immediate hanno lo stesso fingerprint
SHA-256 dei 51 sorgenti visivi congelati:
`f91a6c27c066ef62c6bf3c6c93c23c101cff617c85a72a15f2f629479bce3267`.

Baseline immediato/finale: 12 viste hanno piccole differenze dichiarate, 0–0,093895% dei pixel;
Community Hall è identica. Le differenze non sono rimosse e non sono attribuite tutte a una
causa dalla sola immagine. L'aggiunta degli UV prima assenti è l'unica integrazione di superficie
degli asset; forma, normali e UV già presenti sono conservati.

**Problemi visivi residui, già presenti:** righe parallele marcate sull'acqua; silhouette
forestali lontane ripetute; aliasing di cavi/cornici; gruppi di foglie vicine grandi;
ingressi/vetrine con interni poco arredati. La camera Community Hall è troppo vicina e taglia
la facciata superiore, conservata per confrontabilità. Nessuna approvazione artistica nuova.
Il pacchetto serve alla revisione esterna; non usa effetti o cambi di luce per mascherare questi limiti.

## C. Warning OBJ risolti alla fonte

| Asset | Degeneri prima → dopo | Angoli UV mancanti prima → dopo | Triangoli validi conservati |
|---|---:|---:|---:|
| ranger_noticeboard.obj | 0 → 0 | 60 → 0 | 3.428 |
| pickup_truck.obj | 408 → 0 | 660 → 0 | 11.468 |
| fuel_pump.obj | 96 → 0 | 0 → 0 | 3.332 |
| diner_sign.obj | 80 → 0 | 0 → 0 | 3.392 |
| postal_mailbox.obj | 48 → 0 | 0 → 0 | 3.188 |

Totale: **632 facce di area nulla rimosse**, già ignorate dal loader precedente; **720 riferimenti
UV mancanti aggiunti** sulle sole facce interessate. Tutti i 24.808 triangoli visibili, posizione,
ordine, winding, normali, assegnazione materiali, pivot e bounds sono confrontati contro il backup;
73.704 angoli UV preesistenti identici e cinque MTL byte-identici. Non si sopprime alcun warning
del parser o delle fixture negative. [Prova prima/dopo](assets/obj-warning-cleanup-evidence.json),
[conservazione indipendente](assets/obj-warning-appearance-preservation.json).

`validate_ash_obj_assets.py` controlla e, solo con `--repair`, finalizza gli export in modo
deterministico; una seconda finalizzazione lascia i byte invariati. I tre generatori Blender
richiamano lo stesso finalizzatore per questi cinque export. I due conteggi manifest interessati
sono riallineati. **Blender non è stato rieseguito** e i `.blend` originali non sono modificati:
è verificato l'OBJ finale realmente caricato. Le prove su parser OBJ/MTL e `LoadModelData`
coprono warning, UV/normali, area, materiali, conteggi e ingombri.

## Build, test e runtime finali

| Verifica finale | Esito | Evidenza |
|---|---|---|
| Build completa Debug | riuscita, zero warning compilatore | [log](validation/debug-build-final.log) |
| Build completa Release | riuscita, zero warning compilatore | [log](validation/release-build-final.log) |
| CTest Debug | **49/49**, 59,16 s | [log](validation/debug-ctest-final.log) |
| CTest Release | **49/49**, 14,82 s | [log](validation/release-ctest-final.log) |
| Ash Valley Debug / Release, 120 frame | uscita 0, shutdown riuscito | [Debug](validation/ash-debug-smoke.log), [Release](validation/ash-release-smoke.log) |
| HollowGame Release, 120 frame | uscita 0, shutdown riuscito | [log](validation/hollow-release-smoke.log) |
| 13 catture GPU Debug + inizializzazione | layer disponibile, 14 controlli, zero warning/errori | [log](validation/final-capture-runtime.log) |
| Debug offscreen serializzato Main High | 120/120 misurati, zero errori query e warning D3D11 | [log](validation/debug-offscreen/runtime-hardware.log) |
| Calibrazione hardware senza rendering | 360/360, zero errori | [log](profiling/calibration/calibration.log) |

Le 47 suite preesistenti sono mantenute; aggiunte `GpuProfilerTests` (sette casi) e
`AshValleyObjAssetTests` (tre casi). Test su decoder, errori/letture parziali, precisione,
completamenti fuori ordine, overflow esplicito, hardware/tail drain, fasi e nuova sessione.
I tempi hardware non diventano asserzioni fragili nel CTest. La calibrazione è un target manuale.

Il layer D3D11 è disponibile nelle prove Debug e indisponibile nei run Release: non si dichiara
una convalida del debug layer in Release. Le query risultano drenate e le risorse chiuse
correttamente nei controlli eseguiti; non è una misura completa della memoria/VRAM o un soak
test di durata lunga. Nessun percorso di salvataggio utente è aperto dall'audit. Sorgenti di
input, gameplay, fisica, narrativa e salvataggi restano byte-identici al backup.

`git diff --check` termina con codice 0. Git mantiene avvisi informativi di futura
normalizzazione CRLF→LF in `Assets/README.md`, `README.md`, `D3D11Renderer.cpp`,
`THIRD_PARTY_NOTICES.md` e `LightingMathTests.cpp`: le terminazioni CRLF erano già presenti
nel backup e non vengono normalizzate durante questa indagine. Gli avvisi sono conservati
nel [log](validation/git-diff-check.log) e nella [prova prima/dopo](validation/git-line-ending-evidence.json);
non sono warning di compilazione, asset o D3D11.

## File creati/modificati in questo ciclo

L'inventario confronta il **backup immediato** precedente all'indagine, non il vecchio commit
Git: molte modifiche locali esistevano già. Dei 435 file salvati nessuno viene eliminato.

**Modificati (18 sorgenti/asset/test/pipeline + cinque documenti):**

- `Engine/Renderer/GpuProfiler.h/.cpp`, `D3D11Renderer.h/.cpp`.
- `Tests/AshValleyVisualAccess.h`, `AshValleyVisualAudit.cpp`, `RendererTestAccess.h`, `CMakeLists.txt`.
- Cinque OBJ della tabella e `Assets/Models/AshValley/{town_props,architecture_props}/manifest.json`.
- `Tools/Blender/generate_{ranger_noticeboard,town_props,architecture_props}.py`.
- `README.md`, `Assets/README.md`, `STATO_PROGETTO.md`, `CHANGELOG.md`, `VERSIONE.md`.

**Nuovi sorgenti (11):**

- `Engine/Renderer/GpuTimingValidation.h`.
- `Tests/GpuProfilerTests.cpp`, `AshValleyObjAssetTests.cpp`, `GpuProfilingBenchmark.h/.cpp`,
  `GpuTimestampCalibration.cpp`.
- `Tools/run_gpu_qa.ps1`, `analyze_gpu_qa.py`, `summarize_gpu_qa.py`, `package_visual_qa.py`,
  `validate_ash_obj_assets.py`.

Nuovi artefatti: questa cartella, due ZIP di consegna, misure e catture sotto
`build/gpu-qa-investigation/`. Le configurazioni agenti preesistenti in `.opencode` sono fuori
dall'inventario sorgenti e non vengono attribuite al ciclo. Hash prima/dopo e tutti i percorsi
esatti in [change-inventory.json](change-inventory.json). Tutti i 51 sorgenti Game/shader
congelati, le texture, direzione artistica, manuale, marker versione e CMake principale restano
invariati. [Verifica](preservation-check.json).

Backup preservato: `D:/Andrea/Lavoro/Ash Valley/Backups/HollowEngine-before-gpu-qa-20261023-174447.zip`,
435 file verificati; [manifest iniziale](validation/baseline-source-manifest.json).

## Riproduzione

Dalla radice del repository, con CMake locale e Python disponibile:

```powershell
.tools/cmake-4.4.4-windows-x86_64/bin/cmake.exe --build --preset vs2026-debug --parallel 8
.tools/cmake-4.4.4-windows-x86_64/bin/cmake.exe --build --preset vs2026-release --parallel 8
.tools/cmake-4.4.4-windows-x86_64/bin/ctest.exe --preset vs2026-debug
.tools/cmake-4.4.4-windows-x86_64/bin/ctest.exe --preset vs2026-release
./Tools/run_gpu_qa.ps1 -Output build/gpu-qa-reproduction
python Tools/analyze_gpu_qa.py --root build/gpu-qa-reproduction --output build/gpu-qa-reproduction-analysis
build/vs2026/bin/Release/GpuTimestampCalibration.exe --output build/gpu-qa-calibration-reproduction --frames 120 --gap-ms 4
python Tools/summarize_gpu_qa.py --root build/gpu-qa-reproduction --calibration build/gpu-qa-calibration-reproduction --output build/gpu-qa-reproduction-analysis
python Tools/validate_ash_obj_assets.py
build/vs2026/bin/Debug/AshValleyVisualAudit.exe --capture-only --output build/gpu-qa-reproduction-captures
```

`run_gpu_qa.ps1` accetta `-Frames`, `-Warmup`, `-Repeats` e `-OnlyPattern`; crea tutte le
modalità/controlli con log, CSV e snapshot clock quando `nvidia-smi` è presente. Usare una
nuova directory per distinguere le campagne. Lo script finale può ordinare i controlli
diversamente dai due lanci originari; i singoli log e nomi dei run conservano la provenienza.
La prima campagna non aveva snapshot clock per ogni caso; non vengono inventati a posteriori.

Per esportare nuovamente le immagini disponibili:

```powershell
python Tools/package_visual_qa.py --historical build/1.03-release-captures --before build/gpu-qa-investigation/baseline-captures --after build/gpu-qa-investigation/final-captures --output build/gpu-qa-reproduction-gallery --zip build/AshValley-Visual-QA-reproduction.zip
```

La baseline storica è un archivio esistente, non un'esecuzione ricreata di un vecchio branch.
I parametri assenti restano sconosciuti. Le nuove catture non sostituiscono o cancellano
quelle originali. La revisione artistica esterna rimane distinta dalla verifica tecnica qui documentata.
