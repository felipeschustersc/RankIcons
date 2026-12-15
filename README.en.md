# RankIcons

[Português](README.md) | **English**

Ranking icons above the character names for **aCis 409** (Lineage II Interlude).

The top 3 players of each ranking (**PvP**, **PK**, **Level** and **Online**) get an icon above their name: PvP 1, PvP 2, PvP 3, and so on. Every player sees the icons, not only the owner. The ranking refreshes by itself, and the settings can be changed in game without a restart.

It has two parts:

| Part | What it does |
|---|---|
| **Server** (`server/RankIcons.diff`) | Computes the top 3 of each ranking and sends the list to every player. |
| **Client** (`client/RankIcons.dll`) | Reads that list and draws the icons above the names of the ranked players. |

No change to `interface.u` or to any `.dat` or `.utx`: the icons are inside the DLL.

---

## How it works

### Server

- Every `refresh` minutes, `RankIconManager` builds the top 3 of each ranking:

  | Ranking | Order |
  |---|---|
  | `PVP` | pvp kills |
  | `PK` | pk kills |
  | `LEVEL` | level, then experience within the same level (works for servers with levels above 80) |
  | `ONLINE` | total online time of the character |

- Offline players are ranked with the values stored in the database. Online players are ranked with their current values, newer than the database ones.
- GMs are left out (`excludeGM`). Banned characters (negative access level) are never ranked.
- To be ranked, a player must reach the minimum of the ranking (`min`).
- The list is sent to each player on enter world, and again to everyone when it changes.
- A player can be in more than one ranking: they get one icon for each.

### Packet `ExRankIcons`

`0xFE`, `H 0xA1`, `D 0x43494B52` ("RKIC"), then:

`C count`, then `count` x { `S name`, `C type` (0 PvP, 1 PK, 2 level, 3 online), `C position` (1-3) }

