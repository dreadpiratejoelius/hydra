package dev.hydra;

import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.LevelLoadingScreen;
import org.lwjgl.sdl.SDLVideo;

/** Decides whether the game draws, and moves it between hidden and visible. Game thread only, except {@link #active()}. */
public final class Headless {
    /** Set by the launcher. Without it the mod does nothing, so the jar is harmless in a normal install. */
    public static final boolean MANAGED = Boolean.getBoolean("hydra.managed");

    private static final long SETUP_FRAME_INTERVAL_NANOS = 100_000_000L;
    private static final long IDLE_SLEEP_MILLIS = 10L;

    private static volatile boolean visible = !MANAGED;
    private static long lastSetupFrame;

    private Headless() {}

    public static boolean active() {
        return !visible;
    }

    /**
     * Called instead of drawing a frame. Loading screens and menus only advance when drawn, so they get a slow
     * trickle of frames. Once in the world nothing is drawn at all.
     *
     * @return true if this frame must be skipped
     */
    public static boolean skipFrame(Minecraft client) {
        if (visible) {
            return false;
        }
        boolean inWorld = client.level != null && client.player != null && client.gui.overlay() == null
                && !(client.gui.screen() instanceof LevelLoadingScreen);
        if (inWorld) {
            // Vanilla drains queued light updates from the frame, so keep doing that or the queue never empties.
            client.level.update();
        } else {
            long now = System.nanoTime();
            if (now - lastSetupFrame >= SETUP_FRAME_INTERVAL_NANOS) {
                lastSetupFrame = now;
                return false;
            }
        }
        try {
            Thread.sleep(IDLE_SLEEP_MILLIS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return true;
    }

    public static void show(Minecraft client) {
        long window = client.getWindow().handle();
        visible = true;
        SDLVideo.SDL_ShowWindow(window);
        SDLVideo.SDL_RestoreWindow(window);
        SDLVideo.SDL_RaiseWindow(window);
    }

    public static void hide(Minecraft client) {
        if (!visible) {
            return;
        }
        client.mouseHandler.releaseMouse();
        KeyMapping.releaseAll();
        client.getSoundManager().stop();
        visible = false;
        SDLVideo.SDL_HideWindow(client.getWindow().handle());
    }
}
