# Assets

Contenuto runtime di Hollow Engine. Il target CMake `HollowAssets` copia questa cartella
accanto agli eseguibili (`build/<preset>/bin/<config>/Assets`) a ogni build; l'engine la
cerca **lì**, non nella directory di lavoro (`AssetLocator`). I percorsi nel codice sono
relativi a questa radice, ad esempio `Textures/hollow_ground.png`.

## Licenza e provenienza

Ogni file di questa cartella è **originale**: è generato da zero da
[`Tools/generate_assets.py`](../Tools/generate_assets.py) (pattern geometrici e rumore
procedurale con seed fissi; il modello dell'obelisco è scritto dalle sue formule geometriche).
Non contiene immagini, scansioni, font, fotografie o modelli di terze parti e non comporta
obblighi di licenza esterni; può essere usato alle stesse condizioni del codice del progetto.
Lo script è deterministico (nessun timestamp, seed fissi): rieseguirlo riproduce gli stessi
pixel e gli stessi byte dei file OBJ/MTL.

```powershell
python Tools/generate_assets.py     # richiede Python 3.9+, Pillow e NumPy (solo sviluppatori)
```

## Texture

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
| `Models/hollow_obelisk.obj` | obelisco a gradoni alto 3,9 m, quattro parti chiuse (`plinth`, `step`, `shaft`, `cap`); 88 vertici e 42 triangoli dopo l'importazione | oggetto della demo, caricato a runtime da `AssetManager::LoadModelOrFallback`; sostituisce il vecchio cubo scalato |
| `Models/hollow_obelisk.mtl` | due materiali: `obelisk_stone` (Kd 1 1 1) e `obelisk_capstone` (Kd 1 0,86 0,5), entrambi con `map_Kd ../Textures/hollow_stone.png` | libreria di materiali dell'obelisco |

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
