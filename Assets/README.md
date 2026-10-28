# Assets

Asset aggiornati al **22 ottobre 2026**. Base verificata **Ash Valley 1.01-dev / Hollow Engine
1.01** come baseline, versione corrente **Ash Valley 1.02-dev / Hollow Engine 1.01**,
senza incremento del motore.
Stato della validazione: [VERSIONE.md](../VERSIONE.md). I contenuti restano in sviluppo.

Contenuto runtime di Hollow Engine. Il target CMake `HollowAssets` copia questa cartella
accanto agli eseguibili (`build/<preset>/bin/<config>/Assets`) a ogni build; l'engine la
cerca **lì**, non nella directory di lavoro (`AssetLocator`). I percorsi nel codice sono
relativi a questa radice, ad esempio `Textures/hollow_ground.png`.

## Licenza e provenienza

I contenuti sono creati dal progetto con generatori e geometrie originali. Gli asset storici sono
prodotti da [`Tools/generate_assets.py`](../Tools/generate_assets.py), con pattern geometrici e rumore
procedurale a seed fisso. Le nuove texture di Ash Valley provengono da
[`Tools/generate_valley_textures.py`](../Tools/generate_valley_textures.py); le albedo della cittadina
e le normal map da [`Tools/generate_town_textures.py`](../Tools/generate_town_textures.py).
I pixel dei generatori sono deterministici e le fixture preesistenti conservano i loro valori noti.

Il pannello in `Models/AshValley/ranger_noticeboard.obj/.mtl` è modellato dal generatore Blender
[`Tools/Blender/generate_ranger_noticeboard.py`](../Tools/Blender/generate_ranger_noticeboard.py),
con scritte convertite in geometria dal font integrato di Blender. Il file sorgente `.blend` è in
`ArtSource/AshValley/`, fuori dagli asset runtime. Le reference dell'autore sono conservate come
riferimenti artistici e non sono state campionate o usate come texture del gioco.

I modelli `Models/AshValley/architecture_props/fire_hydrant.obj` e `postal_mailbox.obj`
sono già parte dell'overhaul precedente. Il generatore originale è
[`Tools/Blender/generate_architecture_props.py`](../Tools/Blender/generate_architecture_props.py),
il sorgente modificabile `ArtSource/AshValley/architecture_props.blend`; il manifest contiene
scala, bounds e conteggi reali (4.548 e 3.236 triangoli). Sono importati e collocati nel runtime.
Il ciclo 1.02 riutilizza la pipeline e non attribuisce questi asset a una nuova esecuzione Blender.

I cinque oggetti in `Models/AshValley/town_props/` sono creati con
[`Tools/Blender/generate_town_props.py`](../Tools/Blender/generate_town_props.py); il sorgente
modificabile è `ArtSource/AshValley/town_props.blend`. Le insegne delle facciate contengono testo
originale generato da `Tools/generate_town_signs.py`; i file font non sono distribuiti con il gioco.

```powershell
python Tools/generate_assets.py     # richiede Python 3.9+, Pillow e NumPy (solo sviluppatori)
python Tools/generate_valley_textures.py
python Tools/generate_town_textures.py --size 1024
python Tools/generate_town_signs.py
python Tools/generate_foliage_textures.py
python Tools/generate_streetscape_textures.py
python Tools/generate_town_map.py
blender --background --factory-startup --python Tools/Blender/generate_town_props.py
blender --background --factory-startup --python Tools/Blender/generate_architecture_props.py
```

## Texture

`Textures/AshValley/` contiene otto albedo RGBA opache da 512×512: `ground`, `trail`, `bark`, `timber`,
`metal`, `stone`, `leaves` e `water`. La cittadina aggiunge **cinque albedo RGBA opache 1024×1024**:
`asphalt`, `brick`, `concrete`, `painted_wood` e `roofing_shingles`.

