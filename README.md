# Hydra

Run several Minecraft accounts at once, hidden, with Fabric mods. Click one to view and control it.

Needs Windows, Visual Studio 2022 with C++, and [mise](https://mise.jdx.dev). The first build downloads Minecraft 26.3 from
Mojang if it is not installed (the mod is compiled against it).

    mise run start    # build and open Hydra
    mise run test     # build and run the unit tests

1. **New**: choose a name, account and server. Accounts come from Prism Launcher; any other name is offline and can
   only join servers on this PC. Or **Import** a Prism instance (Fabric or vanilla).
2. **Mods folder**: drop in Fabric mods for the same Minecraft version, plus Fabric API if they need it.
3. **Start**, then **View** once it is in the world. Closing the game window hides it again.
4. **List / Grid** in the bottom corner: the grid shows the last picture of each account you have viewed, live while its
   window is open. **Settings** sets how often the pictures of hidden accounts are renewed.
5. **Right-click** an account for everything you can do with it, or empty space for **Start all** and **Stop all**.

## Minecraft versions

1.14 to 1.21.11 and 26.1 to 26.4, releases only. Older versions have no official Fabric. Hydra gets the game, Fabric and
Java by itself when an instance is made. Files that the official launcher or Prism already have are reused.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for how it works and what is missing.

## Sharing Hydra

    mise run package  # tests, then writes build\dist\HydraSetup-<version>.exe and a portable zip

    mise run release  # the same, then publishes it on GitHub

Before a release, raise the version in `CMakeLists.txt` and commit. Installed copies look for a new version when they open
and every six hours, and then show an **Update** button. Nothing is installed until it is clicked.

The other PC only needs 64-bit Windows 10 or 11. Hydra downloads the game and Java from Mojang, and Fabric from Fabric. No Mojang files are included in the package.
Uninstalling keeps instances in `%APPDATA%\Hydra`.
