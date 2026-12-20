#pragma once

struct FConfiguration
{
    // Server
    static inline auto Playlist = L"/Game/Athena/Playlists/Playlist_DefaultSquad.Playlist_DefaultSquad";
    static inline auto Port = 7777;
    static inline auto MaxTickRate = 180;
    static inline auto bEnableIris = true;
    static inline auto bJoinInProgress = false;
    static inline auto bAutoRestart = false;
    static inline auto bForceRespawns = false; // build the client with this too
    static inline auto bKeepInventory = false;
    static inline auto bEnableCheats = true;
    static inline auto bConsoleLogs = false; // show the log in the server window
    static inline constexpr auto bGUI = false; // false = plain console instead of the ImGui window
    static inline constexpr auto bCustomCrashReporter = true;
    static inline constexpr auto bUseStdoutLog = false;
    static inline auto bLogClientRequests = false;
    static inline constexpr auto WebhookURL = ""; // optional, receives the server status

    // Game mode
    static inline auto bAskMode = true; // ask for arena (1) or tournament (2) at startup
    static inline int AskModeTime = 60; // seconds before bTournament is used
    static inline bool bTournament = false;
    static inline auto bJoinWithF5 = true;
    static inline constexpr auto JoinAddress = L"127.0.0.1";

    // Arena and tournament points
    static inline auto bArenaPoints = true;
    static inline auto bArenaHud = true;
    static inline int ArenaElimination = 20;
    static inline int ArenaPlaces[4] = { 50, 25, 10, 5 }; // players left
    static inline int ArenaPlacePoints[4] = { 30, 60, 30, 30 };
    static inline int ArenaVictory = 60;

    // Match
    static inline auto bLateGame = false;
    static inline auto LateGameZone = 3; // starting zone
    static inline auto bLateGameLongZone = false;
    static inline auto SiphonAmount = 50; // 0 = off
    static inline auto bRevealMap = true;
    static inline auto bFixIsland = true;
    static inline auto bVictorySlowMotion = true;
    static inline float VictorySlowMotionTime = 3.f; // seconds
    static inline float VictorySlowMotionSpeed = 0.1f;
    static inline auto bSpectateAfterDeath = true;
    static inline float SpectateDelay = 4.f; // seconds
    static inline float SpectateSwitchDelay = 2.f;
    static inline auto bEndOfMatchScreen = true;
    static inline auto bOverlay = true; // messages to the client DLL

    // Materials
    static inline auto bInfiniteMats = false;
    static inline int MaxMaterials = 999; // per material
    static inline float HarvestMultiplier = 2.5f;
    static inline int BotKillMaterials = 100; // dropped by an eliminated bot, per material
    static inline auto bWarmupWeakSpots = true;

    // Loot
    static inline auto LootRarityBoost = 3.f; // 1 = normal
    static inline int CashRegisterGold = 100; // 0 = default
    static inline int ChestGold = 50; // 0 = default
    static inline auto bReplaceWitchBroom = true; // witch brooms become ODM gear
    static inline float LootKatanaChance = 6.f; // % of weapons
    static inline float LootThunderShotgunChance = 35.f; // % of shotguns
    static inline auto bInfiniteAmmo = false;
    static inline int AmmoBoxSniperChance = 45; // %
    static inline int AmmoBoxSniperMin = 4;
    static inline int AmmoBoxSniperMax = 10;
    static inline int AmmoBoxArrowChance = 40; // %
    static inline int AmmoBoxArrowMin = 5;
    static inline int AmmoBoxArrowMax = 12;

    // Weapons
    static inline auto bRechargeWeapons = true;
    static inline float KatanaDashRecharge = 6.f; // seconds per dash, 0 = default
    static inline auto bServerSideGunDamage = false; // not needed on 24.20
    static inline auto bFixThunderSpears = true;
    static inline float ThunderSpearLaunchDelay = 0.3f;
    static inline float ThunderSpearYankDelay = 0.6f;
    static inline float ThunderSpearMaxFuse = 8.f;
    static inline auto bThunderSpearDamageFallback = true;
    static inline float ThunderSpearRadius = 500.f;
    static inline float ThunderSpearDamage = 90.f;
    static inline float ThunderSpearBuildingDamage = 400.f;

    // Reality Augments
    static inline auto bAugments = true;
    static inline auto AugmentChoices = 2;
    static inline int AugmentAmmo = 100;
    static inline auto bConsoleAugments = false; // pick with "cheat augment 1/2/reroll"
    static inline auto AugmentRounds = 4;
    static inline auto AugmentChoiceTime = 30.f; // seconds
    static inline auto AugmentRerolls = 1;

    // Upgrade benches and vending machines
    static inline auto bUpgradeBenches = true;
    static inline int UpgradeBenchGoldCost[4] = { 200, 300, 400, 500 }; // from common, uncommon, rare, epic
    static inline auto bVendingMachines = true;
    static inline int VendingPrices[5] = { 40, 75, 150, 250, 400 }; // common to legendary
    static inline int VendingHealPrices[5] = { 40, 80, 120, 200, 300 };
    static inline int VendingExoticPrice = 500;
    static inline int VendingOffers = 4; // 5 at most
    static inline int VendingStock = 4;
    static inline auto bStationIcons = true;

    // Bounty boards
    static inline auto bBountyBoards = true;
    static inline int BountyReward = 150;
    static inline int BountyPoachedReward = 50; // the target died some other way
    static inline float BountyTime = 300.f; // seconds
    static inline double BountyMinDistance = 5000.0;
    static inline int BountyChoices = 5;
    static inline float BountyMarkerInterval = 1.f;
    static inline int BountyMarkerType = 2; // 1 = location, 2 = enemy
    static inline auto bBountyQuestCard = true;