Tutti e tredici i materiali hanno una **normal map RGBA opaca 1024×1024** con suffisso
`_normal.png`, generata da un'altezza procedurale periodica. +X segue U crescente, +Y V crescente
(verso il basso nell'immagine), +Z la normale della superficie. Sono dati, da caricare con
`TextureOptions{ColorSpace::Linear, true}`; le albedo sono colore e usano `ColorSpace::Srgb`.
La cache distingue i due spazi colore. I generatori non modificano le fixture storiche qui sotto.

Il gioco usa mipmap e campionamento anisotropico; facciate e tetti nuovi hanno UV in scala metrica
per mantenere coerenti le dimensioni dei dettagli quando varia la dimensione dell'edificio.
I materiali attuali sono albedo più normali e illuminazione diffusa/speculare; non formano un
set PBR completo. Le dieci insegne in `Textures/AshValley/Signs/` sono 1024×128 RGBA opache.

La cartella `Textures/AshValley/Foliage/` aggiunge cinque atlanti RGBA 1024×1024 originali:
`oak`, `maple`, `beech`, `birch`, `hemlock`. RGB è albedo sRGB, alpha è copertura cutout;
il colore esterno alla sagoma resta verde per evitare bordi neri nelle mipmap. `birch_bark.png`
fornisce la corteccia della betulla. Generatore: `Tools/generate_foliage_textures.py`.
Le chiome vicine usano cutout a due facce; LOD medio/lontano usano geometrie opache semplificate.
La copertura viene rispettata anche nel passaggio ombre. Le normal map restano dati lineari.

L'acqua riutilizza `water.png` e `water_normal.png`, con UV animate e riflesso procedurale del
cielo/Fresnel tramite `SurfaceSettings`. Non sono mappe roughness/metallic/AO o riflessi della scena.

| File | Dimensioni / formato | Uso |
|---|---|---|
| `Textures/hollow_ground.png` | 128×128 RGB, ripetibile senza giunture | piano della demo (UV 0..25, `Wrap`) |
| `Textures/hollow_crate.png` | 128×128 RGB, cassa di legno con rinforzo diagonale | cubi della demo, un solo materiale condiviso |
| `Textures/hollow_stone.png` | 128×128 RGB, muratura a corsi sfalsati, ripetibile senza giunture | obelisco (`Models/hollow_obelisk.mtl`): una ripetizione per metro |
| `Textures/hollow_uvtest.png` | 64×64 RGBA | fixture di test: quadranti rosso (alto sx), verde (alto dx), blu (basso sx), giallo (basso dx); marcatore bianco 8×8 in (4..11, 4..11); zona 8×8 con alpha 128 in (56..63, 56..63) |
| `Textures/hollow_uvtest.bmp` | 64×64 BMP 24 bit | stessi quadranti e marcatore, senza alpha |
| `Textures/hollow_uvtest.jpg` | 64×64 JPEG | stessi quadranti e marcatore, senza alpha (compressione con perdita) |
| `Textures/hollow_gray8.png` | 16×16 grigio 8 bit | valore = 16 × colonna |
| `Textures/hollow_gray16.png` | 16×16 grigio 16 bit | valore = 4096 × colonna |
| `Textures/hollow_palette.png` | 16×16 con palette | quattro quadranti 8×8: rosso, verde, blu, bianco |
| `Textures/hollow_npot.png` | 37×21 RGBA | gradiente: R = (255·x + 18) / 36, G = (255·y + 10) / 20 (divisione intera), B = 64 |

Le fixture `hollow_uvtest.*`, `hollow_gray*.png`, `hollow_palette.png` e `hollow_npot.png`
hanno pixel noti con esattezza e sono verificate da `HollowImageLoaderTests` e
`HollowTextureRenderTests`; non modificarle senza aggiornare i test.

## Modelli

| File | Contenuto | Uso |
|---|---|---|
| `Models/AshValley/ranger_noticeboard.obj/.mtl` | pannello dell'avamposto, 3.428 triangoli e otto materiali; sorgente `ArtSource/AshValley/ranger_noticeboard.blend` | primo ambiente, importato nel runtime |
| `Models/AshValley/town_props/pickup_truck.obj/.mtl` | pickup originale, 11.876 triangoli | veicoli parcheggiati statici nella cittadina |
| `Models/AshValley/town_props/fuel_pump.obj/.mtl` | pompa di carburante, 3.428 triangoli | stazione Fuel and Supply |
| `Models/AshValley/town_props/bench.obj/.mtl` | panchina in legno/metallo, 2.688 triangoli | marciapiedi e verde a nord |
| `Models/AshValley/town_props/trash_bin.obj/.mtl` | cestino, 3.284 triangoli | arredo dei marciapiedi |
| `Models/AshValley/town_props/diner_sign.obj/.mtl` | insegna del diner, 3.472 triangoli | ingresso Hollow Creek Diner |
| `Models/hollow_obelisk.obj` | obelisco a gradoni alto 3,9 m, quattro parti chiuse (`plinth`, `step`, `shaft`, `cap`); 88 vertici e 42 triangoli dopo l'importazione | oggetto della demo, caricato a runtime da `AssetManager::LoadModelOrFallback`; sostituisce il vecchio cubo scalato |
| `Models/hollow_obelisk.mtl` | due materiali: `obelisk_stone` (Kd 1 1 1) e `obelisk_capstone` (Kd 1 0,86 0,5), entrambi con `map_Kd ../Textures/hollow_stone.png` | libreria di materiali dell'obelisco |

I cinque nuovi prop condividono il sorgente `ArtSource/AshValley/town_props.blend`; conteggi,
orientamento e limiti in metri sono registrati in `Models/AshValley/town_props/manifest.json`.
I loro MTL descrivono colori diffusi; le normal map delle superfici della cittadina vengono
assegnate esplicitamente dai materiali di `Game/TownScenery.cpp`, senza estendere il parser MTL.

## Asset della 1.02

`Textures/AshValley/Streetscape/` contiene **dieci nuove immagini originali**: sei segnali
(`stop`, `speed_limit_25`, `main_street`, `riverbend`, `cedar_lane`, `riverwalk`), tre vetrine
(`window_hardware`, `window_coffee`, `window_post_office`) e `town_map`. Sono albedo RGBA opache,
sRGB, con mipmap; le facce delle insegne usano indirizzamento Clamp. I font Windows disponibili
localmente sono rasterizzati nei pixel, senza distribuire i file del font. Nessuna immagine è scaricata.

`Tools/generate_streetscape_textures.py` genera i nove segnali/vetrine; il segnale STOP ha angoli
realmente tagliati nella mesh, senza ricorrere alla trasparenza. `Tools/generate_town_map.py`
legge `TownPlan.cpp/.h`, verifica 27 edifici/cinque strade/confini e produce una mappa **1400×1000**
con scala metrica uniforme. Una modifica del piano richiede una nuova generazione verificata.

Le geometrie residenziali e stradali sono generate dai sorgenti originali
`Game/NeighborhoodGeometry.cpp` e `Game/StreetDetailGeometry.cpp`; riusano albedo/normali e materiali
esistenti. I corpi laterali hanno tavole clapboard sovrapposte, vere aperture, vetri arretrati,
UV metriche e sei bucket di materiale. Le recinzioni hanno tavole separate smussate; riparazioni
stradali e segnali hanno dimensioni metriche e normali controllate.

La mappa riusa le parti effettive del precedente `ranger_noticeboard.obj` (cornice/tetto) filtrando
scritte e divisori dedicati ai ranger; la nuova superficie porta il piano cittadino. Questo ciclo
**non esegue una nuova sessione Blender** e non attribuisce al nuovo milestone i modelli già presenti.
`TownDetailScenery.cpp` integra le mesh, i materiali e le collisioni nel gioco.

## Verifiche della 1.02 e baseline

La baseline precedente ha **43/43 suite CTest** passate in Debug e Release, in **45,76 / 11,77 s**:
[test Debug](../build/overhaul-final-debug-tests.log),
[test Release](../build/overhaul-final-release-tests.log). Catture GPU reali 1080p:
`build/overhaul-third-captures/`; benchmark: `build/overhaul-final-benchmark/`.
Questi risultati includono sistemi renderer/vegetazione/architettura già presenti prima del candidato.

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
**1.02-dev verificata:** build Debug/Release senza warning, **46/46 suite CTest** passate in
**60,42 / 13,39 s**. Tre nuove suite con cinque casi ciascuna e una regressione dei corsi
clapboard portano a 16 casi CPU nuovi; il runtime verifica mappa, collisioni e save/progressione.
Tredici catture GPU 1080p sono ispezionate; audit Debug con layer disponibile, 14 controlli,
zero warning/errori. Nel benchmark Release il layer è indisponibile.

Prove durevoli e inventario dei file: [VisualMilestone1.02](../Docs/VisualMilestone1.02/) e
[report](../Docs/VISUAL_MILESTONE_1.02.md). Il confronto SHA-256 conserva 121 file dell'engine
e sei sorgenti chiave del gioco: terreno, chiome/LOD, luce, piano urbano e salvataggi.
Nessuna fixture storica è modificata per adattare i test; nessun nuovo modello Blender è
rivendicato dal ciclo. VRAM e allocazioni per frame non sono misurate dal solo benchmark.

### Verifica OBJ del 23 ottobre 2026 — ciclo candidato 1.04

I cinque export `ranger_noticeboard`, `pickup_truck`, `fuel_pump`, `diner_sign` e
`postal_mailbox` passano ora importazione OBJ/MTL e `LoadModelData` senza warning.
Sono stati rimossi 632 triangoli di area nulla e aggiunti UV metrici solo ai 720 angoli
che ne erano privi. I 24.808 triangoli validi, normali, materiali, UV preesistenti e ingombri
sono confrontati con il backup; nessuna apparenza nuova o asset sostitutivo è attribuito al ciclo.

`Tools/validate_ash_obj_assets.py` controlla gli export senza modificarli; `--repair` abilita
esplicitamente la finalizzazione deterministica. I tre generatori Blender sopra elencati
richiamano lo stesso finalizzatore sugli asset interessati, prima di produrre i manifest.
Il finalizzatore rifiuta alterazioni della geometria visibile. **Blender non è stato rieseguito**:
è verificato l'export finale realmente usato dal gioco, non una nuova sessione `.blend`.

La suite `Hollow.AshValleyObjAssetTests` controlla i cinque modelli attraverso i parser e il
caricamento del motore, conteggi, materiali, UV/normali, aree e bounds. Tutti i warning previsti
dalle fixture negative storiche restano attivi. Prove e confronto di conservazione:
[report GPU/QA](../Docs/GPU_VISUAL_QA_1.04/REPORT.md),
[evidenza asset](../Docs/GPU_VISUAL_QA_1.04/assets/obj-warning-appearance-preservation.json).

### Convenzioni e fixture storiche dell'obelisco

Convenzioni del modello: unità in **metri**, origine al **centro della base** (appoggiato su
y = 0), +Y in alto, formato OBJ standard (destrorso, facce anteriori antiorarie, V verso l'alto):
l'importatore lo converte nel mondo del motore (vedi la sezione "Mesh statiche e OBJ (0.10)" del
[README](../README.md)). Le coordinate texture danno una ripetizione della muratura per metro.
Il percorso della texture nel `.mtl` è relativo al file `.mtl`. Il file contiene soltanto
le direttive che il motore usa (`mtllib`, `o`, `v`, `vt`, `vn`, `usemtl`, `f`; nel `.mtl` `newmtl`,
`Kd`, `map_Kd`), quindi si carica senza alcun avviso. I test `HollowModelRenderTests`
(`Obelisk_*`) verificano nomi, conteggi, dimensioni, materiali, silhouette, tinta e illuminazione
del modello, e sono sensibili a una sua modifica: aggiornali insieme al generatore.

Le **fixture dei test di importazione** (OBJ/MTL piccoli e volutamente validi o non validi, con
il risultato atteso) sono in [`Tests/Fixtures/Models`](../Tests/Fixtures/Models) e non fanno parte
degli asset runtime.
