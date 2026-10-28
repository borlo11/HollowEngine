# Ash Valley 1.02 — ambiente, integrazione e verifica finale

Data: **22 ottobre 2026**. Repository `D:\Andrea\Lavoro\Ash Valley\HollowEngine`,
branch `hollow-0.13-0.17`. **Ash Valley 1.02-dev / Hollow Engine 1.01**.
Il gioco avanza dalla 1.01-dev dopo integrazione e verifica. Il motore conserva 1.01/CMake 1.1.0:
questo ciclo ne usa i sistemi esistenti senza modificarne sorgenti o API. Salvataggi **versione 1**.

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
**Consegna verificata:** build Debug/Release senza warning; **46/46 suite CTest** nelle due
configurazioni, tre avvii da 120 frame, **13 catture GPU 1080p** ispezionate e benchmark
Release su nove combinazioni vista/qualità. Le prove sono conservate in
[VisualMilestone1.02](VisualMilestone1.02/).

## Audit, baseline e vincoli conservati

La documentazione precedente si fermava a 36 suite e dichiarava mancanti sistemi poi introdotti
nell'overhaul 43/43. L'audit ha controllato sorgenti di rendering, scene, materiali, terreno,
vegetazione, pipeline Blender, immagini e benchmark. La baseline reale era **Ash Valley 1.01-dev**:
43/43 suite nelle due configurazioni, catture in `build/overhaul-third-captures/` e benchmark
in `build/overhaul-final-benchmark/`.

Sono conservati **120×156 metri** giocabili, **27 posizioni urbane**, cinque strade, tre ponti
complessivi e cinque tappe. La golden hour approvata, il terreno corretto, le chiome basse e gli
apici dei LOD Far rimangono invariati. La 1.02 aumenta il dettaglio nelle zone esistenti;
non amplia il confine fisico e non usa il numero degli oggetti come criterio di qualità.

Il [controllo di conservazione](VisualMilestone1.02/preservation-check.json) confronta SHA-256:
**121 file Engine invariati** e sei sorgenti del gioco invariati (`VisualSettings.cpp`,
`NatureGeometry.cpp`, `ValleyLandscape.cpp`, `VegetationPlan.cpp`, `TownPlan.cpp`,
`AshValleyWorld.cpp`). Modifiche locali precedenti preservate; **zero commit e zero push**.

## Implementato nella 1.02

| Area | Implementazione effettiva |
| --- | --- |
| Case | Cinque corpi laterali chiusi da 1,55×3 m, tre coperture distinte, clapboard geometrico, aperture reali e vetri arretrati, plinti e grondaie |
| Collocazione | Maple Street House 1, Riverbend House 1/6, Cedar Lane House 2/6; collisioni dedicate e ingressi originali conservati |
| Segnali | Otto cartelli con sei illustrazioni originali, STOP realmente ottagonale, piastre/sostegni separati e pali fisici |
| Giardini | Cinque recinzioni laterali con tavole smussate, accessi liberi e 35 ciuffi d'erba ai piedi |
| Strade | Sei riparazioni dell'asfalto, sagome contenute e UV metriche; sette piazzole in ghiaia oltre i portici, accanto ai vialetti |
| Commercio | Tre pannelli originali per ferramenta, caffè/diner e ufficio postale |
| Mappa | Illustrazione 1400×1000 generata dal piano effettivo di 27 edifici/cinque strade, in cornice/tetto Blender riutilizzati |
| Interazione | E dal fronte entro 2,8 m: indicazioni nel titolo per 12 secondi, quest e inventario invariati |

`TownDetailPlan` separa collocazione e regole contestuali dalle mesh; `TownDetailScenery` integra
materiali, geometrie e collisioni nel runtime. Le aggiunte residenziali usano sei bucket di
materiale e restano nelle riserve laterali dei giardini. Sono volumi chiusi, non nuove stanze.
Le piazzole interessano parcelle senza aiuole e non pavimentano le verande. Le 35 istanze d'erba
usano distanze e densità del sistema vegetativo esistente.

La mappa legge il piano C++ e verifica conteggi, confini, Main Street e Community Hall prima
di generare l'immagine. La cornice conserva parti reali del precedente OBJ, omettendo scritte
e divisori ranger. **Nessuna nuova esecuzione Blender** è attribuita a questo ciclo; i sorgenti,
modelli e generatori originali restano disponibili. Nessun asset è scaricato.

