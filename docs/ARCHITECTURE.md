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
| `game` | Version files, Fabric download, Java command line, input validation |
| `instance` | Saved settings, child processes, status, logs. The only API the front ends use |
| `options` | The low graphics and Vulkan switches |
| `prism` | Reads accounts and instances from Prism Launcher. Never writes there |
| `main_ui` | The window |
| `main_cli` | Command line, for the build and end-to-end tests |

- Each game is a child process in its own Windows job object, set to end when the launcher does.
- Each child inherits only its own two pipe handles.
- One thread per instance prepares files, starts the game and reads its output.
- Game files are read from the installed copy in `.minecraft`, which is never written to. Fabric is downloaded to
  Hydra's own folder and checked against published checksums.

## Mod (`mod/`)

- **Hidden window:** created with SDL's hidden flag.
- **No drawing:** once in the world, frames are skipped entirely. Loading screens and menus only advance when drawn,
  so they get up to 10 frames a second. Light updates normally run inside the frame, so the mod runs them itself.
- **Sounds** are muted and the lost-focus pause menu is disabled while hidden.
- **Close button** hides the game. Stop in the launcher quits it.
- Does nothing unless Hydra started the game.

## Launcher link

Over the child's standard input and output, so no port is opened and no other program can connect.

- To the game, one per line: `show`, `hide`, `stop`, `connect <server>`
- From the game, once a second: `@hydra {"state":"in_world","visible":false,...}`. Any other line is log output.

## Saving memory and load time

- **Hidden games** free the world's meshes and shrink their drawing buffers once in the world, then collect garbage.
  View rebuilds them. The audio device is only open while viewing. The renderer's lists of loaded chunks and empty
  sections are kept, because the game only ever sends it changes. How much memory comes back depends on the driver:
  NVIDIA's OpenGL driver keeps nearly all of it, while Vulkan returned about 250 MB of GPU memory and 400 MB of RAM.
- **Vulkan** (per instance) is on for new instances, and off for imported ones because their mods may need OpenGL. The
  game falls back to OpenGL if Vulkan does not start. Hidden games still submit queued GPU work ten times a second;
  without that, Vulkan memory grows for as long as the game stays hidden.
- **Low graphics** (per instance) changes `options.txt` when switched on and restores the old values when switched off.
- **Startup cache:** Java saves prepared classes to `hydra-classes-<mods>.jsa` (about 95 MB) when a game exits, one per
  set of mods. The first exit after a mod change is slower. The game jar is passed through `fabric.gameJarPath`, because
  Java hangs if it is on the class path while the cache is on.
- **Start queue:** two games load at a time; the rest wait.

## Accounts

An instance is linked to a Prism account by its Minecraft UUID, which is all Hydra saves. At each start it reads that
account's current Minecraft login from Prism and passes it to the game, as other launchers do. It never uses or copies
Prism's Microsoft refresh token, so when a login expires (about a day) Prism has to refresh it. Unlinked names are
offline accounts, limited to servers on this PC.

## Data

In `%APPDATA%\Hydra`, or `HYDRA_HOME`: `instances\<name>\instance.json`, `instances\<name>\game\` (including `mods\`),
`libraries\`, `fabric\` and `natives\`.

## Not built yet

- Its own Microsoft login. Online accounts depend on Prism Launcher.
- Minecraft 26.4.1. The mod must be built and tested separately for each version.
- Lower memory use. The goal is under 700 MB for a hidden account.
- Automatic reconnect, deleting, duplicating, importing and exporting instances, and installing mods from the launcher.
