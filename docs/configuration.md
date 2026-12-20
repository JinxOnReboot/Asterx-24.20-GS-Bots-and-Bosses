# Réglages

Dans [`Asterx/Asterx/Public/Configuration.h`](../Asterx/Asterx/Public/Configuration.h). Recompile les **deux** DLL après un changement.

Les distances sont en centimètres (100 = 1 m).

## Serveur et mode de jeu

| Réglage | Valeur | Effet |
|---|---:|---|
| `Playlist` | `Playlist_DefaultSquad` | Mode de jeu |
| `Port` | `7777` | Port du serveur |
| `bConsoleLogs` | `false` | La fenêtre du serveur affiche aussi son journal |
| `bAskMode`, `AskModeTime` | `true`, `60` | La console du serveur demande 1 (arène) ou 2 (tournoi) au démarrage, et combien de secondes elle attend |
| `bTournament` | `false` | Le mode pris sans réponse (`false` = arène) |
| `bJoinWithF5`, `JoinAddress` | `true`, `127.0.0.1` | F5 dans le menu principal rejoint le serveur, comme `open 127.0.0.1` dans la console |
| `bOverlay` | `true` | Messages du serveur à la DLL client : portrait de la prime, points d'arène, charges de la lame. Rien n'est dessiné à l'écran |

## Arène et tournoi

| Réglage | Valeur | Effet |
|---|---:|---|
| `bArenaPoints`, `ArenaElimination`, `ArenaPlaces`, `ArenaPlacePoints`, `ArenaVictory` | `true`, `20`, `50/25/10/5`, `30/60/30/30`, `60` | Points d'arène |
| `bArenaHud` | `true` | Ajoute le compteur de points du jeu (arène ou tournoi) au HUD du mode normal (DLL client) |

## Partie