## Correzioni guidate dalla revisione visiva

Le catture intermedie e finali sono state osservate. Sono stati corretti:

- Corsi clapboard sopra porte e finestre: tutti i frammenti condividono griglia, rilievo e tinta.
- Pelle delle tavole arretrata di **0,001 unità locali**, per eliminare facce coplanari con cornici.
- Pannelli delle vetrine con proporzione **1,6**, entro montanti e traversi.
- Pali dei cartelli spostati di **0,07 m**, per coincidere col volume di collisione.
- Inquadrature supplementari per osservare corpi laterali e segnaletica, oltre alle viste generali.

La luce approvata non viene alterata per mascherare difetti geometrici. Rimane aliasing sui bordi
sottili del rivestimento, soprattutto di scorcio: il rilievo delle tavole può diventare subpixel.
L'eventuale componente delle ombre non è isolata da un confronto acceso/spento, quindi non è
attribuita con certezza alla mappa 2048. Il testo della mappa richiede avvicinamento;
il messaggio con E fornisce le indicazioni anche senza leggere da lontano il pannello.

## Rendering realmente funzionante

Già presente nella baseline: Direct3D 11, diffuse/Blinn-Phong in luce lineare, albedo sRGB,
normal map lineari, alpha-cutout/a due facce anche nelle ombre, luce emisferica, cielo/foschia,
acqua con UV animate e riflesso del cielo/Fresnel, FXAA. LOD con isteresi e frustum culling
sono attivi nel gioco; instancing e mesh forestali condivise riducono le submission.

Layout CPU/HLSL conservati: `MaterialConstants` **64 byte**, `FrameConstants` **416 byte**,
post **32 byte**. Qualità Low/Medium/High per distanze, densità e ombre; F6 cambia luce, F7 qualità.
Non sono introdotti nuovi effetti post-process o un nuovo modello di materiale nella 1.02.

## File nuovi e modificati del ciclo

L'[inventario finale](VisualMilestone1.02/change-inventory.json) distingue il delta di questo ciclo
rispetto alla copia precedente dalle modifiche locali già presenti.

| Gruppo | File |
| --- | --- |
| Nuove geometrie | `Game/NeighborhoodGeometry.h/.cpp`, `Game/StreetDetailGeometry.h/.cpp` |
| Piano e integrazione | `Game/TownDetailPlan.h/.cpp`, `Game/TownDetailScenery.cpp` |
| Runtime esistente | `Game/AshValleyGame.h/.cpp`, `Game/ValleyScenery.cpp` |
| Correzione geometria | `Game/RuralGeometry.cpp`, `Tests/RuralGeometryTests.cpp` |
| Versione gioco | `Game/AshValleyVersion.h` |
| Generatori | `Tools/generate_streetscape_textures.py`, `Tools/generate_town_map.py` |
| Nuove immagini | Dieci PNG in `Assets/Textures/AshValley/Streetscape/` |
| Nuovi test | `Tests/NeighborhoodGeometryTests.cpp`, `Tests/StreetDetailGeometryTests.cpp`, `Tests/TownDetailPlanTests.cpp` |
| QA e build | `Tests/AshValleyRuntimeTests.cpp`, `Tests/AshValleyVisualAudit.cpp`, `Game/CMakeLists.txt`, `Tests/CMakeLists.txt` |
| Documentazione | `STATO_PROGETTO.md`, `ART_DIRECTION.md`, `ASH_VALLEY_1.0_MANUAL.md`, `README.md`, `MILESTONE_PROGRESS.md`, `VERSIONE.md`, `Assets/README.md`, `CHANGELOG.md` e questo report |
| Evidenze | PNG, CSV e log in `Docs/VisualMilestone1.02/` |

## Test e avvii finali

