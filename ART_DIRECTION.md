# Ash Valley — direzione artistica

Ambientazione confermata dall'autore: **West Virginia contemporanea**, piccola cittadina
immaginaria degli Appalachi sviluppata lungo Hollow Creek. Lo stile è **realismo stilizzato**:
forme leggibili, costruzione artigianale, materiali vissuti e una tavolozza naturale coerente.
Le reference dell'autore sono in `ArtSource/AshValley/References/`; guidano composizione,
geografia e atmosfera, senza essere usate come texture o copiate letteralmente.

Il ciclo corrente porta **Ash Valley 1.02-dev**, conservando **Hollow Engine 1.01**.
Stato delle versioni e delle verifiche: [VERSIONE.md](VERSIONE.md).

## Carattere della valle

- Centro ordinario e credibile: negozi storici in mattoni, case clapboard, diner e piccoli servizi.
- Riverbend e Cedar Lane come quartieri residenziali, collegati a Main Street dai ponti esistenti.
- Portici, fondazioni, cornici, grondaie e corpi secondari danno scala e profondità alle facciate.
- Community Hall come riferimento civico riconoscibile; avamposto e torre mantengono i propri ruoli.
- Bosco misto di quercia, acero, faggio, betulla e hemlock; giardini, rive e pendii hanno densità diverse.
- Fiume incassato, ghiaia e scisto sulle rive, terreno morbido e dorsali boscose in più piani di distanza.
- Verde smorzato, legno grigio-bruno, vernice scolorita, roccia e metalli poco lucidi. Gli accenti
  cromatici servono a leggere insegne e punti d'interesse.

La superficie esplorabile resta **120×156 metri**. Le patch del paesaggio coprono circa
**1120×1120 metri** e le dorsali proseguono oltre: sono scenario, senza ampliare l'area fisica.
Le 27 posizioni del piano urbano e le cinque tappe narrative si conservano.

## Illuminazione approvata

**La golden hour esistente è congelata per questo ciclo.** Il sole radente caldo, l'ambiente
emisferico più freddo, il cielo e la foschia già approvati restano in `Game/VisualSettings.cpp`.
La variante diurna serve a controllare materiali e leggibilità senza cambiare la direzione artistica.
F6 alterna le due configurazioni; non è un ciclo giorno-notte.

Non compensare geometrie povere con dominante arancione, bloom o contrasto eccessivi. Le ombre
devono conservare dettaglio e le superfici lucide restare limitate a vetri, metalli e acqua.

## Base realmente implementata prima della 1.02

Il precedente overhaul include già tre famiglie residenziali e profili commerciali/civici, verande,
finestre in profondità, grondaie, camini, dormer e dettagli dei tetti. Idrante e cassetta postale
sono veri modelli Blender importati, accanto ai sei modelli precedenti. Cavi curvi, cordoli e
aiuole sono mesh del progetto. Le aiuole sono collocate oltre i portici, lasciando libero l'accesso.

Gli alberi hanno cinque specie, tre varianti e tre LOD; il livello vicino usa alpha-cutout a due
facce, mentre medio/lontano semplificano la chioma. Le chiome basse e gli apici Far sono già stati
corretti e non vanno sostituiti con alberi a leccalecca. Masse forestali condivise coprono i pendii
distanti; culling e instancing limitano il costo. Rive, sentieri e strade riservano spazio libero.

I materiali usano albedo sRGB, normal map lineari, diffuse/speculare, FXAA e luce emisferica.
L'acqua ha movimento UV e riflesso del cielo approssimato con Fresnel; non è una simulazione fluida.
Mancano roughness/metallic/AO di un PBR completo, rifrazione e riflessi della scena.

## Intervento 1.02 verificato

Sono integrati cinque corpi laterali residenziali chiusi, con tre silhouette di tetto, clapboard
geometrico e vetri arretrati. La selezione di cinque case evita di ripetere la stessa aggiunta
ovunque. Otto segnali, cinque recinzioni laterali, sei riparazioni stradali, sette piazzole in
ghiaia e tre vetrine distinguono usi quotidiani. Solo 35 piccoli ciuffi aggiuntivi segnano i piedi
delle recinzioni; il bosco approvato conserva specie, chiome e LOD.

La mappa cittadina è disegnata dal piano urbano effettivo e riusa cornice/tetto Blender
preesistenti. Offre indicazioni contestuali senza introdurre nuove informazioni narrative.
Nessuna espansione arbitraria della mappa o aggiunta indiscriminata di oggetti. I volumi laterali
restano chiusi e i percorsi hanno precedenza sul dettaglio; accessi e collisioni sono verificati.

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
**Verifica finale:** 46/46 suite Debug/Release, build senza warning e 13 catture GPU 1080p
ispezionate. Le iterazioni hanno corretto corsi clapboard sopra le aperture, z-fighting con
cornici, proporzioni dei pannelli e allineamento pali/collider. La golden hour approvata resta
invariata. Rimane aliasing sui bordi sottili del rivestimento, soprattutto di scorcio;
la componente eventuale delle ombre non è stata isolata con un confronto dedicato.

Riferimenti finali: [Main Street](Docs/VisualMilestone1.02/main-street-golden.png),
[corpo laterale](Docs/VisualMilestone1.02/residential-side-wing-golden.png),
[vista residenziale](Docs/VisualMilestone1.02/residential-riverbend-golden.png),
[fiume](Docs/VisualMilestone1.02/river-road-golden.png),
[panorama](Docs/VisualMilestone1.02/valley-panorama-golden.png).
Dati e limiti nel [report](Docs/VISUAL_MILESTONE_1.02.md). La leggibilità del testo della mappa
richiede avvicinamento; E fornisce indicazioni contestuali.

## Regole di produzione e revisione

Mesh in metri, pivot alla base dove opportuno, normali coerenti e UV con densità metrica condivisa.
I componenti riutilizzano materiali e mesh; i generatori originali e i sorgenti Blender restano nel
repository. Gli edifici ordinari non devono tutti diventare monumenti. Accessi, marciapiedi e visuali
dal ponte hanno precedenza sui dettagli decorativi.

La revisione richiede catture reali della GPU: Main Street, quartieri, zona commerciale, fiume,
facciate vicine, bosco, vista sopraelevata e valle. Dove possibile si conservano camera e ora del
confronto precedente. Verificare terreno/oggetti sospesi, materiali troppo lucidi, ripetizioni,
normali, UV, intersezioni, ombre, z-fighting e accessi. Una build riuscita non è un giudizio artistico.

Restano da sviluppare interni arredati, NPC, traffico, audio, HUD e puzzle narrativi. Le collisioni
del percorso rimangono AABB; il paesaggio visivo non equivale a un heightfield fisico continuo.
