# Skyrim Together: Shared World

Play Skyrim with your friends in **one world**. Whatever one of you does stays that way for everybody: quests, dead enemies, opened doors, looted chests.

## Play in 3 steps

You need Skyrim **Special Edition** from Steam, and Windows 10 or 11.

### 1. [**Click here to download**](https://github.com/Makwaio/skyrim-shared-world/releases/latest/download/SkyrimTogether-Installer.exe)

If your browser says the file isn't downloaded often: click **Keep**. (In Edge: the three dots next to it, **Keep**, **Show more**, **Keep anyway**.)

### 2. Open it and click Install

A blue window says "Windows protected your PC"? Click **More info**, then **Run anyway**. It says that because Windows doesn't know who made this.

<img src="Installer/pictures/warning.png" width="720" alt="The blue window: first click More info, then Run anyway">

Then this opens. Click **Install**:

<img src="Installer/pictures/install.png" width="480" alt="The installer with the Install button marked">

It finds Skyrim by itself. When it's done, click **Finish**.

### 3. Make up a name and a password

<img src="Installer/pictures/name.png" width="400" alt="Type a name and a password, then click Play">

Remember them: next time you're the same person again. Skyrim starts and connects by itself, that takes a minute or two.

**The very first time** it downloads the mods of our server, about 1.9 GB, so give it time. Skyrim may close and open once by itself before that. A bar at the top of the screen shows how long the download takes. When it says **Update ready**, close Skyrim (hold **Alt** and press **F4**) and double click the icon on your desktop again. If it asks for your name and password, type the same ones. You need about 7 GB of free space on the disk Skyrim is on.

Then you make your character. (Does the face look strange? Pick another race once, then yours again.) When you like it, press **R**, click **Ok**, type a name and press Enter. Now you're in the world with everybody.

**From now on:** double click **Skyrim Together** on your desktop. That's all. Updates come by themselves.

## The server

The desktop icon takes you straight into our server, you don't have to type this anywhere. It's only here in case something asks you for it.

```
Server address:   lotion-ring.tun.ply.gg:56647
Server password:  mead-troll-4719
```

This password belongs to the server. Your own name and password are the ones you made up in step 3, don't share those.

## Something doesn't work

| What you see | What to do |
|---|---|
| The antivirus blocks it, or a part is missing | Open your antivirus, look for **Quarantine** or **History**, choose **Restore** or **Allow**, and open the installer again. These programs aren't signed (that costs money every year), so some antivirus programs don't trust them. Everything they're made from is on this page. |
| "Smart App Control blocked an app" | This Windows only opens programs from companies it knows. Windows Security, App & browser control, Smart App Control settings, **Off**. Only do this if you trust this page. |
| "Skyrim needs an update first" | Steam, Library, right click Skyrim, Properties, Updates. Then open the installer again. |
| "We couldn't find Skyrim" | Install Skyrim Special Edition in Steam first. The old Skyrim from 2011 doesn't work. |
| It asks for your name again | Type the same name and password as before. Capital letters in the password count. |
| "You are NOT in the shared world" | The name or password was wrong. Close Skyrim and double click the icon again. |
| "Update ready" | Close Skyrim and double click the icon again. |
| "There isn't enough space on the disk" | Make about 7 GB free on the disk Skyrim is on, then double click the icon again. |
| Nothing moves for more than 5 minutes, not even the bar at the top | Restart your PC and double click the icon again. A download goes on where it stopped. |

Still stuck? Send a picture of your screen to the person who invited you.

**Taking it off:** Windows Settings, Apps, "Skyrim Together: Shared World", Uninstall. Skyrim and your own saves stay.

---