| Controllo | Risultato finale / prova |
| --- | --- |
| Build Debug | Riuscita, zero warning; [log](VisualMilestone1.02/1.02-debug-build-promoted.log) |
| Build Release | Riuscita, zero warning; [log](VisualMilestone1.02/1.02-release-build-promoted.log) |
| CTest Debug | **46/46**, **60,42 s**; [log](VisualMilestone1.02/1.02-debug-tests-final.log) |
| CTest Release | **46/46**, **13,39 s**; [log](VisualMilestone1.02/1.02-release-tests-final.log) |
| Ash Valley Debug | **120 frame, codice 0**; [log](VisualMilestone1.02/1.02-ash-debug-smoke.log) |
| Ash Valley Release | **120 frame, codice 0**; [log](VisualMilestone1.02/1.02-ash-release-smoke.log) |
| HollowGame Release | **120 frame, codice 0**; [log](VisualMilestone1.02/1.02-hollow-release-smoke.log) |
| Audit GPU Debug | Layer disponibile; init + 13 viste, **14 controlli, zero warning/errori**; [log](VisualMilestone1.02/runtime-hardware.log) |
| Benchmark Release | Layer **indisponibile**; non è una verifica delle diagnostiche D3D11; [log](VisualMilestone1.02/benchmark-hardware.log) |
| Conservazione | 121 sorgenti engine e sei sorgenti chiave del gioco invariati; [JSON](VisualMilestone1.02/preservation-check.json) |

Tre suite nuove hanno **cinque casi CPU ciascuna**: `NeighborhoodGeometryTests` verifica
validità, normali/winding, vere aperture, vetri arretrati, riserve/porte, silhouette e input;
`StreetDetailGeometryTests` copre scala/UV dei cartelli, angoli STOP reali, varchi tra tavole,
riparazioni metriche e input; `TownDetailPlanTests` copre collocazioni, strade, ingressi,
recinzioni e prossimità/lato della mappa. Una regressione in `RuralGeometryTests` verifica
continuità di corso, profondità e tinta delle tavole: **16 nuovi casi CPU complessivi**.

Il runtime aggiunge una prova reale della mappa: prompt e messaggio, obiettivi invariati,
save/load, collider e rifiuto dal retro. I test precedenti del controller, delle cinque tappe,
dei ponti/marciapiedi e dei salvataggi restano attivi. Le 43 suite della baseline non sono rimosse.

## Catture finali GPU

Origine `build/1.02-final-captures/`; copia durevole in `Docs/VisualMilestone1.02/`.
Sono **13 PNG 1920×1080** provenienti dal render target del gioco, non render Blender.
Le prime sette camere/ore corrispondono alla baseline; le sei aggiunte controllano dettagli.
Il [manifest CSV](VisualMilestone1.02/captures.csv) registra posizione, yaw/pitch, qualità e contatori.
Le camere sopraelevate sono strumenti QA; non introducono volo nei controlli del giocatore.

| Vista | Immagine |
| --- | --- |
| Main Street, golden hour, quota giocatore | [PNG](VisualMilestone1.02/main-street-golden.png) |
| Main Street, luce diurna | [PNG](VisualMilestone1.02/main-street-daylight.png) |
| Centro sopraelevato | [PNG](VisualMilestone1.02/elevated-survey-golden.png) |
| Fiume e ponti | [PNG](VisualMilestone1.02/river-road-golden.png) |
| Panorama della valle | [PNG](VisualMilestone1.02/valley-panorama-golden.png) |
| Ponte coperto originale | [PNG](VisualMilestone1.02/old-covered-bridge-golden.png) |
| Community Hall | [PNG](VisualMilestone1.02/community-hall-golden.png) |
| Riverbend residenziale | [PNG](VisualMilestone1.02/residential-riverbend-golden.png) |
| Facciata commerciale ravvicinata | [PNG](VisualMilestone1.02/commercial-storefront-golden.png) |
| Vegetazione ripariale | [PNG](VisualMilestone1.02/riverbank-vegetation-golden.png) |
| Mappa della cittadina | [PNG](VisualMilestone1.02/town-map-golden.png) |
| Corpo laterale residenziale | [PNG](VisualMilestone1.02/residential-side-wing-golden.png) |
| Segnaletica del quartiere | [PNG](VisualMilestone1.02/neighborhood-signage-golden.png) |

![Main Street 1.02, cattura reale GPU](VisualMilestone1.02/main-street-golden.png)

![Corpo laterale residenziale e materiali](VisualMilestone1.02/residential-side-wing-golden.png)

## Prestazioni prima/dopo

Hardware registrato: **GTX 1080 Ti**, **Ryzen 7 9800X3D**, circa **31,06 GiB** di RAM fisica
riconosciuta dal sistema. Metodo conservato: **1920×1080**, VSync off, golden hour,
**20 frame warmup + 120 misurati**, tre viste × Low/Medium/High. Nessuna build o suite GPU
in parallelo durante il benchmark finale. I timestamp GPU ritardati sono deduplicati;
i campioni indisponibili non diventano zeri.

