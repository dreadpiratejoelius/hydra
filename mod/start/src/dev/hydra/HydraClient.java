package dev.hydra;

import net.fabricmc.api.ClientModInitializer;

public final class HydraClient implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        if (Headless.MANAGED) {
            LauncherLink.start();
        }
    }
}
