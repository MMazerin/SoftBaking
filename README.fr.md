# Soft Baking

Français · [English](README.md) | Unreal Engine 5 · Éditeur · **0.1.0 alpha**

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
5. L’éditeur ouvre la copie. Après la capture, choisissez **Non** pour conserver les lumières en mode hybride ou **Oui** pour masquer les composants racines de lumière des acteurs natifs dans la copie. Les objets exclus peuvent alors s’assombrir. Les lumières Blueprint, l’environnement, l’éclairage global et le post-traitement peuvent encore agir sur la scène.
6. Retrouvez le résultat dans `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Consultez le journal de sortie pour les objets écartés. Un arrêt ou une erreur peut laisser des assets partiels dans le dossier généré.

## Sauvegarde et restauration

Avant d’enregistrer la copie, le plugin duplique la carte sur disque et les fichiers associés reconnus, dont le paquet conventionnel `_BuiltData`, dans `Saved/SoftBaking/Backups/<UTC>_<id>/`. Il contrôle les tailles et les empreintes MD5 puis écrit `verified.txt` en dernier. En cas d’échec, la conversion s’arrête. Une carte nouvelle ou modifiée doit d’abord être enregistrée.

Pour revenir en arrière, rouvrez la carte source. En cas de perte, fermez l’éditeur, conservez séparément les fichiers actuels et vérifiez le manifeste. Restaurez le lot à son chemin initial dans une **copie de travail** du projet. Ouvrez la carte et vérifiez ses références. La sauvegarde reste sur le disque du projet. Elle exclut les assets référencés, la configuration, les plugins et les changements non enregistrés. Conservez une sauvegarde indépendante du projet.

## Méthode et limites

Six captures temporaires autour de chaque objet enregistrent la couleur HDR et la profondeur. Le plugin projette ces données dans le canal UV de lightmap existant du LOD0. Il écarte les UV hors limites, les chevauchements détectés, les objets avec plus de 5 % de pixels manquants ou des trous après huit passes de dilatation. Il ne consulte jamais les caméras du niveau ni le Sequencer. UE 5.0 à 5.3 utilisent une profondeur 16 bits et écartent les objets dont la sphère englobante dépasse 200 m de rayon.

La méthode peut figer des reflets, perdre de la lumière indirecte et créer des coutures ou des débordements de couleur. Contrôlez les objets concaves, les parois fines, les autres LOD, les géométries de secours Nanite et l’exposition. Un objet déplacé conserve son ancien éclairage. Cette version ne génère pas d’UV, ne fusionne aucun mesh, ne désactive pas Lumen globalement et ne reproduit pas tout le rendu Lumen. Les textures et matériaux individuels peuvent augmenter la mémoire et le coût des appels de rendu. Mesurez le temps GPU et la mémoire sur votre scène avant exploitation.

## Versions testées

Compilation Win64 Development Editor et test des deux cubes réussis sous UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. Pour les versions 5.3 à 5.6, les plugins tiers en conflit ont été exclus de l’environnement de compilation. Sous 5.1, le test a réussi puis l’hôte sans interface a dû être fermé séparément. La fidélité visuelle et les performances en production restent à mesurer.

## Vérification

Sur un **HostProject** temporaire isolé généré par UAT, activez le plugin et lancez l’éditeur avec un périphérique graphique et les arguments suivants. Le test crée des cartes temporaires et change la carte active.

```text
-unattended -RenderOffscreen -SoftBakingScratch -ExecCmds="Automation RunTests SoftBaking.IsolatedCube" -TestExit="Automation Test Queue Empty"
```

Vérifiez le succès du test, une valeur HDR positive et un décompte de 1/1. Le test couvre aussi le refus d’une carte modifiée, le refus d’écraser une sauvegarde, l’intégrité du fichier source, un cube exclu et la réouverture des deux cartes.
