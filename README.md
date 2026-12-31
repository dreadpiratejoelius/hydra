# Hydra

Run several Minecraft accounts at once, hidden, with Fabric mods. Click one to view and control it.

Needs Windows, Visual Studio 2022 with C++, [mise](https://mise.jdx.dev), and Minecraft 26.3 run once in the official
launcher.

    mise run start    # build and open Hydra
    mise run test     # build and run the unit tests

1. **New**: choose a name, account and server. Accounts come from Prism Launcher; any other name is offline and can
   only join servers on this PC. Or **Import** a Prism instance (26.3, Fabric or vanilla).
2. **Mods folder**: drop in Fabric mods for the same Minecraft version, plus Fabric API if they need it.
3. **Start**, then **View** once it is in the world. Closing the game window hides it again.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for how it works and what is missing.

## Sharing Hydra

    mise run package  # tests, then writes build\dist\HydraSetup-<version>.exe and a portable zip

The other PC needs 64-bit Windows 10 or 11, and Minecraft 26.3 run once in the official launcher. Hydra downloads
Fabric and, if needed, Mojang's Java runtime on the first start. No Mojang files are included in the package.
Uninstalling keeps instances in `%APPDATA%\Hydra`.
