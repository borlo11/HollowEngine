# Ash Valley — audit del mondo e del rendering

22 ottobre 2026. **Batch A**, punto di partenza: Ash Valley / Hollow Engine **1.01 in sviluppo**.
Questo documento distingue la baseline osservata dalle modifiche in corso: non certifica ancora
la nuova milestone, le sue prestazioni o la sua qualità artistica finale.

## Evidenza e vincoli

Esaminati `STATO_PROGETTO.md`, `ART_DIRECTION.md`, `ASH_VALLEY_1.0_MANUAL.md`, piano urbano,
runtime, salvataggi, geometrie, renderer Direct3D 11, materiali, shader, asset OBJ/MTL e PNG,
generatori delle texture e script Blender. Osservati direttamente i fotogrammi GPU
[Main Street 1.01](AshValley-town-main-street.png), [panoramica 1.01](AshValley-town-panorama.png)
e [ponte 1.01](AshValley-town-bridge.png), confrontati con
`ArtSource/AshValley/References/landscape-atmosphere-reference.png`.

La reference serve per composizione, masse vegetali, profondità, rive e relazione fra edifici
e terreno. Le sue costruzioni storiche non definiscono l'epoca del gioco: Ash Valley rimane
una cittadina contemporanea immaginaria della West Virginia, con identità stilizzata propria.

Si conservano i **27 nuovi edifici**, le cinque strade, i tre ponti complessivi e la progressione
originale. L'area giocabile rimane **120 × 156 m**, X −60…60, Z −38…118. Il formato dei salvataggi
resta **v1**. La fisica attuale usa corpi e supporti AABB; non dispone di terreno heightfield.
L'aumento del paesaggio remoto non autorizza automaticamente nuove superfici esplorabili.

Prima di questo intervento è stata conservata la copia
`../Backups/HollowEngine-1.01-town-20261022-170541.zip`: **52.527.005 byte**, 320 file sorgente,
documentazione e asset, comprese modifiche locali. Nessun reset, pulizia distruttiva, commit o push.

## Risultati dell'analisi visiva

| Osservazione nella 1.01 | Conseguenza | Priorità di intervento |
| --- | --- | --- |
| L'intero abitato poggia su un pianoro rettangolare; il rilievo inizia solo oltre i confini | Le colline sembrano una cornice separata dalla cittadina | Dorsali asimmetriche sovrapposte, margini boscosi e scenario remoto continuo |
| Le dorsali vicine sono ampie superfici erbose quasi spoglie | Le viste panoramiche rivelano il limite del mondo | Masse boscose remote economiche e culling basato sulle vere mesh |
| Le chiome condividono una forma sferica lobata e un verde molto uniforme | Alberi leggibili come oggetti ripetuti, con poco spazio fra le foglie | Cinque famiglie di silhouette, spray alpha vicini e LOD opachi distanti |
| Il ruscello è una fascia diritta larga circa 5,3 m | Acqua e ponti hanno poco peso nella composizione | Canale variabile, sponde irregolari, depositi di scisto e vegetazione ripariale |
| Le case condividono gusci, tetti e disposizione delle aperture | I quartieri si distinguono soprattutto per posizione e colore | Tipologie controllate, verande, cornici, fondazioni e dettagli civici |
| Le superfici sono già texturizzate e hanno normal map | Il limite principale non è la mancanza di texture | Migliorare forme, scala dei dettagli e rapporto luce/ombra |
| La luce ambiente costante schiarisce tutte le orientazioni in modo simile | Le forme perdono volume e l'atmosfera è poco caratterizzata | Ambiente emisferico e preset golden hour, con controllo diurno neutro |

La reference ha margini irregolari, vegetazione organizzata in masse e dislivelli che collegano
le visuali. Aumentare semplicemente il numero di oggetti non risolve questi scarti.

## Capacità effettive dell'engine alla baseline

- Pipeline nativa **C++20 / SDL3 / Direct3D 11**; scena gerarchica con trasformazioni in cache,
  importazione OBJ/MTL, materiali condivisi e batching tramite instancing.
- Albedo sRGB e normal map in spazio tangente come dati lineari; normali trasformate con
  inversa trasposta e base tangente ricavata da posizione/UV. UV specchiate e degeneri hanno test.
