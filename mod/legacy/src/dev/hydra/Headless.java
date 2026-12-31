package dev.hydra;

import net.minecraft.class_1140;
import net.minecraft.class_304;
import net.minecraft.class_310;
import org.lwjgl.glfw.GLFW;

/** Decides whether the game draws, and moves it between hidden and visible. Game thread only, except {@link #active()}. */
public final class Headless {
    /** Set by the launcher. Without it the mod does nothing, so the jar is harmless in a normal install. */
    public static final boolean MANAGED = Boolean.getBoolean("hydra.managed");

    private static final int GLFW_FOCUSED = 0x20001;
    private static final long SETUP_FRAME_INTERVAL_NANOS = 100_000_000L;
    private static final long IDLE_SLEEP_MILLIS = 10L;

    private static volatile boolean visible = !MANAGED;
    private static long window;
    private static long lastSetupFrame;
    private static class_1140 soundEngine;
    private static boolean loadedOnce;
    /** True from {@link #show} until the window has had focus once. */
    private static boolean awaitingFocus;

    private Headless() {}

    public static boolean active() {
        return !visible;
    }

    public static void soundEngineCreated(class_1140 engine) {
        soundEngine = engine;
    }

    /**
     * Called before drawing a frame. Loading screens and menus only advance when drawn, so they get a slow trickle of
     * frames. Once in the world nothing is drawn at all.
     *
     * @return true if this frame must be skipped
     */
    public static boolean skipFrame() {
        if (!MANAGED) {
            return false;
        }
        class_310 client = class_310.method_1551();
        window();
        if (visible || Picture.pending()) {
            return false;
        }
        long now = System.nanoTime();
        if (LauncherLink.inWorld(client)) {
            Versioned.updateLight(client.field_1687);
        } else if (now - lastSetupFrame >= SETUP_FRAME_INTERVAL_NANOS) {
            lastSetupFrame = now;
            return false;
        }
        try {
            Thread.sleep(IDLE_SLEEP_MILLIS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return true;
    }

    /**
     * Up to 1.19.4 the game connects to its server while it is still loading. If it gets into the world first, there
     * are no block models yet and drawing crashes, so the world waits for the first load to finish.
     */
    public static boolean canDrawWorld() {
        if (MANAGED && !loadedOnce) {
            loadedOnce = class_310.method_1551().method_18506() == null;
            return loadedOnce;
        }
        return true;
    }

    /**
     * A hidden window never has focus, and one that was just shown gets it a little later. Neither is a player
     * switching away, so neither should open the pause menu.
     */
    public static boolean ignoreFocusLoss() {
        if (visible && awaitingFocus && GLFW.glfwGetWindowAttrib(window(), GLFW_FOCUSED) != 0) {
            awaitingFocus = false;
        }
        return !visible || awaitingFocus;
    }

    static void show(class_310 client) {
        if (visible) {
            return;
        }
        Picture.cancel();
        visible = true;
        awaitingFocus = true;
        if (client.method_18506() == null && soundEngine != null) {
            soundEngine.method_4837(); // While still loading, the game does this itself afterwards.
        }
        GLFW.glfwShowWindow(window());
        GLFW.glfwRestoreWindow(window());
        GLFW.glfwFocusWindow(window());
    }

    /** A new picture for the launcher. While visible it has the window itself. */
    static void takePicture(class_310 client) {
        if (!visible && client.method_18506() == null) {
            Picture.request();
        }
    }

    static void hide(class_310 client) {
        if (!visible) {
            return;
        }
        if (client.method_18506() == null) {
            Picture.takeLastFrame();
        }
        client.field_1729.method_1610();
        class_304.method_1437();
        if (soundEngine != null) {
            soundEngine.method_4856();
        }
        visible = false;
        GLFW.glfwHideWindow(window());
    }

    /** The game thread owns the OpenGL context, and the context is the window. */
    private static long window() {
        if (window == 0L) {
            window = GLFW.glfwGetCurrentContext();
            // Closing a managed window sends the account back to the background; the launcher's Stop button quits.
            GLFW.glfwSetWindowCloseCallback(window, w -> {
                GLFW.glfwSetWindowShouldClose(w, false);
                hide(class_310.method_1551());
            });
        }
        return window;
    }
}
