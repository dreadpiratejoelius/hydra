package dev.hydra;

import org.lwjgl.sdl.SDLVideo;

/** The game window, for versions that use SDL (26.3 and later). */
final class GameWindow {
    private GameWindow() {}

    static void prepare(long window) {}

    static void show(long window) {
        SDLVideo.SDL_ShowWindow(window);
        SDLVideo.SDL_RestoreWindow(window);
        SDLVideo.SDL_RaiseWindow(window);
    }

    static void hide(long window) {
        SDLVideo.SDL_HideWindow(window);
    }
}
