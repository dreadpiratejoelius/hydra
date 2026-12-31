package dev.hydra;

import java.util.HashSet;
import java.util.Set;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.texture.CubeMapTexture;
import net.minecraft.client.renderer.texture.TextureManager;
import net.minecraft.resources.Identifier;

/** The view behind the title screen takes 24 MB and is of no use in a world, so it is freed there. Game thread only. */
public final class MenuBackground {
    /** From 26.4 on, a registered texture is loaded when it is first drawn. */
    private static final boolean LOADED_BY_GAME = MenuBackground.class.getClassLoader()
            .getResource("net/minecraft/client/renderer/texture/CubeMapTexture.class") == null;

    private static final Set<Identifier> registered = new HashSet<>();
    private static final Set<Identifier> released = new HashSet<>();

    private MenuBackground() {}

    public static void registered(Identifier texture) {
        registered.add(texture);
    }

    static void release(Minecraft client) {
        for (Identifier texture : registered) {
            if (released.add(texture)) {
                client.getTextureManager().release(texture);
            }
        }
    }

    /** Called before the background is drawn. {@code register} is the game's own way to add the texture. */
    public static void restore(Identifier texture, Runnable register) {
        if (!released.remove(texture)) {
            return;
        }
        if (LOADED_BY_GAME) {
            register.run();
            loadNow(texture);
        } else {
            Loader.load(texture);
        }
    }

    /** Left alone, the game would load it in the middle of drawing, where this version does not allow it. */
    private static void loadNow(Identifier texture) {
        try {
            // By name, because what it returns is not the class this is compiled against.
            TextureManager.class.getMethod("getTexture", Identifier.class)
                    .invoke(Minecraft.getInstance().getTextureManager(), texture);
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException("Could not load the menu background again", e);
        }
    }

    /** Apart from the rest because its class does not exist from 26.4 on. */
    private static final class Loader {
        static void load(Identifier texture) {
            Minecraft.getInstance().getTextureManager().registerAndLoad(texture, new CubeMapTexture(texture));
        }
    }
}
