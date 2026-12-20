# Asterx 24.20

[Français](README.md)

Fortnite **24.20** gameserver (CL-25156858, UE 5.1) with 95 bots that loot, build, edit and fight, the season's boss, and a choice between arena and tournament at startup. This repository contains the server DLL and the client DLL.

## Features

### Bots

- 95 bots per match, each with its own skin and name.
- Three skill levels (beginner, good, strong) and six play styles: aggressive, builder, defensive, tactical, competitive, unpredictable.
- They jump from the bus, land near chests, loot, pick a weapon for the distance and heal.
- Builds aligned with the players': boxes, edits, 90s, high ground retakes, ramp rushes, wall takes.
- They only react to what they see or hear, and they make mistakes.
- Tactical sprint with stamina, dodging, bridges over water, ODM gear.
- Activities on the warmup island and emotes after an elimination.

### Boss

- **Highcard** and two guards protect a vault from the second zone on.
- He drops his mythic rifle and the keycard that opens the vault.

### Arena and tournament

- The server console asks for the mode at startup: **1** for arena, **2** for tournament.
- The game's own points counter is on the HUD, with a separate total for each mode.

### Match

- The game's own interface for upgrade benches, vending machines and bounty boards, with their icons on the map.
- Spectating after an elimination, victory slow motion, end of match screen.
- Chapter 4 Reality Augments.
- Gold in chests and cash registers, materials dropped by eliminated bots, adjustable loot rarity.
- F5 in the main menu joins the server.

### Game fixes

- **Kinetic Blade**: dashes recharge, and their count is right when the blade is taken out again.
- **Sky island**: it keeps its buildings when it arrives mid-match.
- **Map**: fully discovered, with every name.
- **Thunder Spears**: the rocket launches, explodes and deals damage.
- **Bows and snipers**: their ammo is in ammo boxes.
- **Eliminations**: shown in the kill feed and counted for the whole team.
- **Weak spots**: shown when harvesting on the warmup island.
- **Gas stations**: their explosion no longer crashes the server.
- **Console**: clicking in the window no longer freezes the server.

The full list is in the [CHANGELOG](CHANGELOG.md) (French).

## Installation

Download both DLLs from the repository's **Releases**, or [build them](#building). You also need a copy of Fortnite 24.20 and a launcher that accepts custom DLLs, such as Reboot Launcher.

| DLL | Where it goes in the launcher |
|---|---|
| `Asterx.dll` | Game server |
| `AsterxClient-24.20.dll` | Unreal Engine console |

1. Close any other gameserver: Asterx uses port **7777**.
2. Start the server and press **1** (arena) or **2** (tournament) in its console. Without an answer after 60 seconds, it picks arena.
3. Wait for "Press F5 to join a game".
4. In the game's main menu, press **F5**.

Bots spawn when a player joins the warmup island. Both DLLs stop on any version other than 24.20.

The client DLL adds reset on release on the F3 key. Don't turn on the launcher's "Edit on Release" option at the same time.

## Settings

Every setting is in [`Configuration.h`](Asterx/Asterx/Public/Configuration.h), and described in [docs/configuration.md](docs/configuration.md) (French). Rebuild both DLLs after a change.

| Setting | Value | Effect |
|---|---:|---|
| `BotCount` | `95` | Number of bots |
| `BotSkillStrong` / `Good` / `Beginner` | `60` / `30` / `10` | Share of each skill level |
| `bBotsBuild` | `true` | Bots build |
| `bBosses` | `true` | Highcard and his guards |
| `bAskMode` | `true` | Asks for arena or tournament at startup |
| `bLateGame` | `false` | Starts late in the match |
| `Port` | `7777` | Server port |

## Building

You need Visual Studio 2022 with "Desktop development with C++" (v143) and a Windows 10 or 11 SDK.

Open `Asterx.sln` in **Release | x64**, or run `Build.ps1`. The DLLs are written to `x64/Release`.

Bot names are compiled into the DLL. To change them, put one name per line in a UTF-8 text file, then run this before rebuilding:

```powershell
powershell -ExecutionPolicy Bypass -File tools\ImportBotNames.ps1 BotNames.txt
```

## Layout

| Folder | Content |
|---|---|
| `Asterx/Asterx` | Bots, boss, arena, stations, settings |
| `Asterx/FortniteGame`, `Asterx/Engine` | Game and engine functions |
| `AsterxClient` | Client DLL |
| `SDK` | Types, address search, target version |
| `tests` | Checks that run without the game |
| `tools` | Bot name import |

## Logs

They are written next to the DLLs.

| File | Content |
|---|---|
| `Asterx-24.20-Bots.log` | Current match. The previous one is in `Asterx-24.20-Bots-previous.log` |
| `Asterx-24.20-Crash.log` | Details of a server crash |
| `AsterxClient-24.20.log` | Client DLL |

## Limits

- Only 24.20 is supported.
- Arena and tournament points are counted on this PC. They aren't Epic's, and the division icon may stay empty.
- Both modes run on `Playlist_DefaultSquad`: the choice changes the interface and the points total, not the rules.

## Credits

Asterx is a modified version, ported to 24.20, of the Silicon 26.30 source, itself based on [Erbium](https://github.com/plooshi/Erbium) by plooshi.

- **Asteria 12.61** and **Pongoo 17.30**: how bots are spawned
- **Boron**: hit handling
- [Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook), [Memcury](https://github.com/kem0x/Memcury), [libcurl](https://curl.se/libcurl/)

## License

[GPL-3.0](LICENSE). If you distribute the DLLs, you must provide their source code too.

Unofficial project, not affiliated with Epic Games. Fortnite is a trademark of Epic Games.