The packet holds the whole ranking. The DLL catches it in `UNetworkHandler::AddNetworkQueue`, so the client engine never sees it. It uses the same sub-id as the [ArmorGlow](https://github.com/felipeschustersc/ArmorGlow) packet, with another tag: both mods work together.

### Client (`RankIcons.dll`)

- `UCanvas::DrawTargetName` draws the name above each character. The DLL hooks it to know whose name it is (`User::GetName`).
- `UCanvas::DrawTextToCanvas` writes the name. Right after it, the DLL draws the icons centered above it, and above the title when the character has one.
- The icons (`dll/icons/*.png`) are embedded in the DLL. Each one becomes a `UTexture` the first time it shows up.
- The DLL is loaded by `l2.exe` through its import table. Apart from that import entry in `l2.exe`, no game file is changed.

---

## Requirements

- aCis 409 (the diff was made on a clean 409; it also applies together with the ArmorGlow diff, in any order).
- Interlude client with the usual `Engine.dll` / `Core.dll`.
- Windows 10/11 (the DLL uses the Universal C Runtime, also present on an updated Windows 7/8).

---

## Installation

### 1. Server

From the folder that holds `aCis_gameserver` and `aCis_datapack`:

```
git apply RankIcons.diff
```

You can also use Eclipse: *Team > Apply Patch* on the workspace.

The patch:

| File | Change |
|---|---|
| `data/manager/RankIconManager.java` | new: loads the XML, computes and sends the ranking |
| `network/serverpackets/ExRankIcons.java` | new: the packet |
| `aCis_datapack/data/xml/rankIcons.xml` | new: settings |
| `Player.java` | `getTotalOnlineTime()`: online time including the current session |
| `EnterWorld.java` | sends the ranking to the player |
| `GameServer.java` | loads the manager on startup |
| `AdminReload.java` | `//reload rankicons` |

Compile the gameserver. Then copy `rankIcons.xml` to `gameserver/data/xml/` on your server if your build doesn't do it.

### 2. Client

1. Copy `client/RankIcons.dll` and `client/RankIcons.ini` to the client `system` folder.
2. Add the DLL to the import table of `l2.exe`, so the game loads it at start (Python 3 and `pip install pefile` are needed):

   ```
   py -3 dll\tools\add_import.py "C:\path\to\client\system\l2.exe"
   ```

   - The script keeps a copy as `l2.exe.bak`.
   - It changes nothing if the import is already there.
   - It also works on an `l2.exe` that already imports `ArmorGlow.dll`.
   - On the original `l2.exe`, whose last section (`.rsrc`) is read only, the script adds a new section (`.rimp`) for the import table.
   - Give your players the patched `l2.exe` together with the DLL: without it, the game doesn't start.

You can also load `RankIcons.dll` with any DLL loader your client already has. No function needs to be called; loading it is enough.

---

## Configuration

### `data/xml/rankIcons.xml` (server)

```xml
<settings enabled="true" refresh="5" excludeGM="true"/>

<rank type="PVP" enabled="true" min="1"/>
<rank type="PK" enabled="true" min="1"/>
<rank type="LEVEL" enabled="true" min="1"/>
<rank type="ONLINE" enabled="true" min="60"/>
```

| Attribute | Meaning |
|---|---|
| `enabled` (settings) | Turns the system on/off. |
| `refresh` | Minutes between two ranking refreshes. |
| `excludeGM` | `true` = only players with access level 0 are ranked. |
| `type` | `PVP`, `PK`, `LEVEL` or `ONLINE`. Without the line (or with `enabled="false"`), the ranking isn't used. |
| `min` | Minimum value to be ranked: kills for `PVP` and `PK`, level for `LEVEL`, minutes for `ONLINE`. Default `1`. |

After editing, run **`//reload rankicons`** in game: the settings are read again, and the ranking is computed at once and sent to everyone online.

### `system/RankIcons.ini` (client)

| Key | Meaning |
|---|---|
| `Enabled` | `0` hides the icons on this client (read again every 2 seconds). The ranking packet is still handled by the DLL, so logging in works as usual. |
| `Order` | Rankings shown, from the name upward (or from left to right with `Layout=1`). Leave one out to hide it. Default `PvP,PK,Level,Online`. |
| `Layout` | `0` = icons stacked above the name, `1` = side by side. |
| `OffsetX`, `OffsetY` | Position of the icons, in pixels (a higher `OffsetY` moves them down). |
| `Spacing` | Pixels between two icons (negative = overlap). |
| `TitleLine` | Extra height when the character has a title, which is drawn above the name. |
| `Alpha` | Opacity, 0-255. |
| `Log` | `1` = writes `system/RankIcons.log`. |

The game reads `RankIcons.ini` again every 2 seconds: positions can be tuned with the game open. Tune `OffsetY` on a character without a title first, then `TitleLine` on a character with one (`//set title Test`).

---

## Changing the icons

The icons are in `dll/icons/`, one PNG per ranking and position:

```
PvP_Rank1.png  PvP_Rank2.png  PvP_Rank3.png
PK_Rank1.png   PK_Rank2.png   PK_Rank3.png
Level_Rank1.png  Level_Rank2.png  Level_Rank3.png
Online_Rank1.png Online_Rank2.png Online_Rank3.png
```

Replace the PNGs (with a transparent background, any size) and build the DLL again. A missing PNG leaves that icon out.

---

## Building the DLL

Needs [zig](https://ziglang.org) (used as a C compiler for 32-bit Windows) and Python 3 with `pip install pillow` (the PNGs are embedded in the DLL).

```
cd dll
build.bat                                   (only builds dll\RankIcons.dll)
build.bat "C:\path\to\client\system"        (builds and copies the DLL and the ini there)
```

If `zig` is not in the `PATH`, set the `ZIG` variable to the full path of `zig.exe`.

| Path | Content |
|---|---|
| `src/main.c` | Entry point, `RankIcons.ini`, log, packet hook, name hooks, textures and drawing. |
| `src/icons.h` | Icon pixels, generated by `tools/mk_icons.py` from `icons/*.png`. |
| `tools/add_import.py` | Adds `RankIcons.dll` to the import table of `l2.exe`. |
| `minhook/` | MinHook, used for the function hooks. |

---

## Troubleshooting

Set `Log=1` in `RankIcons.ini` and look at `system/RankIcons.log`:

| Log line | Meaning |
|---|---|
| `ready` | All hooks are in place. |
| `ranking received: N players` | The ranking arrived from the server. |
| `icons loaded` | The icon textures were created (on the first ranked name on screen). |
| `export not found: ...` / `hook of ... failed` | The client has another version of `Engine.dll` / `Core.dll`. |
| `texture without mip` / `unexpected mip` | The texture couldn't be created on this client version; the icons don't show. |

If no icon shows up, check that:

- the server has ranked players: with `excludeGM="true"`, GMs are left out; each ranking has a minimum (`min`);
- the `ranking received` line is in the log with more than 0 players;
- `l2.exe` imports `RankIcons.dll`: the log file must exist.

A Critical Error in `UNetworkHandler::Tick` when entering the game means the server sent the ranking packet and the DLL was not loaded: without it, the client can't handle that packet. Install the DLL (step 2 above) or turn off sending on the server.

---

## Credits

- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD 2-Clause, see `dll/minhook/LICENSE.txt`). Changed here so that `MH_EnableHook` walks only the threads of the game process (`NtGetNextThread`), instead of a Toolhelp snapshot of every thread of the system, which froze the game for ~100 ms per hook.
