package dev.hydra;

import net.minecraft.client.Minecraft;
import org.lwjgl.glfw.GLFW;

/** The game window, for versions that use GLFW (26.1 and 26.2). */
final class GameWindow {
    private static boolean prepared;

    private GameWindow() {}

    /** Closing a managed window sends the account back to the background; the launcher's Stop button quits. */
    static void prepare(long window) {
        if (prepared) {
            return;
        }
        prepared = true;
        GLFW.glfwSetWindowCloseCallback(window, w -> {
            GLFW.glfwSetWindowShouldClose(w, false);
            Headless.hide(Minecraft.getInstance());
        });
    }

    static void show(long window) {
        GLFW.glfwShowWindow(window);
        GLFW.glfwRestoreWindow(window);
        GLFW.glfwFocusWindow(window);
    }

    static void hide(long window) {
        GLFW.glfwHideWindow(window);
    }
}
