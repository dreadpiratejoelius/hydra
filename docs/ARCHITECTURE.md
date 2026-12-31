# Hydra: architecture

Hydra runs several Minecraft accounts at once. Each account is the real game with Fabric Loader, started hidden as a
child process of the launcher. Clicking View shows its window and hands over control.

This replaces the earlier plan for a client written from scratch in C, which could not have loaded Fabric mods.

```
hydra.exe  (C, Win32)
  |-- java.exe  account A: Minecraft + Fabric + Hydra mod + your mods
  `-- java.exe  account B: ...
```

## Launcher (`launcher/`)

| File | Responsibility |
|---|---|
| `util` | Strings, files, hashing, HTTPS |
| `install` | Finds a Minecraft version or downloads it |
| `game` | Fabric and Java downloads, Java command line, input validation |
| `instance` | Saved settings, child processes, status, logs. The only API the front ends use |
| `options` | The low graphics and Vulkan switches |
| `prism` | Reads accounts and instances from Prism Launcher. Never writes there |
| `update` | Finds newer versions on GitHub and downloads the installer |
| `settings` | The launcher's own settings |
| `picture`, `grid` | Loads pictures of the games and shows them as tiles |
| `main_ui` | The window |
| `main_cli` | Command line, for the build and end-to-end tests |

- Each game is a child process in its own Windows job object, set to end when the launcher does.
- Each child inherits only its own two pipe handles.
- One thread per instance prepares files, starts the game and reads its output.
- Game files are read from `.minecraft` if the version is complete there. If not, Hydra builds its own copy in
  `minecraft\`: each file comes from `.minecraft` or Prism if its checksum matches, otherwise from Mojang. Local files are
  hard linked, so they take no extra space. Neither of those folders is ever written to.
- The version's description is saved last, so an interrupted download is noticed and resumed.
- Fabric is downloaded to Hydra's own folder and checked against published checksums.

## Mod (`mod/`)

One jar per group of versions, all inside `hydra.exe`; `mod_for_version()` picks one. They are put together from:

| Folder | For |
|---|---|
| `start` | All versions: entry point, first settings, when to take a picture |
| `common` | All of 26.x, compiled against 26.3 |
| `window-glfw`, `window-sdl` | The game window: 26.1 to 26.2, and 26.3 on |
| `world-26.1`, `world` | Freeing graphics memory: not done in 26.1, done from 26.2 on |
| `legacy` | 1.14 to 1.21.11 |

The game's names are scrambled before 26.1. `legacy` uses Fabric's intermediary names, which stay the same from version to
version, so one jar covers them all. The few names it needs are declared in `stubs/`, which is never packed. What does
differ is looked up while running, in `Versioned`.

- **Hidden window:** created hidden, and kept that way when the game tries to show it.
- **No drawing:** once in the world, frames are skipped entirely. Loading screens and menus only advance when drawn,
  so they get up to 10 frames a second. Light updates normally run inside the frame, so the mod runs them itself.
- **Sounds** are muted and the lost-focus pause menu is disabled while hidden.
- **Close button** hides the game. Stop in the launcher quits it.
- Does nothing unless Hydra started the game.

## Launcher link

Over the child's standard input and output, so no port is opened and no other program can connect.

- To the game, one per line: `show`, `hide`, `stop`, `picture`
- From the game, once a second: `@hydra {"state":"in_world","visible":false,...}`. Any other line is log output.

## Grid pictures

- Hiding a game saves its last frame. After that the launcher asks for a new picture every so often, one account at a
  time, and only while the grid is open and Hydra is not minimized.
- For a new picture the hidden game draws until its chunks are complete (about 1.5 seconds), without showing a window or
  playing sound, then frees everything again. On 26.x its RAM goes from about 50 to 450 MB for those seconds.
- The picture goes through `hydra-picture.png` in the game folder, which the launcher deletes once it is loaded.
- A game whose window is open is shown live by Windows itself, at no cost to the game.

## Saving memory and load time

- **Hidden games** (from 26.2) free the world's meshes and shrink their drawing buffers once in the world, then collect garbage.
  View rebuilds them. The audio device is only open while viewing. The renderer's lists of loaded chunks and empty
  sections are kept, because the game only ever sends it changes. How much memory comes back depends on the driver:
  NVIDIA's OpenGL driver keeps nearly all of it, while Vulkan returned about 250 MB of GPU memory and 400 MB of RAM.
- **Vulkan** (per instance) is on for new instances, and off for imported ones because their mods may need OpenGL. The
  game falls back to OpenGL if Vulkan does not start. Hidden games still submit queued GPU work ten times a second;
  without that, Vulkan memory grows for as long as the game stays hidden.
- **Low graphics** (per instance) changes `options.txt` when switched on and restores the old values when switched off.
- **Startup cache** (26.x): Java saves prepared classes to `hydra-classes-<mods>.jsa` (about 95 MB) when a game exits, one per
  set of mods. The first exit after a mod change is slower. The game jar is passed through `fabric.gameJarPath`, because
  Java hangs if it is on the class path while the cache is on.
- **Save upgrades** (1.14 to 1.19.3): the game prepares its rules for upgrading old worlds at startup, which kept seven
  cores busy for over a minute. The mod leaves them to be made when needed.
- **Start queue:** two games load at a time; the rest wait.

## Differences between versions

- **Java:** each version gets the major version it asks for: 8, 16, 17, 21 or 25.
- **Log4Shell:** 1.14 to 1.18.1 log with a Log4j that can run code found in chat (CVE-2021-44228). Hydra starts them with
  its own log settings, which never expand messages.
- **Joining:** up to 1.19.4 the game connects while still loading. The mod does not draw the world until loading is done,
  because without block models that crashes.
- **1.16.4 and 1.16.5** ask Mojang whether an account may play multiplayer. Offline accounts have no login to ask with, so
  for them only, that question is sent nowhere.

## Updates

Hydra asks GitHub for the latest release of the repository named in `CMakeLists.txt`. The Update button downloads that
installer, checks it against the SHA-256 GitHub lists, closes Hydra and runs it; the installer then opens the new version.
The portable copy opens the download page instead. Releases are not signed, so they are as safe as the GitHub account.

## Accounts

An instance is linked to a Prism account by its Minecraft UUID, which is all Hydra saves. At each start it reads that
account's current Minecraft login from Prism and passes it to the game, as other launchers do. It never uses or copies
Prism's Microsoft refresh token, so when a login expires (about a day) Prism has to refresh it. Unlinked names are
offline accounts, limited to servers on this PC.

## Data

In `%APPDATA%\Hydra`, or `HYDRA_HOME`: `instances\<name>\instance.json`, `instances\<name>\game\` (including `mods\`),
`minecraft\`, `libraries\`, `runtime\`, `fabric\`, `settings.json` and `natives\`.

## Not built yet

- Its own Microsoft login. Online accounts depend on Prism Launcher.
- Minecraft before 1.14 (no official Fabric), and snapshots.
- Freeing graphics memory while hidden before 26.2.
- Lower memory use. The goal is under 700 MB for a hidden account.
- Automatic reconnect, deleting, duplicating, importing and exporting instances, and installing mods from the launcher.
