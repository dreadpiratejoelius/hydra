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
    private static final int RELEASED_BUFFER_SIZE = 16;

    private static volatile boolean visible = !MANAGED;
    private static long lastSetupFrame;
    /** True while the world's meshes and full-size buffers are freed. They must be rebuilt before drawing. */
    private static boolean graphicsReleased;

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
            restoreGraphics(client);
            return false;
        }
        boolean inWorld = client.level != null && client.player != null && client.gui.overlay() == null
                && !(client.gui.screen() instanceof LevelLoadingScreen);
        if (inWorld) {
            // Vanilla drains queued light updates from the frame, so keep doing that or the queue never empties.
            client.level.update();
            releaseGraphics(client);
        } else {
            long now = System.nanoTime();
            if (now - lastSetupFrame >= SETUP_FRAME_INTERVAL_NANOS) {
                lastSetupFrame = now;
                restoreGraphics(client);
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

    private static void releaseGraphics(Minecraft client) {
        if (graphicsReleased) {
            return;
        }
        graphicsReleased = true;
        client.levelRenderer.resetLevelRenderData();
        client.gameRenderer.resize(RELEASED_BUFFER_SIZE, RELEASED_BUFFER_SIZE);
        // Meshes and loading leave a lot of garbage behind. A pause here goes unseen.
        System.gc();
    }

    /** Vanilla resizes its own buffers on the next frame, so only the world needs a nudge. */
    private static void restoreGraphics(Minecraft client) {
        if (graphicsReleased) {
            graphicsReleased = false;
            client.levelExtractor.allChanged();
        }
    }

    public static void show(Minecraft client) {
        if (visible) {
            return;
        }
        long window = client.getWindow().handle();
        visible = true;
        if (client.gui.overlay() == null) {
            client.getSoundManager().reload(); // While still loading, the game does this itself afterwards.
        }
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
        client.getSoundManager().destroy();
        visible = false;
        SDLVideo.SDL_HideWindow(client.getWindow().handle());
    }
}
