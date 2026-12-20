# Soft Baking

Français · [English](README.md#english) | Unreal Engine 5 · Éditeur · **1.1.0-preview.2**

Transformez les surfaces statiques opaques en matériaux Unlit dans une nouvelle carte. Les objets restent séparés et conservent leurs transformations, leur hiérarchie et leurs collisions. Chaque acteur converti reçoit une texture HDR et un matériau qui remplace localement ses matériaux d’origine. Les assets générés fonctionnent sans module Soft Baking à l’exécution.

## 1.1 · aperçu 2, fidélité des copies sans éclairage

Sur UE 5.9 Win64, ajoutez ces **tags d’acteur** aux Static Mesh Actors natifs et statiques avant d’enregistrer la scène. Utilisez un seul rôle par acteur. Lancez ensuite **Outils → Soft Baking → Copie sans éclairage en jeu**. Les réglages du projet restent inchangés. Conservez le module runtime. Les Blueprints et les acteurs marqués `SoftBakeSkip` restent exclus.

| Tag | Effet et limites |
|---|---|
| `SoftBakeGround` | Pour un sol opaque utilisant le même matériau parent direct sur tous ses emplacements, avec couleur de base accessible et UV de lightmap. Le plugin projette la profondeur depuis la direction de la lumière directionnelle dominante dans un masque UV de 1 024 px. La teinte du sol est amplifiée. Les ombres sont fixes et ne suivent ni le vent ni les déplacements. |
| `SoftBakeFoliage` | Duplique les matériaux parents opaques et masqués avec couleur de base accessible. Conserve la découpe des feuilles et module leur couleur selon la normale. Les instances de matériaux et les graphes à attributs groupés ne sont pas adaptés. |
| `SoftBakeGlass` | Remplace les emplacements translucides par du verre Unlit générique avec teinte de ciel et opacité de Fresnel. Pas de reflet réel de l’environnement ni de réfraction physique. La réponse angulaire ne nécessite aucune caméra de bake. |

Ces traitements sont expérimentaux. Vérifiez le rapport de conversion et l’aspect en jeu. Les lignes `Proxy` indiquent des emplacements de matériaux, pas des meshes supplémentaires. Les compteurs de lumières natives ne mesurent pas les drapeaux de rendu en jeu.

### Comparaison Shipping · UE 5.9.0

| Variante / Variant | FPS | P95 ms | GPU ms |
|---|---:|---:|---:|
| A · ArchVis + Lumen | 244.94 | 5.06 | 3.77 |
| B · 1.1 P1 | 525.80 | 2.36 | 1.46 |
| C · 1.1 P2 | 549.80 | 2.27 | 1.40 |

Neuf lancements Windows Shipping hors écran sur la même copie adaptée d’ArchVis, i9-14900K, RTX 5070 Ti, DX12 SM6, 1080p à 100 %, VSync désactivée. La référence A utilise Lumen logiciel en qualité GI Épique. B et C désactivent l’éclairage, les ombres dynamiques, la GI et les reflets Lumen. Les quatre drapeaux sont contrôlés sur chaque image. Ordre ABC, CAB, BCA, 600 images de chauffe puis 1 800 images par lancement. Médianes des trois lancements par variante, FPS calculés avec la durée moyenne des trames, P95 des temps de trame et temps GPU moyen du RHI. Les écarts de FPS entre B et C restent modestes et leurs plages se recouvrent.

Pour C, les tags ont été appliqués sur une copie de travail. Le terrain précédemment exclu et les allées sont des récepteurs d’ombres, trois arbres utilisent le mode feuillage et les vitrages le mode verre. 47 candidats opaques convertis sur 47 et 136 emplacements de matériaux adaptés. La médiane de l’erreur absolue moyenne RVB face à A passe de 33,98 à 17,13 sur 255 à l’image 450. Les ombres sont plus denses que la référence. Les feuilles s’améliorent peu. La façade vitrée passe de 18,25 à 16,78, mais une autre zone vitrée de 12,67 à 12,77. Ces mesures sur un cadrage fixe ne prédisent ni les autres angles ni la stabilité temporelle.

## Aperçu 1.1 P1 · copie sans éclairage en jeu

Sous **Outils → Soft Baking → Copie sans éclairage en jeu**, enregistrez d’abord la carte autonome et utilisez les prérequis Lumen GI ci-dessous. Acceptez l’avertissement uniquement si l’aspect des exclusions sans éclairage convient. Le plugin sauvegarde le niveau avant de créer la copie. Le bake à 512 px utilise Lumen GI indépendamment du trajet du joueur. Le mode standard conserve ses seuils et ses protections.

- Sur cette copie uniquement, les zones manquantes sont estimées avec la moyenne des mesures du même emplacement de matériau dans une cellule spatiale, puis du même emplacement sur l’objet si la cellule est vide. Au-delà de 25 % de texels manquants ou sans mesure pour un emplacement nécessaire, le mesh reste exclu. Une estimation peut lisser les ombres et les détails.
- Si les UV échouent, le plugin essaie les autres canaux puis, pour un mesh à un seul modèle source et un canal libre, tente un dépliage de lightmap sur un duplicata. Consultez `report.txt` pour le canal, les estimations et les duplicatas. Les matériaux et meshes sources restent intacts.
- **Gardez le plugin actif dans le jeu packagé.** Le module `SoftBakingRuntime` détecte le tag `SoftBaking.NoLighting.v1` dans les paramètres du monde. Il coupe l’éclairage, les ombres dynamiques, la GI et les reflets Lumen pour les vues de jeu de ce monde, même si des exclusions subsistent. Les acteurs lumière restent en place, les réglages globaux du projet restent inchangés et la vue éditeur peut rester éclairée. Testez en jeu. Le rapport peut donc indiquer zéro lumière native désactivée.
- Les objets dynamiques et les Blueprints ne sont pas convertis. Leur rendu change aussi. Les ombres des arbres sur le terrain disparaissent sur ArchVis. Pour revenir au rendu hybride, retirez le tag de la copie dans World Settings. Pour retrouver les matériaux originaux, rouvrez la carte source.
- Aperçu testé sur UE 5.9.0 Win64 uniquement. Les validations des autres moteurs ci-dessous concernent la 1.0.0.

### ArchVis · mesures Shipping 5.9.0

Sur les 174 acteurs de mesh natifs, 46 sont candidats. En 1.0, 21 échouaient au contrôle de profondeur (plus de 5 % absents ou trous subsistant après huit passes de dilatation) et CWall_004 échouait au contrôle UV. L’aperçu convertit les 46, dont un duplicata avec UV régénérés. 168 026 texels sur 5 784 023 sont estimés (2,9 %). Les 128 autres composants potentiellement éclairés restent hors bake.

| Variante / Variant | FPS | P95 ms | GPU ms |
|---|---:|---:|---:|
| A · Original + Lumen | 222.80 | 5.44 | 3.81 |
| B · Bake + Lumen | 223.41 | 5.45 | 3.62 |
| C · Bake sans éclairage / unlit | 412.85 | 2.93 | 1.42 |

Même copie ArchVis adaptée que ci-dessous, Windows Shipping hors écran, i9-14900K, RTX 5070 Ti, DX12 SM6, GI Épique, 1 920 × 1 080 à 100 %, VSync désactivée. Neuf lancements (ABC, CAB, BCA). Après 600 images de chauffe, trois boucles identiques de 600 images par lancement. Médianes des trois lancements par variante. FPS calculés avec le temps moyen entre débuts de trame, P95 en millisecondes, temps GPU moyen par lancement via RHI. Les quatre indicateurs de rendu (éclairage, GI Lumen, reflets Lumen, ombres dynamiques) sont contrôlés sur les 16 200 images. Les réglages du projet restent identiques. C gagne 85,3 % de FPS face à A sur ce trajet avec une apparence différente. Les dalles sont plus sombres dans B et C. Le bake seul apporte peu ici.

## 1.0.0 stable · périmètre et contrôles

La version stable couvre les cartes autonomes Win64 avec Static Mesh Actors opaques. Le mode par captures standard est le point de départ. UV Direct et Lumen GI restent expérimentaux. Le plugin ne garantit ni un gain de FPS ni un rendu identique au viewport.

La sauvegarde revérifie les fichiers source après la copie. Le plugin attend la compilation des shaders avant les captures et l’affectation des matériaux. Une texture entièrement noire ou contenant une valeur HDR non finie est refusée. Le mesh conserve son matériau et les lumières restent actives. Un objet volontairement noir peut donc être écarté.

Après enregistrement de la carte, consultez `report.txt` à côté de `verified.txt` dans le dossier de sauvegarde. Il associe chaque candidat à son matériau ou à un motif de refus. `Guard 1` indique une extinction bloquée. `Guard 0` indique que la protection initiale autorisait le choix. La ligne `Lumières désactivées` donne le nombre de lumières effectivement désactivées après revérification des matériaux. Une affectation incomplète empêche la finalisation de la copie. Les acteurs hors sélection ne figurent pas dans ce rapport. Après une interruption, utilisez la carte source et vérifiez les assets partiels avant de relancer.

### Performances en jeu · ArchVis avec Lumen

**Aucun gain reproductible démontré.** Les plages de FPS se recouvrent largement et les trois variantes restent autour de 497 appels de rendu. Les deux modes convertissent 24 des 46 candidats à 512 px. Les exclusions imposent de garder les lumières. Ne désactivez pas Lumen globalement sur cette base.

| Variante / Variant | FPS méd. / median | Min–max | P95 ms | GPU ms |
|---|---:|---:|---:|---:|
| A · Original | 158.02 | 98.02–181.09 | 8.03 | 4.65 |
| B · Capture | 143.78 | 113.37–170.46 | 10.84 | 5.14 |
| C · Lumen GI | 177.76 | 99.36–189.76 | 7.08 | 4.38 |

UE 5.9.0, Windows, i9-14900K et RTX 5070 Ti, DX12 SM6, Lumen logiciel, GI Épique, 1080p à 100 %, VSync désactivée. Jeu hors écran via `UnrealEditor -game` Development. La version Shipping reste à tester. Copie du SampleLevel ArchVis avec GameMode natif et départ commun en raison de Blueprints CollaborativeViewer manquants. Les 174 acteurs de mesh natifs ont été réglés en statique et le terrain exclu.

Neuf lancements (ABC, CBA, BAC), 600 images de chauffe puis trois boucles identiques de 600 images. Médianes des trois lancements pour chaque colonne hors plage. FPS = 1 000 / temps moyen en ms. P95 mesure le temps sous lequel se situent 95 % des images. GPU indique le temps GPU moyen par lancement, toutes passes comprises. La caméra ne sert qu’au test.

Sur la vue à l’image 450, l’erreur absolue moyenne RVB médiane sur 255 atteint 14,45 en capture standard et 7,29 avec Lumen GI. Les dalles s’assombrissent en mode standard. Une seule vue ne suffit pas pour juger toute la scène.

### Contrôle du plateau · bêta 1

La première image après rechargement pouvait encore afficher des ressources temporaires. Le banc de test attend maintenant les textures HDR, rafraîchit leurs ressources, écarte la première lecture et vérifie neuf zones du décor. Ces étapes concernent les mesures automatisées. Dans l’éditeur, attendez la fin du chargement avant de juger la copie.

Les résultats visuels de la version 0.5 sont donc à considérer comme historiques. À 512 px, lampes actives, les captures standard et Lumen diffèrent de 3,50 sur 255 en moyenne sur les pixels non noirs de la capture standard. La scène de 17 objets conserve ses lumières pour les exclusions. La comparaison ne mesure ni les FPS ni la fidélité à un viewport Lumen.

### Contrôle local des sauvegardes

Depuis le dossier du plugin sous PowerShell, exécutez la commande suivante avec le chemin du dossier de sauvegarde.

```powershell
./Tools/Test-SoftBakingBackup.ps1 -Folder "D:/Projet/Saved/SoftBaking/Backups/ID"
```

Le contrôle lit les tailles et empreintes des fichiers listés dans `verified.txt`. Il ne modifie aucun fichier. Il détecte des corruptions accidentelles et ne garantit pas l’authenticité du manifeste ni la disponibilité des assets externes.

## Installation sous Windows

1. Fermez Unreal Editor. Placez le dépôt dans `<Projet>/Plugins/SoftBaking`. Le descripteur doit se trouver directement dans ce dossier.
2. Compilez la cible **Development Editor** du projet avec la chaîne C++ adaptée à votre version d’UE5. Pour un projet Blueprint, compilez le plugin séparément avec Unreal Automation Tool puis copiez le dossier obtenu dans `Plugins/SoftBaking`. Choisissez un **nouveau dossier vide hors du dépôt** pour la sortie.
3. Activez **Soft Baking** dans **Édition → Plugins** et redémarrez.

```powershell
& "$Engine/Build/BatchFiles/RunUAT.bat" BuildPlugin "-Plugin=$PWD/SoftBaking.uplugin" "-Package=$Output" -TargetPlatforms=Win64
```

Définissez `$Engine` avec le chemin du dossier `Engine` et `$Output` avec le nouveau dossier de destination. Lancez la commande depuis une copie propre du dépôt. Chaque build du moteur nécessite ses propres binaires.

## Convertir un niveau

1. Commencez par une petite carte enregistrée sous `/Game`. Enregistrez tous les assets, quittez le mode jeu et attendez la fin du chargement des textures et des shaders. Le plugin bloque les niveaux avec World Partition, acteurs externes ou sous-niveaux en streaming.
2. Ajoutez le **tag d’acteur** `SoftBakeSkip` aux objets ou lumières à préserver. Pensez aux surfaces animées, réfléchissantes ou déformées par le matériau.
3. Ouvrez **Outils → Soft Baking → Analyze level**. Le décompte est provisoire. Seuls les acteurs Static Mesh natifs à mobilité statique et matériaux opaques simple face sont candidats. Les classes Blueprint, acteurs enfants et instances de végétation sont exclus.
4. Choisissez **Backup + Bake** ou **Backup + UV Direct** en **256**, **512** ou **1024** pixels par objet. La résolution est fixe pour toute la conversion. Confirmez la destination.
5. L’éditeur ouvre la copie. Si un candidat a été écarté ou qu’un composant possède encore un matériau éclairé ou inconnu, les lumières restent actives. Le journal de sortie liste les composants concernés. Sinon, vous pouvez masquer les composants racines de lumière des acteurs natifs dans la copie ou les conserver en mode hybride. Gardez les lumières pour les acteurs créés à l’exécution, les effets ou le brouillard qui échappent au contrôle des matériaux. L’environnement, l’éclairage global et le post-traitement restent inchangés.
6. Retrouvez le résultat dans `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Consultez le journal de sortie pour les objets écartés. Un arrêt ou une erreur peut laisser des assets partiels dans le dossier généré.

## Sauvegarde et restauration

Avant d’enregistrer la copie, le plugin duplique la carte sur disque et les fichiers associés reconnus, dont le paquet conventionnel `_BuiltData`, dans `Saved/SoftBaking/Backups/<UTC>_<id>/`. Il contrôle les tailles et les empreintes MD5 puis écrit `verified.txt` en dernier. En cas d’échec, la conversion s’arrête. Une carte nouvelle ou modifiée doit d’abord être enregistrée.

Pour revenir en arrière, rouvrez la carte source. En cas de perte, fermez l’éditeur, conservez séparément les fichiers actuels et vérifiez le manifeste. Restaurez le lot à son chemin initial dans une **copie de travail** du projet. Ouvrez la carte et vérifiez ses références. La sauvegarde reste sur le disque du projet. Elle exclut les assets référencés, la configuration, les plugins et les changements non enregistrés. Conservez une sauvegarde indépendante du projet.

## Lumen GI · expérimental, UE 5.1 et versions ultérieures

Dans **Outils → Soft Baking**, choisissez **Sauvegarde + Lumen GI / Backup + Lumen GI (512 px, alpha)**. Utilisez le rendu différé, Shader Model 6, Lumen pour l’illumination globale, les champs de distance des meshes et la qualité GI élevée ou supérieure. Redémarrez après modification des réglages du projet et attendez la compilation. Le plugin vérifie les principaux prérequis avant de créer la copie. Il ne modifie aucun réglage global. Le mode est absent sur UE 5.0.

Cette variante du mode par captures demande l’éclairage indirect diffus à Lumen. Elle conserve un historique temporaire par mesh et lance cinq rendus de préparation à chaque changement de direction. Les vues de travail dépendent de la géométrie, jamais des caméras du niveau. Le plugin désactive les reflets Lumen dans ces vues. Il enregistre la couleur HDR complète dans les UV, sans séparer la contribution indirecte. UV Direct reste indépendant de Lumen.

Le rendu est figé. Les traces écran, les vues isolées, les caches incomplets et les fuites de lumière peuvent créer des écarts. La préparation augmente le temps de bake et la mémoire GPU. Vérifiez le résultat dans la copie avant de couper les lumières. Les surfaces Unlit émissives peuvent influencer les objets encore éclairés si Lumen reste actif.

Le test Lumen utilise UE 5.9.0, DirectX 12 et SM6. Les tests de compatibilité des autres versions utilisent UV Direct. Pour reproduire le test Lumen dans un HostProject temporaire configuré pour Lumen, ajoutez `-dx12 -sm6 -SoftBakingLumen` aux arguments de vérification, sans `-SoftBakingUV`. Le test StageLab se limite alors à 512 px. La référence de ce test est une capture standard, pas une référence photométrique Lumen.

Dans la version 0.5, sur le plateau de 17 objets, les deux modes par captures ont converti 13 candidats sur 14 à 512 px. Le bake a pris 20,11 s avec Lumen et 9,19 s sans Lumen dans ces deux essais. Images identiques avec lampes conservées. Après extinction forcée, les rendus diffèrent de 4,05 sur 255 en moyenne sur les pixels non noirs du témoin. Aucun gain de FPS démontré.

## UV Direct · expérimental

Dans **Outils → Soft Baking**, choisissez **Backup + UV Direct** à 256, 512 ou 1024 px. Commencez à 512 px sur un petit décor opaque à éclairage direct. La sauvegarde vérifiée, la copie du niveau, les exclusions et la protection des lumières sont communes aux deux modes. Le mode UV Direct ne bascule jamais automatiquement sur des captures.

1. Le module MaterialBaking d’Unreal évalue la couleur de base, le métal et l’émission sur un carré UV0 par matériau. Cette étape utilise le GPU.
2. Chaque texel des UV de lightmap du LOD0 retrouve sa position, sa normale interpolée et son matériau. Le CPU calcule la lumière diffuse des sources directionnelles, ponctuelles et spots visibles. Les sources mobiles sont figées dans leur état actuel.
3. Un rayon par source teste les ombres dures contre les triangles opaques des composants Static Mesh ordinaires, statiques et visibles, sans dépendre des collisions. Un objet exclu peut projeter son ombre. Les Blueprints restent inchangés. Les résultats entièrement noirs sont écartés pour éviter les remplacements accidentels.

**Limites.** Ce mode convient aux matériaux Default Lit simples. Il répète le carré UV0 et ne reproduit pas fidèlement les autres canaux, les couleurs de sommets, les coordonnées monde, les normales de texture, les déformations ou les expressions dépendantes de la vue. Il ne simule ni rebonds, ni Lumen, ni Skylight, ni sources rectangulaires, ni reflets spéculaires. Les métaux peuvent devenir très sombres. Les instances, la végétation masquée et les objets mobiles ne projettent pas d’ombres dans ce calcul. Le coût mémoire augmente avec les triangles et les matériaux distincts. Vérifiez le rendu avant toute extinction des lumières.

Pour reproduire les tests ci-dessous avec UV Direct, ajoutez `-SoftBakingUV` à la commande de l’hôte temporaire. Le test du cube vérifie aussi l’occultation, la distance à la source, la désactivation des ombres et le cône du spot.

## Backup + Bake · méthode par captures et limites

Le plugin parcourt les triangles du LOD0 dans le canal UV de lightmap existant. Six captures temporaires fournissent la couleur HDR et la profondeur. Si au moins 0,1 % des pixels UV valides manquent, huit vues obliques du décor complet tentent de les récupérer avec leurs ombres. Une dernière passe isole le mesh pour combler les trous restants. Elle peut perdre les ombres d’autres objets. Chaque passe préserve les pixels déjà obtenus. Le journal distingue la scène, l’isolation et la dilatation. Les pixels obliques sont inclus dans le total de la scène.

En mode hybride, utilisez le tag `SoftBakeSkip` sur les grandes surfaces qui doivent recevoir des ombres dynamiques, par exemple une pelouse sous des arbres. Ces surfaces conservent leurs matériaux et le plugin garde les lumières actives. Les caméras du niveau et le Sequencer n’interviennent pas dans le bake.

Le plugin teste le centre et les huit coins de la boîte englobante contre les autres meshes candidats plus grands en utilisant les angles solides signés. Cette estimation suppose des volumes fermés avec normales orientées vers l’extérieur. Le plugin écarte les objets sans couverture initiale, les UV hors limites, les chevauchements détectés, les objets avec plus de 5 % de pixels manquants après récupération ou des trous après huit passes de dilatation. UE 5.0 à 5.3 utilisent une profondeur 16 bits et écartent les objets dont la sphère englobante dépasse 200 m de rayon.

La méthode peut figer des reflets, perdre de la lumière indirecte et créer des coutures ou des débordements de couleur. Contrôlez les objets concaves, les parois fines, les autres LOD, les géométries de secours Nanite et l’exposition. Un objet déplacé conserve son ancien éclairage. Cette version ne génère pas d’UV, ne fusionne aucun mesh, ne désactive pas Lumen globalement et ne reproduit pas tout le rendu Lumen. Les textures et matériaux individuels peuvent augmenter la mémoire et le coût des appels de rendu. Mesurez le temps GPU et la mémoire sur votre scène avant exploitation.

## Versions testées

Compilation Win64 Development Editor et test des deux cubes réussis sous UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. Pour les versions 5.0, 5.1 et 5.3 à 5.7, les plugins tiers en conflit ont été exclus de l’environnement de compilation. Sous 5.1, le test a réussi puis l’hôte sans interface a dû être fermé séparément. Le test vérifie aussi le rechargement après extinction sur une carte entièrement convertie et la préservation d’une lumière exclue.

## Vérification

Sur un **HostProject** temporaire isolé généré par UAT, activez le plugin et lancez l’éditeur avec un périphérique graphique et les arguments suivants. Le test crée des cartes temporaires et change la carte active.

```text
-unattended -RenderOffscreen -SoftBakingScratch -ExecCmds="Automation RunTests SoftBaking.IsolatedCube" -TestExit="Automation Test Queue Empty"
```

Vérifiez le succès du test, une valeur HDR positive et un décompte de 1/1. Le test couvre aussi le refus d’une carte modifiée, le refus d’écraser une sauvegarde, l’intégrité du fichier source, un cube exclu et la réouverture des deux cartes.

Sous UE 5.9, lancez `SoftBaking.StageLab` dans le même hôte temporaire. Le test enregistre des PNG dans Saved, recharge les trois résultats puis force temporairement l’extinction en mémoire pour comparaison. Sur un plateau de 17 objets, 13 des 14 candidats ont été convertis à chaque résolution. Le cube enfermé a été écarté. Un Blueprint, un objet mobile et un objet marqué ont conservé leurs matériaux. La protection maintient les lumières. À 512 px, la part des pixels UV récupérés en isolation est passée de 30,1 % à 18,2 % par rapport à la 0.2. La qualité peut varier selon les surfaces. Contrôlez les ombres à la résolution de diffusion.

### Essai sur une scène d’architecture

Sur une copie du modèle ArchVis d’UE 5.9, les acteurs Static Mesh natifs ont été réglés sur Static avant toute comparaison. La pelouse a reçu le tag `SoftBakeSkip` pour préserver les ombres des arbres. À 512 px, la 0.3 a converti 24 candidats sur 46, contre 17 pour la 0.2. Davantage de surfaces ont changé. L’écart absolu moyen RVB par rapport à la source est passé de 0,41 à 0,92 sur 255. Le meilleur compromis dépend du plan.

Sur une RTX 5070 Ti, la médiane des durées GPU de la capture 1080p hors écran était de 2,209 ms avant et 2,201 ms après conversion en 0.3. Trois séries de 96 mesures par état ont été réalisées après chauffe. Cet écart reste dans la variabilité des mesures. L’essai porte sur une seule vue fixe dans l’éditeur et ne démontre aucun gain de FPS.

### Résultats UV Direct · 0.4 alpha

Sur le plateau UE 5.9, 13 candidats sur 14 sont convertis aux trois résolutions. À 512 px, l’écart absolu moyen RVB sur les 312 167 pixels non noirs de la référence passe de 15,33 à 12,54 sur 255 face aux captures 0.3 quand on force les lampes à zéro pour le diagnostic. En usage normal avec les lampes conservées, il passe de 2,15 à 2,29. Certaines ombres dures sont plus marquées.

Sur la même copie ArchVis à 512 px, UV Direct convertit 20 objets sur 46. Un objet a des UV invalides et 25 produisent une texture entièrement noire. Ils gardent leurs matériaux et les lumières restent actives. L’écart moyen atteint 1,08 sur 255. La médiane GPU passe de 2,824 à 2,665 ms sur 288 captures 1080p par état, soit environ 5,6 % de moins. Une seule vue hors écran sur RTX 5070 Ti ne permet pas de prédire les FPS en jeu.

---

# English

[Français](README.fr.md) · English | Unreal Engine 5 · Editor · **1.1.0-preview.2**

Turn opaque static props into individual Unlit surfaces in a new level. The source meshes, transforms, hierarchy, collisions and material assets stay shared. Each converted actor receives a separate HDR texture and a material override. No runtime plugin is required by these generated assets.

## 1.1 · preview 2, visual fidelity in lighting-free copies

On UE 5.9 Win64, add these **actor tags** to native static Static Mesh Actors before saving the scene. Use one role per actor. Then select **Tools → Soft Baking → Lighting-free game copy**. Project settings remain unchanged. Keep the runtime module enabled. Blueprints and actors marked `SoftBakeSkip` stay excluded.

| Tag | Effect and limitations |
|---|---|
| `SoftBakeGround` | For opaque ground with the same direct parent material on all slots, accessible base color and lightmap UVs. The plugin projects depth along the dominant directional light into a 1,024 px UV mask. Ground color is boosted. Shadows stay fixed as objects move or wind animates leaves. |
| `SoftBakeFoliage` | Duplicates opaque and masked parent materials with accessible base color. Keeps leaf cutouts and adjusts color using surface normals. Material instances and material attribute graphs are not adapted. |
| `SoftBakeGlass` | Replaces translucent slots with generic Unlit glass using sky tint and Fresnel opacity. No actual environment reflections or physical refraction. Angular response requires no bake camera. |

These treatments are experimental. Inspect the conversion report and in-game appearance. `Proxy` entries count material slots, not additional meshes. Native light counts do not measure in-game rendering flags.

### Shipping comparison · UE 5.9.0

| Variante / Variant | FPS | P95 ms | GPU ms |
|---|---:|---:|---:|
| A · ArchVis + Lumen | 244.94 | 5.06 | 3.77 |
| B · 1.1 P1 | 525.80 | 2.36 | 1.46 |
| C · 1.1 P2 | 549.80 | 2.27 | 1.40 |

Nine offscreen Windows Shipping launches on the same adapted ArchVis copy, i9-14900K, RTX 5070 Ti, DX12 SM6, 1080p at 100%, VSync off. Reference A uses software Lumen with Epic GI. B and C disable lighting, dynamic shadows, Lumen GI and reflections. All four flags are checked every measured frame. Order ABC, CAB, BCA, 600 warm-up frames followed by 1,800 measured frames per launch. Medians of three launches per variant, FPS calculated from mean frame duration, P95 frame time and mean RHI GPU time. The FPS difference between B and C is modest and their ranges overlap.

For C, tags were applied to a working copy. Previously excluded terrain and paving receive shadows, three trees use the foliage mode and glazing uses glass mode. All 47 opaque candidates converted and 136 material slots were adapted. Median mean absolute RGB error against A dropped from 33.98 to 17.13 out of 255 at frame 450. Shadows are denser than in the reference. Leaves improve slightly. Glass facade error drops from 18.25 to 16.78, while a second glazing region changes from 12.67 to 12.77. This single framing cannot predict other viewpoints or temporal stability.

## 1.1 preview P1 · lighting-free game copy

Save your standalone map and meet the Lumen GI prerequisites below. Choose **Tools → Soft Baking → Lighting-free game copy**. Accept the warning only if you can tolerate unlit exclusions. The plugin backs up the level before creating the copy. The 512 px bake uses Lumen GI independently of the player path. Standard mode retains its thresholds and safeguards.

- For this copy only, missing samples use the mean measured color for the same material slot within a spatial cell, falling back to that slot across the object. Meshes with more than 25% missing texels or no measurement for a required slot are skipped. Estimation can smooth shadows and details.
- If UV validation fails, the plugin tries other channels, then attempts a lightmap unwrap on a duplicate for meshes with one source model and a spare channel. Check `report.txt` for channels, estimates and duplicates. Original meshes and materials stay intact.
- **Keep the plugin enabled in the packaged game.** The `SoftBakingRuntime` module detects the `SoftBaking.NoLighting.v1` world settings tag. It switches off lighting, dynamic shadows, Lumen GI and reflections for game views of that world, even with exclusions. Light actors stay in place, global project settings remain unchanged and the editor viewport may remain lit. Test in game. The report can therefore show zero native lights switched off.
- Dynamic objects and Blueprints are not converted. Their appearance also changes. Tree shadows on the ground disappear in ArchVis. To restore hybrid rendering, remove the tag in the copy’s World Settings. To restore original materials, reopen the source map.
- Preview tested on UE 5.9.0 Win64 only. Other engine validations below refer to 1.0.0.

### ArchVis · Shipping 5.9.0 results

Of 174 native mesh actors, 46 qualified. In 1.0, 21 failed depth coverage (more than 5% missing or gaps after eight dilation passes) and CWall_004 failed UV validation. The preview converts all 46, including one duplicate with regenerated UVs. 168,026 out of 5,784,023 texels are estimated (2.9%). The other 128 potentially lit components remain outside the bake.

| Variante / Variant | FPS | P95 ms | GPU ms |
|---|---:|---:|---:|
| A · Original + Lumen | 222.80 | 5.44 | 3.81 |
| B · Bake + Lumen | 223.41 | 5.45 | 3.62 |
| C · Bake sans éclairage / unlit | 412.85 | 2.93 | 1.42 |

Same adapted ArchVis copy described below, offscreen Windows Shipping, i9-14900K, RTX 5070 Ti, DX12 SM6, Epic GI, 1920 × 1080 at 100%, VSync off. Nine launches (ABC, CAB, BCA). After 600 warm-up frames, three identical 600-frame loops per launch. Medians across three launches per variant. FPS from mean frame-start intervals, P95 in milliseconds, mean GPU time per launch via RHI. Four rendering flags (lighting, Lumen GI, Lumen reflections, dynamic shadows) checked across all 16,200 frames. Project settings remain identical. C gains 85.3% FPS over A along this route with a change in appearance. Paving is darker in B and C. Baking alone makes little difference here.

## 1.0.0 stable · scope and checks

The stable release covers standalone Win64 maps with opaque Static Mesh Actors. Start with standard captures. UV Direct and Lumen GI remain experimental. The plugin guarantees neither a frame rate gain nor an exact viewport match.

Backup checks the source files again after copying. The plugin waits for shader compilation before capturing and assigning materials. It rejects completely black textures and non-finite HDR values. The mesh keeps its material and lights stay on. Intentionally black objects may therefore be skipped.

After saving the map, open `report.txt` beside `verified.txt` in the backup directory. It lists each candidate with its material or rejection reason. `Guard 1` means light shutdown was blocked. `Guard 0` means the initial check allowed the choice. The `Lights disabled` line counts actual changes after rechecking materials. Incomplete assignments prevent finalizing the copy. Actors outside the candidate list are omitted. After interruption, return to the source map and inspect partial assets before retrying.

### Game performance · ArchVis with Lumen

**No reproducible speedup demonstrated.** FPS ranges overlap substantially and all variants stay near 497 draw calls. Both modes convert 24 of 46 candidates at 512 px. Exclusions require keeping lights on. These results do not justify disabling Lumen globally.

| Variante / Variant | FPS méd. / median | Min–max | P95 ms | GPU ms |
|---|---:|---:|---:|---:|
| A · Original | 158.02 | 98.02–181.09 | 8.03 | 4.65 |
| B · Capture | 143.78 | 113.37–170.46 | 10.84 | 5.14 |
| C · Lumen GI | 177.76 | 99.36–189.76 | 7.08 | 4.38 |

UE 5.9.0, Windows, i9-14900K and RTX 5070 Ti, DX12 SM6, software Lumen, Epic GI, 1080p at 100%, VSync off. Offscreen Development game via `UnrealEditor -game`. Shipping remains untested. ArchVis SampleLevel copy with native GameMode and shared start because CollaborativeViewer Blueprints were missing. All 174 native mesh actors were set to static and terrain was excluded.

Nine launches (ABC, CBA, BAC), 600 warm-up frames followed by three identical 600-frame loops. Each column except range reports the median of three launches. FPS = 1,000 / mean frame time in ms. P95 is the time within which 95% of frames completed. GPU measures mean GPU time per launch across all passes. The camera path is only used for testing.

At frame 450, median mean absolute RGB error out of 255 was 14.45 for standard capture and 7.29 for Lumen GI. Standard capture darkens the paving. A single view cannot assess the whole scene.

### Stage verification · beta 1

The first image after reload could still display temporary resources. The test harness now waits for HDR textures, refreshes their render resources, discards the first readback and checks nine areas of the set. These steps apply to automated measurements. In the editor, wait for loading to finish before assessing the copy.

Treat the 0.5 visual results as historical. At 512 px with lights on, standard and Lumen captures differ by 3.50 out of 255 on average over nonblack standard capture pixels. The 17-object scene keeps its lights for excluded actors. This comparison measures neither FPS nor fidelity to a Lumen viewport.

### Local backup verification

From the plugin folder in PowerShell, run the following command using your backup folder path.

```powershell
./Tools/Test-SoftBakingBackup.ps1 -Folder "D:/Project/Saved/SoftBaking/Backups/ID"
```

This read-only check compares sizes and checksums for the files listed in `verified.txt`. It detects accidental corruption and cannot guarantee manifest authenticity or availability of external assets.

## Install on Windows

1. Close Unreal Editor. Place this repository in `<Project>/Plugins/SoftBaking`. The descriptor should be directly inside that folder.
2. Build your project's **Development Editor** target with the matching UE5 C++ toolchain. For a Blueprint-only project, build the plugin separately with Unreal Automation Tool, then copy the packaged folder to `Plugins/SoftBaking`. Use a **new, empty output directory outside the repository**.
3. Enable **Soft Baking** in **Edit → Plugins** and restart.

```powershell
& "$Engine/Build/BatchFiles/RunUAT.bat" BuildPlugin "-Plugin=$PWD/SoftBaking.uplugin" "-Package=$Output" -TargetPlatforms=Win64
```

Set `$Engine` to the engine's `Engine` directory and `$Output` to the new destination. Run from a clean checkout. Each engine build needs its own binaries.

## Bake a level

1. Start with a small, saved map under `/Game`. Save all assets, stop PIE and let shaders and textures finish loading. World Partition, external actors and streaming levels are blocked.
2. Add the **actor tag** `SoftBakeSkip` to props or native lights you want to preserve. Use it for moving, reflective, animated or vertex-displaced surfaces.
3. Open **Tools → Soft Baking → Analyze level**. The count is provisional. The plugin considers native static mesh actors with static mobility and opaque, single-sided materials. Blueprint subclasses, child actors and instanced foliage are outside the conversion.
4. Choose **Backup + Bake** or **Backup + UV Direct** at **256**, **512** or **1024** pixels per object. A single fixed size applies throughout the run. Confirm the new destination.
5. The editor opens the copy. If any candidate was skipped or a component still has a lit or unknown material slot, lights stay on. The Output Log lists affected components. Otherwise you can hide native root light components in the copy or keep them for hybrid use. Keep lights for spawned actors, effects, fog or other dependencies the material scan cannot detect. Environment settings, GI and post-processing remain unchanged.
6. Find the result in `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Check the Output Log for skipped actors. Cancellation or an error can leave assets in this output folder.

## Backup and recovery

Before Save As, the plugin copies the saved map and recognized adjacent package files, including conventional `_BuiltData`, to `Saved/SoftBaking/Backups/<UTC>_<id>/`. It checks sizes and MD5 checksums and writes `verified.txt` last. A failed check blocks conversion. An unsaved or modified map must be saved first.

Normally, reopen the original level. For recovery, close the editor, preserve the current files separately, verify the manifest and restore the matching set to the original path in a **working copy** of the project. Open the map and verify its references. The backup shares the project disk and excludes referenced assets, configuration, plugins and unsaved changes. Keep a separate project backup.

## Lumen GI · experimental, UE 5.1 and later

In **Tools → Soft Baking**, select **Sauvegarde + Lumen GI / Backup + Lumen GI (512 px, alpha)**. Use deferred rendering, Shader Model 6, Lumen global illumination, mesh distance fields and High or higher GI quality. Restart after changing project settings and wait for compilation. The plugin checks key prerequisites before creating the copy. It does not change global settings. This option is absent in UE 5.0.

This capture mode requests diffuse indirect lighting from Lumen. It keeps temporary history per mesh and performs five warm-up renders at each change of direction. Working views depend on geometry and never on level cameras. Lumen reflections are disabled in these views. The full HDR color is stored in UV space without separating indirect light. UV Direct remains independent of Lumen.

The result is frozen. Screen traces, isolated views, incomplete caches and light leaks can cause discrepancies. Warm-up increases bake time and GPU memory use. Inspect the copy before disabling lights. Emissive Unlit surfaces may influence remaining lit objects if Lumen stays enabled.

Lumen testing uses UE 5.9.0, DirectX 12 and SM6. Compatibility tests on other versions use UV Direct. To reproduce the Lumen test in a temporary Lumen-enabled HostProject, add `-dx12 -sm6 -SoftBakingLumen` to the verification arguments and omit `-SoftBakingUV`. StageLab then runs at 512 px only. Its reference is a standard capture and cannot validate photometric accuracy against a Lumen viewport.

In version 0.5, on the 17-object stage both capture modes converted 13 of 14 candidates at 512 px. Baking took 20.11 s with Lumen and 9.19 s without Lumen in these two runs. Images were identical with lights retained. With lights forcibly disabled, the renders differ by 4.05 out of 255 on average over nonblack control pixels. No frame rate gain established.

## UV Direct · experimental

Select **Tools → Soft Baking → Backup + UV Direct** at 256, 512 or 1024 px. Start at 512 px on a small opaque set with direct lighting. Both modes use the same verified backup, map copy, exclusions and lighting guard. UV Direct never falls back to scene captures.

1. Unreal’s MaterialBaking module evaluates base color, metallic and emission on one UV0 square per material. This step uses the GPU.
2. Each LOD0 lightmap texel maps to a position, interpolated normal and material. The CPU computes diffuse lighting from visible directional, point and spot lights. Movable lights are frozen in their current state.
3. One ray per light tests hard shadows against opaque triangles on ordinary visible static mesh components with static mobility. Collision is irrelevant. Excluded objects can cast shadows. Blueprints remain unchanged. Completely black results are skipped to avoid accidental replacements.

**Limitations.** Use simple Default Lit materials. Sampling a repeating UV0 square cannot accurately reproduce other UV channels, vertex colors, world coordinates, normal maps, deformation or view-dependent expressions. There is no bounce lighting, Lumen, skylight, rectangular light or specular reflection contribution. Metals may become very dark. Instances, masked foliage and moving objects do not cast shadows in this calculation. Memory use grows with triangle and unique material counts. Inspect the result before disabling lights.

To run the tests below in UV Direct mode, append `-SoftBakingUV` to the scratch host command. The cube test also checks occlusion, distance to the source, shadow disabling and spot cone rejection.

## Backup + Bake · capture method and limitations

The plugin rasterizes LOD0 triangles in the existing lightmap UV channel. It looks up HDR color and depth from six temporary scene captures per mesh. If at least 0.1% of valid UV texels are missing, eight diagonal views of the complete scene try to recover them with their shadows. An isolated pass fills remaining holes. It can miss shadows from other objects. Earlier samples are never overwritten by the next pass. The Output Log breaks down scene, isolated and dilated texels. Oblique samples are included in the scene total.

For hybrid levels, tag large surfaces that need dynamic cast shadows, such as a lawn under trees, with `SoftBakeSkip`. These surfaces stay lit and the plugin keeps the lights on. Neither level cameras nor Sequencer drive the bake.

A containment check tests the centre and corners of the object bounds against larger candidate meshes using signed solid angles. It is a heuristic for closed, outward-facing solids. Objects with no initial coverage, invalid UVs, detected overlaps, over 5% missing coverage after recovery or holes after eight dilation passes are skipped. UE 5.0–5.3 use half-float depth and skip bounds radii over 200 m.

This approximation can freeze reflections, miss indirect lighting or produce seams and color bleed. Check concave objects, thin surfaces, other LODs, Nanite fallback geometry and exposure. Moving a baked object leaves its captured lighting fixed. The plugin does not generate UVs, merge meshes, disable Lumen globally or reproduce a complete Lumen render. Individual textures and materials may raise memory and draw costs. Compare GPU time and memory on your target scene before deployment.

## Tested builds

The Win64 Development Editor build and the two-cube conversion test passed on UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. For 5.0, 5.1 and 5.3–5.7 the build environment excluded conflicting third-party plugins. The 5.1 test reported success but the unattended host had to be closed separately. The test also checks that light shutdown persists on a fully converted map and that an excluded light stays on.

## Verification

In an isolated UAT **HostProject** with the plugin enabled, run the editor with a graphics device and the following arguments. The test creates temporary levels and changes the active map.

```text
-unattended -RenderOffscreen -SoftBakingScratch -ExecCmds="Automation RunTests SoftBaking.IsolatedCube" -TestExit="Automation Test Queue Empty"
```

Check for a successful test, a positive HDR peak and a converted count of 1/1. The test also covers a dirty map, refusal to overwrite a backup, source file integrity, a skipped cube and reloading both levels.

On UE 5.9, run `SoftBaking.StageLab` in the same disposable host. It saves PNGs in Saved, reloads the three results and temporarily forces lights off in memory for comparison. On a stage with 17 separate props, 13 of 14 candidates converted at each size. The enclosed cube was skipped. A Blueprint, a movable object and a tagged prop kept their materials. The guard retained the lights. At 512 px, the share of UV texels recovered in isolation fell from 30.1% to 18.2% compared to 0.2. Greater scene coverage does not guarantee better results everywhere. Check cast shadows at your delivery resolution.

### Architectural scene test

In a local UE 5.9 test using the ArchVis sample, native static mesh actors were set to Static in the test copy before all comparisons. The lawn was tagged `SoftBakeSkip` to preserve tree shadows. At 512 px, 0.3 converted 24 of 46 candidates versus 17 with 0.2. More surfaces changed, so the mean absolute RGB error against the source increased from 0.41 to 0.92 on a 0–255 scale. The best setting depends on the shot.

On an RTX 5070 Ti, median GPU timestamps for the 1080p offscreen capture were 2.209 ms before and 2.201 ms after the 0.3 bake. Three batches of 96 samples per state were measured after warm-up. This small difference falls within run-to-run variation. These numbers cover one fixed view in the editor and do not establish an FPS improvement.

### UV Direct results · 0.4 alpha

On the UE 5.9 stage, 13 of 14 candidates convert at all three resolutions. At 512 px, mean absolute RGB error over the 312,167 nonblack reference pixels changes from 15.33 to 12.54 out of 255 compared with 0.3 captures when lights are forcibly disabled for diagnosis. In normal use with lights retained, it changes from 2.15 to 2.29. Some hard shadows are more pronounced.

On the same ArchVis copy at 512 px, UV Direct converts 20 of 46 objects. One has invalid UVs and 25 produce completely black textures. They keep their materials and lights stay on. Mean error is 1.08 out of 255. Median GPU time changes from 2.824 to 2.665 ms over 288 captures at 1080p per state, about 5.6% lower. A single offscreen view on an RTX 5070 Ti cannot predict in-game FPS.
