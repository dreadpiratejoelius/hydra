package dev.hydra;

import java.lang.reflect.Field;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.Overlay;
import net.minecraft.client.gui.screens.Screen;

/**
 * What the game draws, for 26.1. The mod is compiled against a later version, so what has moved since is looked up by
 * name. Nothing is freed while hidden: the renderer still works the old way here.
 */
final class World {
    private static final Field SCREEN = field("screen");
    private static final Field OVERLAY = field("overlay");

    private World() {}

    static Screen screen(Minecraft client) {
        return (Screen) get(SCREEN, client);
    }

    static Overlay overlay(Minecraft client) {
        return (Overlay) get(OVERLAY, client);
    }

    static void submitQueuedWork() {}

    static void release(Minecraft client) {}

    static void restore(Minecraft client) {}

    private static Field field(String name) {
        try {
            Field field = Minecraft.class.getDeclaredField(name);
            field.setAccessible(true);
            return field;
        } catch (NoSuchFieldException e) {
            throw new IllegalStateException(e);
        }
    }

    private static Object get(Field field, Minecraft client) {
        try {
            return field.get(client);
        } catch (IllegalAccessException e) {
            throw new IllegalStateException(e);
        }
    }
}
