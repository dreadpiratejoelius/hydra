package dev.hydra;

import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.LevelLoadingScreen;

/** Decides whether the game draws, and moves it between hidden and visible. Game thread only, except {@link #active()}. */
public final class Headless {
    /** Set by the launcher. Without it the mod does nothing, so the jar is harmless in a normal install. */
    public static final boolean MANAGED = Boolean.getBoolean("hydra.managed");

    private static final long SETUP_FRAME_INTERVAL_NANOS = 100_000_000L;
    private static final long SUBMIT_INTERVAL_NANOS = 100_000_000L;
    private static final long IDLE_SLEEP_MILLIS = 10L;

    private static volatile boolean visible = !MANAGED;
    private static long lastSetupFrame;
    private static long lastSubmit;
    /** True from {@link #show} until the window has had focus once. */
    private static boolean awaitingFocus;

    private Headless() {}

    public static boolean active() {
        return !visible;
    }

    /**
     * A hidden window never has focus, and one that was just shown gets it a little later. Neither is a player
     * switching away, so neither should open the pause menu.
     */
    public static boolean ignoreFocusLoss(Minecraft client) {
        if (visible && awaitingFocus && client.getWindow().isFocused()) {
            awaitingFocus = false;
        }
        return !visible || awaitingFocus;
    }

    /**
     * Called instead of drawing a frame. Loading screens and menus only advance when drawn, so they get a slow
     * trickle of frames. Once in the world nothing is drawn at all.
     *
     * @return true if this frame must be skipped
     */
    public static boolean skipFrame(Minecraft client) {
        if (MANAGED) {
            GameWindow.prepare(client.getWindow().handle());
        }
        if (visible) {
            World.restore(client);
            return false;
        }
        if (Picture.pending()) {
            World.restore(client);
            return false;
        }
        long now = System.nanoTime();
        boolean inWorld = client.level != null && client.player != null && World.overlay(client) == null
                && !(World.screen(client) instanceof LevelLoadingScreen);
        if (inWorld) {
            // Vanilla drains queued light updates from the frame, so keep doing that or the queue never empties.
            client.level.update();
            World.release(client);
            if (now - lastSubmit >= SUBMIT_INTERVAL_NANOS) {
                lastSubmit = now;
                World.submitQueuedWork();
            }
        } else {
            if (now - lastSetupFrame >= SETUP_FRAME_INTERVAL_NANOS) {
                lastSetupFrame = now;
                World.restore(client);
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
        if (visible) {
            return;
        }
        Picture.cancel();
        visible = true;
        awaitingFocus = true;
        if (World.overlay(client) == null) {
            client.getSoundManager().reload(); // While still loading, the game does this itself afterwards.
        }
        GameWindow.show(client.getWindow().handle());
    }

    /** A new picture for the launcher. While visible it has the window itself. */
    static void takePicture(Minecraft client) {
        if (!visible && World.overlay(client) == null) {
            Picture.request();
        }
    }

    public static void hide(Minecraft client) {
        if (!visible) {
            return;
        }
        if (World.overlay(client) == null) {
            Picture.takeLastFrame();
        }
        client.mouseHandler.releaseMouse();
        KeyMapping.releaseAll();
        client.getSoundManager().destroy();
        visible = false;
        GameWindow.hide(client.getWindow().handle());
    }
}
