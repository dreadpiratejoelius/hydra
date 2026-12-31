# Hydra

Run several Minecraft accounts at once, hidden, with Fabric mods. Click one to view and control it.

Needs Windows, Visual Studio 2022 with C++, [mise](https://mise.jdx.dev), and Minecraft 26.3 run once in the official
launcher (the mod is compiled against it).

    mise run start    # build and open Hydra
    mise run test     # build and run the unit tests

1. **New**: choose a name, account and server. Accounts come from Prism Launcher; any other name is offline and can
   only join servers on this PC. Or **Import** a Prism instance (Fabric or vanilla).
2. **Mods folder**: drop in Fabric mods for the same Minecraft version, plus Fabric API if they need it.
3. **Start**, then **View** once it is in the world. Closing the game window hides it again.

## Minecraft versions

1.14 to 1.21.11 and 26.1 to 26.4, releases only. Older versions have no official Fabric. Run each version you want to use
once in the official launcher first; Hydra downloads the matching Fabric and Java by itself.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for how it works and what is missing.

## Sharing Hydra

    mise run package  # tests, then writes build\dist\HydraSetup-<version>.exe and a portable zip

    mise run release  # the same, then publishes it on GitHub

Before a release, raise the version in `CMakeLists.txt` and commit. Installed copies look for a new version when they open
and every six hours, and then show an **Update** button. Nothing is installed until it is clicked.

The other PC needs 64-bit Windows 10 or 11, and each Minecraft version it will use run once in the official launcher.
Hydra downloads Fabric and, if needed, Mojang's Java runtime on the first start. No Mojang files are included in the package.
Uninstalling keeps instances in `%APPDATA%\Hydra`.