| Réglage | Valeur | Effet |
|---|---:|---|
| `bLateGame` | `false` | Démarre directement en fin de partie |
| `SiphonAmount` | `50` | Soin par élimination (0 pour désactiver) |
| `bRevealMap` | `true` | Toute la carte est découverte dès le début, avec tous les noms |
| `bFixIsland` | `true` | L'île qui arrive en milieu de partie garde ses bâtiments |
| `bVictorySlowMotion` | `true` | Ralenti sur la dernière élimination, pour tout le monde en même temps |
| `VictorySlowMotionTime` | `3` | Durée du ralenti en secondes, retour à la vitesse normale compris |
| `VictorySlowMotionSpeed` | `0.1` | Vitesse la plus basse (la courbe du jeu s'arrête presque) |
| `bSpectateAfterDeath` | `true` | Un joueur éliminé regarde la suite de la partie, bots compris |
| `SpectateDelay`, `SpectateSwitchDelay` | `4`, `2` | Secondes avant la première vue, puis avant de quitter un joueur qui vient de mourir |
| `bEndOfMatchScreen` | `true` | Ouvre l'écran de fin et l'interface spectateur du jeu pour un joueur éliminé |

## Matériaux

| Réglage | Valeur | Effet |
|---|---:|---|
| `bInfiniteMats` | `false` | Matériaux infinis |
| `MaxMaterials` | `999` | Maximum de bois, de pierre et de métal par joueur (chacun) |
| `HarvestMultiplier` | `2.5` | Multiplicateur de récolte. La demi-unité d'un coup est gardée pour le coup suivant |
| `BotKillMaterials` | `100` | Bois, pierre et métal (chacun) lâchés au sol par un bot éliminé, avec le reste de son stuff |
| `bWarmupWeakSpots` | `true` | Points faibles à la pioche sur l'île de départ |

## Butin et armes

| Réglage | Valeur | Effet |
|---|---:|---|
| `LootRarityBoost` | `3` | Chaque rareté jusqu'à légendaire est 3 fois plus fréquente dans le butin. Les mythiques et exotiques gardent la fréquence du jeu |
| `CashRegisterGold` | `100` | Or d'une caisse enregistreuse ou d'un coffre à billets (0 = la quantité du jeu) |
| `ChestGold` | `50` | Or dans un coffre (0 = la quantité du jeu) |
| `LootKatanaChance` | `6` | % des armes des coffres et du sol remplacées par une lame cinétique |
| `LootThunderShotgunChance` | `35` | % des fusils à pompe remplacés par un pompe grondeur de la même rareté |
| `AmmoBoxSniperChance`, `AmmoBoxSniperMin/Max` | `45`, `4-10` | % de boîtes de munitions avec des munitions de sniper en plus, et combien |
| `AmmoBoxArrowChance`, `AmmoBoxArrowMin/Max` | `40`, `5-12` | Pareil pour les flèches |
| `bRechargeWeapons`, `KatanaDashRecharge` | `true`, `6` | Les ruées de la lame reviennent une par une, toutes les 6 s (0 = les 10 s du jeu) |
| `bFixThunderSpears` | `true` | Le serveur crée et arme la roquette des Lances Foudroyantes quand l'animation du jeu ne le fait pas |
| `ThunderSpearMaxFuse` | `8` | Secondes après lesquelles une roquette qui n'a pas explosé est déclenchée |
| `bThunderSpearDamageFallback` | `true` | Applique les dégâts de zone quand l'explosion du jeu n'a touché personne à portée (`ThunderSpearRadius`, `ThunderSpearDamage`, `ThunderSpearBuildingDamage`) |
| `bAugments` | `true` | Augments du chapitre 4 |
| `AugmentAmmo` | `100` | Munitions données avec les armes d'un augment : sniper pour Go for Broke, flèches pour Mechanical Archer et Bow Specialist |

## Établis, distributeurs et primes

| Réglage | Valeur | Effet |
|---|---:|---|
| `bUpgradeBenches`, `UpgradeBenchGoldCost` | `true`, `200/300/400/500` | Établis : prix en or pour améliorer une arme commune, atypique, rare, épique |
| `bVendingMachines`, `VendingPrices`, `VendingHealPrices`, `VendingExoticPrice` | `true`, `40/75/150/250/400`, `40/80/120/200/300`, `500` | Distributeurs payés en or : prix des armes et des soins par rareté |
| `VendingOffers`, `VendingStock` | `4`, `4` | Nombre d'offres par distributeur, et combien de fois chacune peut être achetée |
| `bStationIcons` | `true` | Icônes des établis, distributeurs et panneaux de primes sur la carte |
| `bBountyBoards` | `true` | Les panneaux de primes donnent une cible suivie sur la carte |
| `BountyReward`, `BountyPoachedReward` | `150`, `50` | Or si ton équipe élimine la cible, ou si elle meurt autrement |
| `BountyTime` | `300` | Secondes pour réussir la prime |
| `BountyMinDistance`, `BountyChoices` | `5000`, `5` | Distance minimale de la cible (50 m), tirée au hasard parmi les 5 ennemis les plus proches au-delà |
| `BountyMarkerInterval` | `1` | Secondes entre deux déplacements du marqueur |
| `BountyMarkerType` | `2` | Apparence du marqueur : 1 = position, 2 = ennemi |
| `bBountyQuestCard` | `true` | Demande aussi au jeu d'afficher sa propre carte de prime |

## Boss

| Réglage | Valeur | Effet |
|---|---:|---|
| `bBosses` | `true` | Le boss de la 24.20, voir plus bas |
| `bBossNativePawns` | `true` | Le vrai Highcard du jeu. `false` : des bots déguisés prennent sa place |
| `BossCount`, `BossGuards`, `BossSpawnPhase` | `1`, `2`, `2` | Nombre de coffres gardés (1 à 3), gardes par boss, zone à partir de laquelle il arrive |
| `BossHealth`, `BossShield`, `BossGuardHealth`, `BossGuardShield` | `200`, `200`, `100`, `150` | Vie et bouclier |
| `BossSight`, `BossLeash` | `5000`, `4500` | Distance de vue (50 m), et distance à laquelle il suit quelqu'un loin de son coffre (45 m) |

## Bots : lobby

| Réglage | Valeur | Effet |
|---|---:|---|
| `BotCount` | `95` | Nombre de bots |
| `bBotsFillLobby` | `false` | `true` : `BotCount` devient le total bots + joueurs |
| `bHumansSameTeam` | `true` | Tous les vrais joueurs dans la même équipe |
| `bBotsWaitForHuman` | `true` | Attend un vrai joueur avant de faire apparaître les bots |
| `BotsPerTick` | `4` | Bots créés par tick |
| `bShowRealNames` | `true` | Vrais noms des bots au lieu de « Anonyme[XXX] » |
| `bBotSkins` | `true` | Un skin au hasard pour chaque bot |
| `bBotLobbyActivities` | `true` | Les bots piochent, courent et dansent sur l'île de départ |
| `BotLobbyPickaxe`, `BotLobbySprint`, `BotLobbyRun`, `BotLobbyDance`, `BotLobbyIdle` | `30`, `24`, `16`, `25`, `5` | Fréquence de chaque activité du lobby |
| `bBotStormDamage` | `true` | La tempête blesse les bots |

## Bots : niveau et style

| Réglage | Valeur | Effet |
|---|---:|---|
| `BotSkillStrong`, `BotSkillGood`, `BotSkillBeginner` | `60`, `30`, `10` | Part de bots forts, bons et débutants (visée, réaction, soins, nombre d'armes) |
| `BotAccuracy` | `0` | Précision ajoutée à tous les bots, de 0 à 1 |
| `BotMaxAimError` | `18` | Erreur de visée en degrés quand la précision est à 0 |
| `BotMistakeScale` | `1` | Erreurs humaines : edits ratés, hésitations, tirs paniqués (0 = aucune, 2 = deux fois plus) |
| `BotStyleAggressive`, `BotStyleBuilder`, `BotStyleDefensive`, `BotStyleTactical`, `BotStyleCompetitive`, `BotStyleUnpredictable` | `20`, `20`, `15`, `15`, `20`, `10` | Part de chaque style de jeu. L'imprévisible change de style toutes les 15 à 40 s |
| `BotTraitJitter` | `0.2` | Écart aléatoire propre à chaque bot sur ses traits (agressivité, construction, prudence, tactique, mécanique, erreurs) |

## Bots : atterrissage et loot

| Réglage | Valeur | Effet |
|---|---:|---|
| `bBotsJumpFromBus` | `true` | Les bots sautent du bus et planent jusqu'à leur point |
| `bBotsFastDrop` | `true` | Les bots sautent tôt du bus et plongent droit sur leur point d'atterrissage |
| `BotMaxJumpDelay` | `12` | Secondes après l'ouverture des portes avant que tous les bots aient sauté |
| `BotDiveSpeed` | `3000` | Vitesse de chute maximale des bots, en cm/s. Ils freinent avant d'ouvrir le planeur |
| `bBotsLandArmed` | `false` | `false` : les bots atterrissent sans arme ni soin, près d'un coffre, et lootent. `true` : ils ont déjà tout |
| `bBotsNoVaultLoot` | `true` | Les bots n'ont ni mythique, ni exotique, ni soin légendaire, et n'ouvrent pas les coffres de chambre forte |

## Bots : perception et tactique

| Réglage | Valeur | Effet |
|---|---:|---|
| `BotHuntRange` | `20000` | Distance à laquelle un bot armé chasse un joueur (200 m) |
| `BotHearShots`, `BotHearBuilds` | `6000`, `2500` | Distance à laquelle les bots entendent les tirs (60 m) et les constructions, edits et casses (25 m) |
| `bBotTactics` | `true` | Lecture du combat : encerclement, combat perdu d'avance, changement d'angle, attaque d'un ennemi qui se soigne ou recharge |
| `bBotAdaptToPlayer` | `true` | Les bots sont plus ou moins agressifs selon les éliminations et la précision du joueur dans la partie |

## Bots : déplacement

| Réglage | Valeur | Effet |
|---|---:|---|
| `bBotSmartMovement` | `true` | Les bots sautent les petits obstacles et contournent les murs |
| `bBotsDodge` | `true` | Un bot touché réagit toujours : esquive, saut, sprint, mur |
| `bBotsBridgeWater` | `true` | Les bots construisent au-dessus de l'eau au lieu de nager |
| `bBotTacticalSprint` | `true` | Les bots font le sprint tactique quand ils courent loin ou foncent sur quelqu'un |
| `BotTacticalSprintSpeed` | `1.3` | Vitesse du sprint tactique = sprint normal × ce nombre |
| `BotTacticalSprintTime` | `6` | Secondes de sprint tactique avec une endurance pleine |
| `BotStaminaRegenDelay`, `BotStaminaRegenTime` | `5.5`, `4` | Attente avant la recharge de l'endurance, puis durée de la recharge complète |
| `bBotsUseOdm` | `true` | Les bots utilisent les grappins ODM |
| `BotOdmChance`, `BotOdmMax` | `12`, `8` | % de bots qui atterrissent avec un grappin ODM, et combien en ont un au plus en même temps |
| `bBotsPickUpOdm` | `false` | Les bots ramassent aussi les grappins qu'ils trouvent |
| `BotOdmRange` / `BotOdmSpeed` | `5500` / `2400` | Portée des câbles et vitesse maximale |
| `BotOdmDelayMin` / `BotOdmDelayMax` | `15` / `35` | Secondes entre deux utilisations |

## Bots : combat

| Réglage | Valeur | Effet |
|---|---:|---|
| `bBotWeaponSwitch` | `true` | Les bots changent d'arme selon la distance (pompe de près, fusil d'assaut à mi-distance, sniper de loin) |
| `bBotsHeal` | `true` | Les bots se soignent (bandages, trousses, potions) quand ils sont blessés et à l'abri |
| `bBotTaunts` | `true` | Après une élimination, un bot fait parfois une emote moqueuse, seulement s'il n'est pas en danger |
| `BotTauntChancePlayer`, `BotTauntChanceBot` | `60`, `20` | % de chances après avoir éliminé un joueur, ou un autre bot |
| `BotTauntTimeMin`, `BotTauntTimeMax` | `2.5`, `5` | Durée de l'emote en secondes |

## Bots : constructions

| Réglage | Valeur | Effet |
|---|---:|---|
| `bBotsBuild` | `true` | Les bots construisent : mur quand ils repèrent ou se font tirer dessus, rampe, boîte pour se soigner, box fight. Les matériaux reviennent avec le temps |
| `bBotsEdit` | `true` | Les bots éditent leurs murs (un coin de 3 cases ou un carré de 4, jamais de porte ni de fenêtre) pour tirer, puis referment |
| `bBotEditsRebuild` | `true` | Une pièce éditée par un bot se reconstruit et ne regagne pas de vie |
| `BotMaxBuilds` | `1500` | Nombre maximum de constructions de bots sur la carte, les plus anciennes disparaissent au-delà |
| `bBotsBuildFights` | `true` | Montées en 90, reprises de hauteur, ramp rush, prises de murs, tours pour se soigner (demande `bBotsBuild`) |
| `BotBuildFightRate` | `1` | Fréquence de ces mouvements en combat (0 = jamais, 2 = deux fois plus) |
| `BotMaxClimb` | `4` | Nombre maximum d'étages par montée |
| `BotWallDefendChance` | `80` | % de fois où un bot fort reconstruit une pièce cassée avant le joueur (le joueur gagne environ 20 %) |
| `BotFastRepairMin/Max`, `BotSlowRepairMin/Max` | `0.05-0.16`, `0.7-1.5` | Temps de réaction (s) quand le bot gagne ou perd cette course |
| `BotBoxLossesMin`, `BotBoxLossesMax` | `1`, `3` | Pièces perdues avant que le bot abandonne sa box et change de plan |
| `BotBoxCalmMin`, `BotBoxCalmMax` | `5`, `6` | Secondes sans danger ni bruit avant de sortir d'une box |
| `bBotsRaidBoxes` | `true` | Un bot en bonne santé vient prendre ton mur à la pioche si tu restes boxé (`BotRaidPatienceMin/Max`, `BotRaidHealth`, `BotMaxRaiders`, `BotRaidRange`) |

## Commandes de test

Dans la console du jeu :

| Commande | Effet |
|---|---|
| `cheat augment bowspec` | Met cet augment dans tes prochains choix |
| `cheat odm` | Fait voler le bot le plus proche avec un grappin ODM |

## Boss de remplacement

Si le serveur s'arrête juste après l'apparition de Highcard, il crée `Asterx-24.20-Boss.txt` à côté de la DLL et des bots déguisés prennent sa place aux parties suivantes. Supprime ce fichier pour revenir au vrai boss.
