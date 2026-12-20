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
