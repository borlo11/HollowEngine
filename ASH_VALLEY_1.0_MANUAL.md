# Ash Valley — manuale del prototipo giocabile

Aggiornato al 22 ottobre 2026. Il nome storico `1.0` è conservato. Versioni correnti:
**Ash Valley 1.02-dev / Hollow Engine 1.01**, con build, test e audit GPU finali completati.
Prove e versione: [VERSIONE.md](VERSIONE.md).
Il formato dei salvataggi resta **versione 1**.

## Avvio

Apri `Gioca-Ash-Valley.cmd` nella cartella superiore oppure
`build/vs2026/bin/Release/AshValley.exe`. Il launcher preferisce Release e usa Debug se Release
non è disponibile. Asset, `runtime.cfg` e salvataggi sono cercati accanto all'eseguibile,
indipendentemente dalla cartella da cui lo avvii. `HollowGame.exe` conserva la demo del motore.

## Controlli

| Controllo | Azione |
| --- | --- |
| W A S D | Cammina nella direzione orizzontale della camera |
| Mouse | Guarda intorno |
| Space | Salta da terra; tenere premuto non ripete il salto |
| E | Interagisci con la prossima tappa ambra entro 2,5 metri; leggi la mappa cittadina dal fronte entro 2,8 metri |
| F5 / F9 | Salvataggio rapido / caricamento |
| F6 | Alterna golden hour e luce diurna |
| F7 | Alterna qualità High → Medium → Low |
| Esc | Esci |

La barra del titolo indica quartiere, avanzamento, prossima tappa e distanza, qualità, luce ed
esito del salvataggio. La camera segue il corpo fisico; le camere sopraelevate della QA non sono
un comando di volo. Non esistono ancora menu pausa e HUD interno.

## Esplorazione

La cittadina contemporanea della West Virginia occupa **120×156 metri**. Main Street ospita negozi
e servizi; Riverbend e Cedar Lane raggiungono i quartieri residenziali. Le 27 costruzioni del piano
urbano comprendono 17 case e dieci attività/servizi. Il ruscello ha tre ponti: quello coperto
originale e due stradali larghi 9,4 metri, con corsia e marciapiedi.

Porte, percorsi e collisioni permettono di raggiungere gli edifici; gli interni sono ancora da
arredare. Pickup, pompe, panchine, cestini, insegne, idrante e cassetta postale sono oggetti statici.
Non ci sono NPC, traffico o veicoli guidabili. Le colline e i boschi lontani sono scenario esterno
al confine fisico: non estendono l'area esplorabile.

Il renderer dispone già di normal map, alpha-cutout per le foglie vicine, tre LOD degli alberi,
culling, ombre e FXAA. Le qualità riducono distanze/densità della vegetazione e configurano le
ombre. **High è la qualità iniziale**, con golden hour; F6/F7 consentono un confronto immediato.
Queste scelte visive non cambiano i salvataggi e non costituiscono un ciclo giorno-notte.

## Mappa della cittadina e nuovi dettagli

Su Main Street, presso il collegamento centrale verso il fiume, trovi una vera mappa del piano
urbano. Avvicinati dal fronte: il titolo propone `E: read town map`. E mostra per 12 secondi le
indicazioni per Riverbend, Cedar Lane e Community Hall. La lettura funziona entro 2,8 metri e
non attraversa il retro del pannello; non completa obiettivi e non modifica l'inventario.

La 1.02 aggiunge corpi laterali a cinque case, tre vetrine, segnali e recinzioni laterali,
sei riparazioni stradali e sette piazzole in ghiaia. I corpi laterali sono chiusi; gli ingressi
originali restano quelli da usare. Segnali, recinzioni e mappa hanno collisioni reali.
Gli accessi e le collisioni dei nuovi elementi sono verificati. La mappa si legge meglio da vicino;
il testo nel titolo compare anche con E, senza richiedere di distinguere le scritte da lontano.

## Percorso degli obiettivi

Puoi esplorare liberamente, ma le interazioni originali si completano in quest'ordine:

