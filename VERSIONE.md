# Versione corrente — 23 ottobre 2026

**Ash Valley 1.02-dev**
**Hollow Engine 1.01** — sviluppo, CMake `1.1.0`
**Salvataggi: formato versione 1**, compatibile con la base precedente.

Nel milestone del 22 ottobre il gioco passa da 1.01-dev a 1.02-dev dopo integrazione e verifica
dell'ambiente. Il motore rimane 1.01: quel ciclo usa le sue capacità grafiche esistenti.
Il numero non dichiara un prodotto completo.

## Stato del ciclo candidato 1.04 — non promosso

Il 23 ottobre sono state integrate correzioni reali al profiler Hollow Engine, diagnostica
Draw/Present e benchmark per ID, oltre alla pulizia di cinque OBJ e ai relativi esportatori.
Le API aggiuntive sono descritte nel [report tecnico](Docs/GPU_VISUAL_QA_1.04/REPORT.md).
**Non sono modificati i marker di versione**, il CMake principale o il formato save v1;
il nome 1.04 nelle cartelle identifica l'indagine richiesta, non una release.

Baseline di ingresso 47 suite; stato finale **49/49 Debug e Release**, build senza warning,
tre smoke riusciti e audit GPU Debug con zero warning/errori. I 4,16 ms sono sensibili al pacing:
la misura è un intervallo trascorso GPU, non il tempo di occupazione fisica. Dati mancanti,
variazioni fra ripetizioni e causa storica VSync-off non isolata restano nel report.
Disponibili 39 screenshot 1080p/26 confronti realmente ispezionati per revisione esterna.
Nessuna nuova approvazione artistica, promozione, commit, push o tag.

## Differenze dalla 1.01

- Cinque corpi laterali residenziali con tre coperture, clapboard geometrico, vetri arretrati e collisioni.
- Otto segnali, cinque recinzioni laterali, sei riparazioni dell'asfalto, sette piazzole in ghiaia,
  tre vetrine originali e 35 piccoli ciuffi d'erba nei margini.
- Mappa cittadina derivata dai 27 edifici/cinque strade reali; E dal fronte entro 2,8 m fornisce
  indicazioni per 12 secondi senza modificare la quest.
- Tavole allineate sopra porte/finestre e arretrate rispetto alle cornici; pannelli e pali corretti
  dopo osservazione delle catture GPU. Nessuna nuova esecuzione Blender: cornice e tetto riutilizzati.

Area giocabile **120×156 metri**, 27 posizioni urbane, cinque tappe, golden hour e geometrie
approvate di terreno/chiome/LOD rimangono invariati. Albedo/normali, cutout, culling, acqua,
luce emisferica e profilazione erano già presenti nella baseline 1.01.

## Verifica finale della 1.02-dev

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
- Build **Debug e Release senza warning**; **46/46 suite CTest** in entrambe, **60,42 / 13,39 s**.
- Tre avvii da **120 frame**, codice 0: Ash Valley Debug/Release e HollowGame Release.
- **13 catture GPU 1920×1080** ispezionate; audit Debug con layer disponibile, 14 controlli,
  **zero warning/errori D3D11**. Nel benchmark Release il layer è indisponibile.
- Benchmark High finale: CPU media **1,53–1,70 ms**, GPU media **1,44–1,65 ms** su tre viste;
  GPU p95 **2,04–2,31 ms**. Vista elevata: +0,273 ms CPU / +0,237 ms GPU medi rispetto alla baseline.
  Sono misure campionate su GTX 1080 Ti / Ryzen 7 9800X3D, non garanzie per tutta la mappa.

Immagini e prove durevoli: [milestone 1.02](Docs/VISUAL_MILESTONE_1.02.md),
[Main Street](Docs/VisualMilestone1.02/main-street-golden.png),
[corpo laterale](Docs/VisualMilestone1.02/residential-side-wing-golden.png).
Il report contiene confronto prima/dopo, contatori, p95, log e inventario dei file.

Restano aliasing sui bordi sottili del rivestimento soprattutto di scorcio, interni vuoti, NPC/traffico/audio/HUD
assenti e gameplay narrativo da sviluppare. Allocazioni per frame e VRAM non sono state profilate.
Stato completo: [STATO_PROGETTO.md](STATO_PROGETTO.md), [changelog](CHANGELOG.md),
[manuale](ASH_VALLEY_1.0_MANUAL.md). Nessun commit o push eseguito.

Il nome storico del manuale `1.0` e i registri 25/27/32/36/43 suite sono conservati nel loro contesto.
