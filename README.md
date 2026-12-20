# Asterx 24.20

[English](README.en.md)

Gameserver Fortnite **24.20** (CL-25156858, UE 5.1) avec 95 bots qui lootent, construisent, éditent et se battent, le boss de la saison, et un choix entre arène et tournoi au lancement. Le dépôt contient la DLL du serveur et celle du client.

## Fonctionnalités

### Bots

- 95 bots par partie, chacun avec son skin et son nom.
- Trois niveaux (débutant, bon, fort) et six styles de jeu : agressif, constructeur, défensif, tactique, compétitif, imprévisible.
- Saut du bus, atterrissage près des coffres, loot, changement d'arme selon la distance, soins.
- Constructions alignées sur celles des joueurs : boîtes, edits, montées en 90, reprises de hauteur, ramp rush, prises de murs.
- Ils ne réagissent qu'à ce qu'ils voient ou entendent, et font des erreurs.
- Sprint tactique avec endurance, esquives, ponts au-dessus de l'eau, grappins ODM.
- Activités sur l'île de départ et emotes après une élimination.

### Boss

- **Highcard** et deux gardes protègent un coffre-fort à partir de la deuxième zone.
- Il lâche son fusil mythique et la carte qui ouvre le coffre.

### Arène et tournoi

- La console du serveur demande le mode au démarrage : **1** pour l'arène, **2** pour le tournoi.
- Compteur de points du jeu affiché à l'écran, avec un total séparé pour chaque mode.

### Partie

- Interface du jeu pour les établis, les distributeurs et les panneaux de primes, avec leurs icônes sur la carte.
- Mode spectateur après une élimination, ralenti de victoire, écran de fin.
- Augments du chapitre 4.
- Or des coffres et des caisses, matériaux lâchés par les bots éliminés, rareté du butin réglable.
- F5 dans le menu principal pour rejoindre le serveur.

### Corrections du jeu

- **Lame cinétique** : les ruées se rechargent et leur compteur est juste quand on la ressort.
- **Île en l'air** : elle garde ses bâtiments quand elle arrive en milieu de partie.
- **Carte** : entièrement découverte, avec tous les noms.
- **Lances Foudroyantes** : la roquette part, explose et fait des dégâts.
- **Arcs et snipers** : leurs munitions sont dans les boîtes de munitions.
- **Éliminations** : elles s'affichent dans le fil et comptent pour toute l'équipe.
- **Points faibles** : présents à la pioche sur l'île de départ.
- **Stations-service** : leur explosion ne fait plus planter le serveur.
- **Console** : cliquer dans la fenêtre ne fige plus le serveur.

La liste complète est dans le [CHANGELOG](CHANGELOG.md).

## Installation

Télécharge les deux DLL dans les **Releases** du dépôt, ou [compile-les](#compiler). Il faut aussi une copie de Fortnite 24.20 et un launcher qui accepte des DLL personnalisées, comme Reboot Launcher.

| DLL | Emplacement dans le launcher |
|---|---|
| `Asterx.dll` | Game server |
| `AsterxClient-24.20.dll` | Unreal Engine console |

1. Ferme tout autre gameserver : Asterx utilise le port **7777**.
2. Lance le serveur et choisis **1** (arène) ou **2** (tournoi) dans sa console. Sans réponse au bout de 60 secondes, c'est l'arène.
3. Attends « Press F5 to join a game ».
4. Dans le menu principal du jeu, appuie sur **F5**.

Les bots apparaissent quand un joueur rejoint l'île de départ. Les deux DLL s'arrêtent sur toute autre version que la 24.20.

La DLL client ajoute le « reset on release » sur la touche F3. N'active pas en même temps l'option « Edit on Release » du launcher.

## Réglages

Tous les réglages sont dans [`Configuration.h`](Asterx/Asterx/Public/Configuration.h) et expliqués dans [docs/configuration.md](docs/configuration.md). Recompile les deux DLL après un changement.

| Réglage | Valeur | Effet |
|---|---:|---|
| `BotCount` | `95` | Nombre de bots |
| `BotSkillStrong` / `Good` / `Beginner` | `60` / `30` / `10` | Part de chaque niveau |
| `bBotsBuild` | `true` | Constructions des bots |
| `bBosses` | `true` | Highcard et ses gardes |
| `bAskMode` | `true` | Question arène ou tournoi au démarrage |
| `bLateGame` | `false` | Démarre en fin de partie |
| `Port` | `7777` | Port du serveur |

## Compiler

Il faut Visual Studio 2022 avec « Développement Desktop en C++ » (v143) et un SDK Windows 10 ou 11.

Ouvre `Asterx.sln` en **Release | x64**, ou lance `Build.ps1`. Les DLL sortent dans `x64/Release`.

Les noms des bots sont compilés dans la DLL. Pour les changer, mets un nom par ligne dans un fichier texte UTF-8, puis lance cette commande avant de recompiler :

```powershell
powershell -ExecutionPolicy Bypass -File tools\ImportBotNames.ps1 BotNames.txt
```

## Organisation

| Dossier | Contenu |
|---|---|
| `Asterx/Asterx` | Bots, boss, arène, stations, réglages |
| `Asterx/FortniteGame`, `Asterx/Engine` | Fonctions du jeu et du moteur |
| `AsterxClient` | DLL client |
| `SDK` | Types, recherche d'adresses, version visée |
| `tests` | Vérifications sans lancer le jeu |
| `tools` | Import des noms de bots |

## Journaux

Ils sont écrits à côté des DLL.

| Fichier | Contenu |
|---|---|
| `Asterx-24.20-Bots.log` | Partie en cours. La précédente est dans `Asterx-24.20-Bots-previous.log` |
| `Asterx-24.20-Crash.log` | Détails d'un plantage du serveur |
| `AsterxClient-24.20.log` | DLL client |

## Limites

- Seule la version 24.20 est prise en charge.
- Les points d'arène et de tournoi sont comptés sur ce PC. Ce ne sont pas ceux d'Epic, et l'icône de division peut rester vide.
- Les deux modes se jouent en `Playlist_DefaultSquad` : le choix change l'interface et le total de points, pas les règles.

## Crédits

Asterx est une version modifiée, portée en 24.20, de la source Silicon 26.30, elle-même basée sur [Erbium](https://github.com/plooshi/Erbium) de plooshi.

- **Asteria 12.61** et **Pongoo 17.30** : méthode d'apparition des bots
- **Boron** : gestion des tirs
- [Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook), [Memcury](https://github.com/kem0x/Memcury), [libcurl](https://curl.se/libcurl/)

## Licence

[GPL-3.0](LICENSE). Si tu distribues les DLL, tu dois aussi fournir leur code source.

Projet non officiel, sans lien avec Epic Games. Fortnite est une marque d'Epic Games.