1. **Old Route 19 & Ranger Outpost**: recupera lanterna e radio.
2. **Hollow Creek & Covered Bridge**: attiva la tappa del ripristino elettrico.
3. **Miller's Homestead**: acquisisci chiave e diario.
4. **Blackridge Siding**: sblocca la tappa del quadro di distribuzione.
5. **Firewatch Tower & Summit Overlook**: attiva il trasmettitore.

Avvicinati ai segnalatori ambra e premi E. I basamenti sono solidi: passaci accanto o saltali.
Il segnalatore completato si spegne e aggiorna inventario/flag. Lanterna, radio e diario sono
ancora dati di inventario; strumenti utilizzabili, testi, puzzle e audio richiedono altro sviluppo.
La torre è un riferimento visivo e non è scalabile. Meteo e ora nei salvataggi non simulano clima.

## Salvataggi

F5 scrive `Saves/quicksave.avs` accanto all'eseguibile e crea la cartella se manca. F9 ripristina
posizione, yaw, inventario, obiettivi e flag, azzera il moto e ricentra il puntamento verticale.
Non viene caricato automaticamente all'avvio. Sono leggibili il formato versione 1 e i precedenti
salvataggi completi senza campo versione.

File incompleti, duplicati, troppo grandi, valori non finiti o posizioni fuori mappa vengono
rifiutati lasciando intatta la partita. La scrittura usa un file temporaneo e sostituisce il
precedente solo al termine; errori ed esito compaiono nel titolo e nel log.

## Configurazione e strumenti di verifica

Il file opzionale `runtime.cfg` accanto all'eseguibile accetta, ad esempio:

```text
width=1920 height=1080 vsync=1 clear_r=0.1 clear_g=0.18 clear_b=0.16 clear_a=1
```

- `AshValley.exe --smoke-test --frames 2`: inizializza, renderizza due frame e chiude.
- `AshValley.exe --frames N`: chiude dopo N frame.
- `AshValley.exe --export-assets`: segnala la cartella asset; non genera nuovi contenuti.
- `AshValleyVisualAudit.exe --output DIR --capture-only`: catture reali GPU a 1920×1080.
- `AshValleyVisualAudit.exe --output DIR --benchmark-only --warmup 20 --frames 120`: campioni
  CPU/GPU e contatori, VSync disattivato e salvataggio temporaneo separato da quello del giocatore.

Il benchmark include input/eventi, hot reload, simulazione, preparazione, rendering e Present;
esclude lettura delle immagini e scrittura dei file. Le camere QA non sono controlli del gioco.
La qualità High sulla macchina misurata non garantisce 60 FPS in ogni situazione.

## Stato della verifica

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
Build Debug/Release senza warning; **46/46 suite CTest** in entrambe, **60,42 / 13,39 s**.
I controlli includono percorso originale, ponti e marciapiedi, accessi, save/load e lettura della
mappa dal fronte con rifiuto dal retro. Ash Valley Debug/Release e HollowGame Release completano
**120 frame ciascuno**, codice 0. Tredici catture GPU 1080p sono state ispezionate; l'audit Debug
ha zero warning/errori D3D11 con layer disponibile. Il layer nel benchmark Release è indisponibile.

Le immagini sono in [Docs/VisualMilestone1.02/](Docs/VisualMilestone1.02/), con
[Main Street](Docs/VisualMilestone1.02/main-street-golden.png),
[quartiere](Docs/VisualMilestone1.02/residential-riverbend-golden.png),
[mappa](Docs/VisualMilestone1.02/town-map-golden.png) e [ponte](Docs/VisualMilestone1.02/river-road-golden.png).
Il [report finale](Docs/VISUAL_MILESTONE_1.02.md) contiene benchmark prima/dopo, log e limiti.

A 1920×1080 High le tre viste misurate hanno media CPU 1,53–1,70 ms e GPU 1,44–1,65 ms sulla
macchina registrata; il costo aumenta in alcune viste rispetto alla 1.01. Sono campioni,
non una garanzia per ogni situazione. Rimane aliasing sui bordi sottili del rivestimento,
soprattutto di scorcio; l'eventuale componente delle ombre non è stata isolata.

Dettagli: [stato](STATO_PROGETTO.md), [direzione artistica](ART_DIRECTION.md), [asset](Assets/README.md).
Le immagini storiche `Docs/AshValley-town*.png` precedono l'overhaul 43/43 e la 1.02.