# For people who want to know more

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
- **NPCs that talk**, optional. Type to an NPC, or hold V and say it, and it answers in character, remembers you and can follow, fight or refuse, the same on every screen. Needs the helper in `npc` running next to the server, with [Player2](https://player2.game) or a small AI on the graphics card behind it, and whisper.cpp for speech, and `uHelperPort=8350` under `[TalkingNpcs]` in `STServer.ini`. The helper in this repository is older than the newest server, so newer NPC features may stay quiet with it.
- **Open cities.** Walk into the big cities without a loading screen. Our server sends the mods for this, they aren't in this repository.
- **City battles**, set on the server: the Jarl of Whiterun sends you into them, with hundreds of soldiers, the same battle in every game.
- **Players can kill each other**, if the server allows it.
- **Dodge.** Press the sprint key while you move sideways or backwards with a weapon in your hand.
- **People with a life of their own.** They take shelter from rain, remember what they saw, write letters and guard their chests. They give you some space when you ask for it, and only know your name once somebody told them.
- **Give people things.** Press O next to somebody, or say "here, take this". They decide whether to take it, wear it, pay for it or give it back. They can also pick up what lies on the ground and bring it to you.
- **Fair fistfights and hurt feelings.** People can take you on with their fists, and somebody who refuses to serve you stays closed until you make up for it.
- **The Dragonborn** walks the world as somebody of his own, with his own gear, books, home, farm and quests. This also comes from our server.
- Many crash and sync fixes.

## Status

Built for a small group and mostly tested with two players on Skyrim SE 1.7.104 (Steam). Expect bugs, and back up your saves. Everyone on a server needs the same version of this mod. It does not work together with servers or clients of the normal Skyrim Together.

## Play on another server

Delete `server.txt` in `Data\SkyrimTogetherReborn\install` and start again: then it asks for a join code or an address.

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

The installer is made with `Installer/make.py`, which explains itself. It needs [Inno Setup 6](https://jrsoftware.org/isinfo.php).

## Credits

- **The Together Team and everyone who contributed to [TiltedEvolution](https://github.com/tiltedphoques/TiltedEvolution)**, who made Skyrim Together. Nearly everything here stands on their work, and their full history is in this repository. Play the original from their [Nexus page](https://www.nexusmods.com/skyrimspecialedition/mods/69993).
- **meh321**, for the [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444), included unchanged in the download.
- **TES3MP**, for the idea of a world that lives on the server.
- **The mods our server sends to players.** They aren't in this repository or in the installer:
  - **NickNak**, for [Jumping Attack](https://www.nexusmods.com/skyrimspecialedition/mods/68043).
  - **Kyrgyzguitarist**, for [KG Animations - Two-handers](https://www.nexusmods.com/skyrimspecialedition/mods/101541) and [KG Animations - One-handers and Dual Wield](https://www.nexusmods.com/skyrimspecialedition/mods/129519).
  - **1990srider, J3w3ls and robertgk2017**, for [SR Exterior Cities](https://www.nexusmods.com/skyrimspecialedition/mods/87954).
  - **soldierofwar and Archinatic**, for [The Great Cities](https://www.nexusmods.com/skyrimspecialedition/mods/20272).
  - **Jabr and everyone who helped**, for [Legendary Cities](https://www.nexusmods.com/skyrimspecialedition/mods/318).
  - **MadNuttah, Virakotxa and fattyzhouse**, for [Cannabis Skyrim SE](https://www.nexusmods.com/skyrimspecialedition/mods/4953).
  - **NickNak**, for [Animated Armoury](https://www.nexusmods.com/skyrimspecialedition/mods/35978), and **Sigerious / COACHWICKWACK**, for [SIGMA - Whips](https://www.nexusmods.com/skyrimspecialedition/mods/181903).
  - **mnikjom and Scarla**, for [Aurora Village](https://www.nexusmods.com/skyrimspecialedition/mods/17647).
  - **The authors of** [Oakwood](https://www.nexusmods.com/skyrimspecialedition/mods/61007), [Reich Corigate](https://www.nexusmods.com/skyrimspecialedition/mods/58214), [Dunpar Wall](https://www.nexusmods.com/skyrimspecialedition/mods/60728), [Laintar Dale](https://www.nexusmods.com/skyrimspecialedition/mods/75768), [Windstad](https://www.nexusmods.com/skyrimspecialedition/mods/104145) and [Lillemyr](https://www.nexusmods.com/skyrimspecialedition/mods/163760).
  - **Sdougiss** for [City of Bromjunaar](https://www.nexusmods.com/skyrimspecialedition/mods/77327), **Axis1211** for [Thanedom of Valdnhold](https://www.nexusmods.com/skyrimspecialedition/mods/56530), **BeauMath** for [Stonecrest](https://www.nexusmods.com/skyrimspecialedition/mods/9303) and **Skyking2020** for [Granite Hill](https://www.nexusmods.com/skyrimspecialedition/mods/14658).
  - The behavior files for the animations were made with **Pandora Behaviour Engine**.
- The changes in this fork were written with an AI (Claude) and tested in the game.

## License

[GNU General Public License v3](LICENSE) or later, the same as the original. Parts with their own license keep it.
Skyrim is a trademark of Bethesda Softworks. You need your own copy of the game.
