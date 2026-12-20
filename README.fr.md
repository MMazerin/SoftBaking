# Soft Baking

Français · [English](README.md) | Unreal Engine 5 · Éditeur · **0.3.0 alpha**

Transformez les surfaces statiques opaques en matériaux Unlit dans une nouvelle carte. Les objets restent séparés et conservent leurs transformations, leur hiérarchie et leurs collisions. Chaque acteur converti reçoit une texture HDR et un matériau qui remplace localement ses matériaux d’origine. Les assets générés fonctionnent sans module Soft Baking à l’exécution.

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
4. Choisissez **Backup + Bake** en **256**, **512** ou **1024** pixels par objet. La résolution est fixe pour toute la conversion. Confirmez la destination.
5. L’éditeur ouvre la copie. Si un candidat a été écarté ou qu’un composant possède encore un matériau éclairé ou inconnu, les lumières restent actives. Le journal de sortie liste les composants concernés. Sinon, vous pouvez masquer les composants racines de lumière des acteurs natifs dans la copie ou les conserver en mode hybride. Gardez les lumières pour les acteurs créés à l’exécution, les effets ou le brouillard qui échappent au contrôle des matériaux. L’environnement, l’éclairage global et le post-traitement restent inchangés.
6. Retrouvez le résultat dans `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Consultez le journal de sortie pour les objets écartés. Un arrêt ou une erreur peut laisser des assets partiels dans le dossier généré.

## Sauvegarde et restauration

Avant d’enregistrer la copie, le plugin duplique la carte sur disque et les fichiers associés reconnus, dont le paquet conventionnel `_BuiltData`, dans `Saved/SoftBaking/Backups/<UTC>_<id>/`. Il contrôle les tailles et les empreintes MD5 puis écrit `verified.txt` en dernier. En cas d’échec, la conversion s’arrête. Une carte nouvelle ou modifiée doit d’abord être enregistrée.

Pour revenir en arrière, rouvrez la carte source. En cas de perte, fermez l’éditeur, conservez séparément les fichiers actuels et vérifiez le manifeste. Restaurez le lot à son chemin initial dans une **copie de travail** du projet. Ouvrez la carte et vérifiez ses références. La sauvegarde reste sur le disque du projet. Elle exclut les assets référencés, la configuration, les plugins et les changements non enregistrés. Conservez une sauvegarde indépendante du projet.

## Méthode et limites

Le plugin parcourt les triangles du LOD0 dans le canal UV de lightmap existant. Six captures temporaires fournissent la couleur HDR et la profondeur. Si au moins 0,1 % des pixels UV valides manquent, huit vues obliques du décor complet tentent de les récupérer avec leurs ombres. Une dernière passe isole le mesh pour combler les trous restants. Elle peut perdre les ombres d’autres objets. Chaque passe préserve les pixels déjà obtenus. Le journal distingue la scène, l’isolation et la dilatation. Les pixels obliques sont inclus dans le total de la scène.

En mode hybride, utilisez le tag `SoftBakeSkip` sur les grandes surfaces qui doivent recevoir des ombres dynamiques, par exemple une pelouse sous des arbres. Ces surfaces conservent leurs matériaux et le plugin garde les lumières actives. Les caméras du niveau et le Sequencer n’interviennent pas dans le bake.

Le plugin teste le centre et les huit coins de la boîte englobante contre les autres meshes candidats plus grands en utilisant les angles solides signés. Cette estimation suppose des volumes fermés avec normales orientées vers l’extérieur. Le plugin écarte les objets sans couverture initiale, les UV hors limites, les chevauchements détectés, les objets avec plus de 5 % de pixels manquants après récupération ou des trous après huit passes de dilatation. UE 5.0 à 5.3 utilisent une profondeur 16 bits et écartent les objets dont la sphère englobante dépasse 200 m de rayon.

La méthode peut figer des reflets, perdre de la lumière indirecte et créer des coutures ou des débordements de couleur. Contrôlez les objets concaves, les parois fines, les autres LOD, les géométries de secours Nanite et l’exposition. Un objet déplacé conserve son ancien éclairage. Cette version ne génère pas d’UV, ne fusionne aucun mesh, ne désactive pas Lumen globalement et ne reproduit pas tout le rendu Lumen. Les textures et matériaux individuels peuvent augmenter la mémoire et le coût des appels de rendu. Mesurez le temps GPU et la mémoire sur votre scène avant exploitation.

## Versions testées

Compilation Win64 Development Editor et test des deux cubes réussis sous UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. Pour les versions 5.3 à 5.6, les plugins tiers en conflit ont été exclus de l’environnement de compilation. Sous 5.1, le test a réussi puis l’hôte sans interface a dû être fermé séparément. Les performances en production restent à mesurer.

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