    // Boss
    static inline auto bBosses = true;
    static inline auto bBossNativePawns = true; // false = bots dressed as the boss
    static inline int BossCount = 1; // 1 to 3 vaults
    static inline int BossGuards = 2;
    static inline int BossSpawnPhase = 2;
    static inline float BossHealth = 200.f;
    static inline float BossShield = 200.f;
    static inline float BossGuardHealth = 100.f;
    static inline float BossGuardShield = 150.f;
    static inline float BossSight = 5000.f;
    static inline float BossLeash = 4500.f;
    static inline float BossSpawnMinDistance = 2000.f;

    // Bot lobby
    static inline auto bBotLobby = true;
    static inline auto BotCount = 95;
    static inline auto bBotsFillLobby = false; // true = BotCount includes the players
    static inline auto bHumansSameTeam = true;
    static inline auto bBotsWaitForHuman = true;
    static inline auto BotsPerTick = 4;
    static inline auto BotSpawnerData = L""; // empty = BP_AISpawnerData_Phoebe
    static inline auto bShowRealNames = true;
    static inline auto bBotSkins = true;
    static inline auto bBotLobbyActivities = true;
    static inline auto BotLobbyPickaxe = 30; // weights
    static inline auto BotLobbySprint = 24;
    static inline auto BotLobbyRun = 16;
    static inline auto BotLobbyDance = 25;
    static inline auto BotLobbyIdle = 5;
    static inline auto bBotsSyncPlayersLeft = true;
    static inline auto bBotStormDamage = true;

    // Bot skill (weights)
    static inline auto BotSkillStrong = 60;
    static inline auto BotSkillGood = 30;
    static inline auto BotSkillBeginner = 10;
    static inline auto BotAccuracy = 0.f; // 0 to 1
    static inline auto BotMaxAimError = 18.f; // degrees
    static inline float BotMistakeScale = 1.f; // 0 = none

    // Bot play styles (weights)
    static inline int BotStyleAggressive = 20;
    static inline int BotStyleBuilder = 20;
    static inline int BotStyleDefensive = 15;
    static inline int BotStyleTactical = 15;
    static inline int BotStyleCompetitive = 20;
    static inline int BotStyleUnpredictable = 10;
    static inline float BotTraitJitter = 0.2f;

    // Bot landing
    static inline auto bBotsJumpFromBus = true;
    static inline auto bBotsFastDrop = true;
    static inline auto BotMaxJumpDelay = 12.0; // seconds after the doors open
    static inline double BotDiveSpeed = 3000.0; // cm/s
    static inline auto BotMaxGlideDistance = 90000.f;
    static inline auto BotScatterRadius = 0.f; // 0 = 75% of the first zone
    static inline auto bBotsLandArmed = false;
    static inline auto bBotsNoVaultLoot = true; // no mythics, exotics or vault chests

    // Bot awareness
    static inline auto BotPlayerAttraction = 0.35f; // 0 to 1
    static inline auto BotHuntRange = 20000.f;
    static inline auto BotMaxHuntersPerPlayer = 8;
    static inline float BotHearShots = 6000.f;
    static inline float BotHearBuilds = 2500.f;
    static inline auto bBotTactics = true;
    static inline auto bBotAdaptToPlayer = true;

    // Bot movement
    static inline auto bBotSmartMovement = true;
    static inline auto bBotsDodge = true;
    static inline auto bBotsBridgeWater = true;
    static inline auto bBotTacticalSprint = true;
    static inline float BotTacticalSprintSpeed = 1.3f; // x sprint speed
    static inline float BotTacticalSprintTime = 6.f; // seconds
    static inline float BotStaminaRegenDelay = 5.5f;
    static inline float BotStaminaRegenTime = 4.f;
    static inline auto bBotsUseOdm = true;
    static inline int BotOdmChance = 12; // %
    static inline int BotOdmMax = 8;
    static inline auto bBotsPickUpOdm = false;
    static inline float BotOdmRange = 5500.f;
    static inline float BotOdmSpeed = 2400.f;
    static inline float BotOdmDelayMin = 15.f;
    static inline float BotOdmDelayMax = 35.f;

    // Bot combat
    static inline auto bBotWeaponSwitch = true;
    static inline auto bBotsHeal = true;
    static inline auto bBotTaunts = true;
    static inline int BotTauntChancePlayer = 60; // %
    static inline int BotTauntChanceBot = 20;
    static inline float BotTauntTimeMin = 2.5f;
    static inline float BotTauntTimeMax = 5.f;

    // Bot building
    static inline auto bBotsBuild = true;
    static inline auto bBotsEdit = true;
    static inline auto bBotEditsRebuild = true;
    static inline auto BotMaxBuilds = 1500;
    static inline auto BotAggroWallDelay = 1.0;
    static inline auto bBotsBuildFights = true;
    static inline float BotBuildFightRate = 1.f;
    static inline int BotMaxClimb = 4; // levels
    static inline int BotWallDefendChance = 80; // %
    static inline float BotFastRepairMin = 0.05f;
    static inline float BotFastRepairMax = 0.16f;
    static inline float BotSlowRepairMin = 0.7f;
    static inline float BotSlowRepairMax = 1.5f;
    static inline int BotBoxLossesMin = 1;
    static inline int BotBoxLossesMax = 3;
    static inline float BotBoxCalmMin = 5.f;
    static inline float BotBoxCalmMax = 6.f;
    static inline auto bBotsRaidBoxes = true;
    static inline float BotRaidPatienceMin = 2.f;
    static inline float BotRaidPatienceMax = 3.f;
    static inline float BotRaidHealth = 90.f;
    static inline int BotMaxRaiders = 2;
    static inline float BotRaidRange = 3000.f;
};
