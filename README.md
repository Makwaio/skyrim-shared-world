# Skyrim Together: Shared World

An unofficial fork of [Skyrim Together Reborn](https://github.com/tiltedphoques/TiltedEvolution) in which the **server keeps one world for everybody**, the way TES3MP does for Morrowind. You log in with a name and a password, your character comes from the server, and nobody passes save files around.

This is not made or supported by the Together Team. Please report problems with this version here, not to them.

## What is different

- **One world on the server.** Quests, killed enemies, looted chests, doors, levers, picked plants, dropped items, map markers and fast travel spots are stored on the server. Players who join later get the same world.
- **Accounts.** Type `!register <name> <password>` once in the chat, then `!login <name> <password>`. Looks, level, skills, perks, spells, items, favorites and position are saved on the server.
- **Same people in the same places.** The server remembers where NPCs are, their health and what they carry.
- **Quests stay in step.** The server compares quest stages and catches up whoever is behind.
- **Split up and meet again.** Two players can do different things in different places, and both find the same world when they meet.
- **More enemies outdoors**, optional and set on the server. They stay away from towns and never appear next to a player.
- **Giving items and gold.** Activate another player to trade, or type `!gold 100`.
- **Updates through the server.** A server can send players a newer version of the mod when they join. Only updates signed with the private key that belongs to the public key in `Code/client/Services/Generic/UpdateService.cpp` are accepted. If you make your own builds and want this, put your own public key there.
- **Mods through the server.** A server can also send its players the files of extra mods, signed the same way.
- **NPCs that talk**, optional. Type to an NPC, or hold V and say it, and it answers in character, remembers you and can follow, fight or refuse, the same on every screen. Needs the helper in `npc` running next to the server, with [Player2](https://player2.game) or a small AI on the graphics card behind it, and whisper.cpp for speech, and `uHelperPort=8350` under `[TalkingNpcs]` in `STServer.ini`.
- Many crash and sync fixes.

## Status

Built for a small group and mostly tested with two players on Skyrim SE 1.7.104 (Steam). Expect bugs, and back up your saves. Everyone on a server needs the same version of this mod. It does not work together with servers or clients of the normal Skyrim Together.

## Install

1. Close Skyrim and download the zip from the Releases page.
2. Unpack it and double click `INSTALL - double click me.bat`. Everything is in the zip: Skyrim Together 1.8.4, this version on top of it, and the Address Library. You only need Skyrim Special Edition 1.7.104 from Steam.
3. Double click **Skyrim Together** on your desktop. The first time it asks for a name and password: make them up and remember them. It connects to our server by itself, there is no join code. To play on another server, delete `server.txt` in `Data\SkyrimTogetherReborn\install` and start again: then it asks for a join code or an address.

## Host a server

Run `SkyrimTogetherServer.exe` in `Data\SkyrimTogetherReborn`. The world is kept in the `world` folder next to it, so that is the folder to back up. The first player who logs in brings the world: the save they are playing becomes the shared one. Settings such as the port and the password are in `config\STServer.ini`.

The join code for your friends is the text `STR|address:port|password` in Base64. They can also type just `address:port`.

## Build

You need Visual Studio 2022 with C++, [xmake](https://xmake.io) and git.

```
git clone --recursive <address of this repository>
xmake config -m release
xmake build -y
```

The Together Team's [build guide](https://wiki.tiltedphoques.com/tilted-online/technical-documentation/build-guide) has the details. `Libraries/TiltedConnect` has a small change in this fork, so it is included here as normal files instead of a submodule.

## Credits

- **The Together Team and everyone who contributed to [TiltedEvolution](https://github.com/tiltedphoques/TiltedEvolution)**, who made Skyrim Together. Nearly everything here stands on their work, and their full history is in this repository. Play the original from their [Nexus page](https://www.nexusmods.com/skyrimspecialedition/mods/69993).
- **meh321**, for the [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444), included unchanged in the download.
- **TES3MP**, for the idea of a world that lives on the server.
- The changes in this fork were written with an AI (Claude) and tested in the game.

## License

[GNU General Public License v3](LICENSE) or later, the same as the original. Parts with their own license keep it.
Skyrim is a trademark of Bethesda Softworks. You need your own copy of the game.