- Illuminazione Lambert + Blinn-Phong, calcolata in luce lineare; conversioni sRGB esplicite.
  Una luce direzionale può produrre ombre con confronto PCF. La baseline non è un materiale PBR:
  roughness/metallic fisici, IBL e riflessi ambientali non sono sistemi già disponibili.
- Cielo con gradiente/sole, foschia radiale, esposizione/contrasto e FXAA opzionali realmente presenti.
  Il bersaglio colore è UNORM a 8 bit: non è una pipeline HDR con tone mapping cinematografico.
- Mancavano alpha-cutout nel passaggio colore e nelle ombre, materiali a due facce per fogliame,
  acqua animata e ambiente emisferico. Non vanno confusi con capacità già verificate nella 1.01.
- La pipeline Blender esiste realmente: Blender 5.2, scala metrica, esportazione OBJ/MTL e sei
  modelli originali importati. I sorgenti `.blend` e i generatori sono nel progetto; il materiale
  Principled di Blender non rende automaticamente il runtime PBR, perché l'import usa il percorso MTL.

### Colli di bottiglia individuati

La chioma precedente ha **4.360 triangoli**, il tronco circa **780**. La scena tenta di collocare
430 alberi, 7.500 ciuffi d'erba da **114 triangoli** e 170 arbusti che riutilizzano la chioma completa;
i punti riservati escludono parte dei tentativi. L'instancing riduce le chiamate di disegno,
ma non elimina i triangoli o il lavoro sulle ombre. Il terreno era una singola mesh di circa
88.000 triangoli, senza suddivisione utile per la visibilità e senza LOD.

L'overload di culling nella scena stimava una sfera dalla scala dell'entità: non disponeva dei
bounds reali della mesh e confrontava grandezze in spazi diversi. Non era un filtro conservativo
affidabile per terreno, asset importati e scala non uniforme. Inoltre il solo frustum della camera
non può definire i proiettori d'ombra: un oggetto fuori schermo può proiettare un'ombra visibile.
Servono liste colore/ombre distinte, costruite dai bounds reali e con validazione conservativa.

È stata individuata anche una contabilizzazione incoerente dei contatori fra invio della coda e
reset del frame. La correzione dei contatori e il filtraggio dei due passaggi fanno parte del
nuovo lavoro del renderer; non sono attribuiti retroattivamente alla baseline.

## Baseline verificata e misurazione iniziale

I log `build/town-debug-build.log`, `build/town-release-build.log` e i corrispondenti
`town-*-tests.log` documentano build senza warning e **36/36 suite CTest** in entrambe le
configurazioni. Sono presenti gli avvii automatici Ash Valley Debug/Release e HollowGame Release.
Questi risultati descrivono i sorgenti 1.01, non i nuovi sorgenti ancora in integrazione.

`build/overhaul-baseline-performance.json` registra un esperimento **1920 × 1080, VSync disattivato**:
2 frame in 0,7475906 s e 362 frame in 1,3528584 s. La differenza, divisa per 360, produce circa
**1,6813 ms/frame**. Include CPU, presentazione e variabilità dell'avvio: **non è un tempo GPU**,
non descrive il peggior caso lungo tutta la città e non dimostra il target di 60 FPS.
La misura finale richiede query GPU, riscaldamento, campioni ripetuti e viste documentate.

## Integrazione programmata dopo l'audit

I batch successivi separano moduli e verifiche: renderer per cutout/ombre/acqua/luce e misure;
geometria e piano vegetazione CPU; scenario naturale; dettagli architettonici; impostazioni visive
e LOD nel gioco. La fisica, il formato di salvataggio e gli obiettivi non richiedono una riscrittura.

Il nuovo progetto prevede terreno in porzioni con densità diversa, boschi remoti condivisi,
cinque profili arborei con tre livelli di dettaglio, sponde coerenti, variazioni architettoniche,
golden hour e preset di qualità. All'atto di questo audit questi elementi sono **in implementazione**:
compilazione, test, catture GPU osservate e misure finali restano condizioni necessarie per
considerarli verificati e per incrementare la versione. Non sono promessi HDR, PBR completo,
simulazione fluida, heightfield fisico, NPC, traffico o un ciclo giorno/notte completo.