Il tempo CPU include eventi/input, hot reload, Tick, PrepareFrame, RenderFrame e Present;
readback e scrittura immagini sono esclusi. Non misura la latenza dei controlli. CSV:
[baseline 1.01](VisualMilestone1.02/baseline-1.01-benchmark.csv),
[risultati 1.02](VisualMilestone1.02/benchmark-summary.csv),
[frame singoli](VisualMilestone1.02/benchmark-frames.csv).

Medie **High**, millisecondi:

| Vista | CPU 1.01 → 1.02 | GPU 1.01 → 1.02 | Δ CPU | Δ GPU |
| --- | ---: | ---: | ---: | ---: |
| Main Street | 1,649 → 1,659 | 1,633 → 1,578 | +0,010 | −0,054 |
| Sopraelevata | 1,423 → 1,696 | 1,417 → 1,653 | +0,273 | +0,237 |
| Fiume | 1,412 → 1,534 | 1,409 → 1,436 | +0,122 | +0,027 |

Percentili **p95 High**, millisecondi:

| Vista | CPU 1.01 → 1.02 | GPU 1.01 → 1.02 |
| --- | ---: | ---: |
| Main Street | 2,132 → 2,018 | 2,039 → 2,233 |
| Sopraelevata | 1,530 → 2,145 | 1,380 → 2,314 |
| Fiume | 1,492 → 1,744 | 1,331 → 2,045 |

Contatori **High**; i triangoli sono quelli inviati ai rispettivi passaggi, non il totale delle
mesh residenti. Le chiamate comprendono anche l'instancing:

| Vista | Draw colore 1.01 → 1.02 | Draw ombre 1.01 → 1.02 | Triangoli colore | Triangoli ombre |
| --- | ---: | ---: | ---: | ---: |
| Main Street | 620 → 657 | 721 → 789 | 615.362 → 622.326 | 642.066 → 657.854 |
| Sopraelevata | 607 → 657 | 720 → 789 | 369.114 → 380.552 | 630.822 → 645.814 |
| Fiume | 422 → 443 | 725 → 794 | 520.288 → 525.588 | 679.696 → 694.688 |

Il maggior dettaglio costa fino a **50 draw colore / 69 ombre** aggiuntive nelle viste High.
Il massimo aumento medio High misurato è sulla vista sopraelevata: **+0,273 ms CPU / +0,237 ms
GPU**; il suo p95 GPU aumenta di **0,934 ms**. La differenza fra mediana/media/p95 mostra
variabilità: non è attribuita con certezza tutta ai contenuti. La discesa della media GPU di
Main Street non dimostra un'ottimizzazione generale del motore.

Tutti i nove casi campionati hanno media e p95 inferiori al budget obiettivo **16,67 ms**.
High finale: media CPU **1,53–1,70 ms**, GPU **1,44–1,65 ms**, p95 GPU **2,04–2,31 ms**.
Questi sono confronti campionati, non una garanzia di 60 FPS in ogni situazione, né una
conclusione di assenza di regressioni nell'intero mondo. **VRAM e allocazioni per frame non
sono state profilate**; non sono dedotte dai timestamp.

## Problemi residui e funzionalità future

Implementati e verificati sono i contenuti e le prove sopra. Restano:

- Aliasing sui bordi sottili del rivestimento, soprattutto di scorcio; eventuale contributo delle
  ombre non isolato. Nessuna cascata/TAA.
- Testo della mappa leggibile avvicinandosi; E offre indicazioni contestuali.
- Interni ancora vuoti; corpi laterali chiusi, nessun NPC, traffico o veicolo guidabile.
- HUD/inventario interno, audio e puzzle narrativi ancora da sviluppare.
- Materiali diffuse/speculare con normali: roughness/metallic/AO di un PBR completo assenti.
- Acqua opaca con riflesso approssimato del cielo, senza rifrazione o riflessi della scena.
- Terreno fisico a box; colline esterne visive, senza heightfield esplorabile.
- Limiti storici di query/filtri fisici, animazione CPU e hot reload degli handle non coinvolti.
- VRAM e allocazioni per frame richiedono una campagna dedicata.

NPC, audio, interni arredati e gameplay narrativo sono **pianificati**, non consegnati da questo
milestone. Il risultato è un avanzamento del prototipo stilizzato: nessuna dichiarazione di
qualità AAA completata o fotorealismo. La documentazione di stato e i registri storici distinguono
la base 1.01, questo incremento 1.02 e gli sviluppi successivi.
