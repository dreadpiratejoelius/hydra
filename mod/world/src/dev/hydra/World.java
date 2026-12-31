package dev.hydra;

import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import dev.hydra.mixin.SectionOcclusionGraphAccessor;
import it.unimi.dsi.fastutil.longs.LongOpenHashSet;
import java.lang.reflect.Method;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.Overlay;
import net.minecraft.client.gui.screens.Screen;

/** What the game draws, for 26.2 and later: frees it while hidden and gives it back. */
final class World {
    private static final int RELEASED_BUFFER_SIZE = 16;
    private static final int FRAMES_IN_FLIGHT = 2;

    /** The graphics classes changed package in 26.3, so these are looked up by name. */
    private static Object device;
    private static Method createEncoder;
    private static Method submit;
    /** True while the world's meshes and full-size buffers are freed. They must be rebuilt before drawing. */
    private static boolean released;

    private World() {}

    static Screen screen(Minecraft client) {
        return client.gui.screen();
    }

    static Overlay overlay(Minecraft client) {
        return client.gui.overlay();
    }

    static RenderTarget target(Minecraft client) {
        return client.gameRenderer.mainRenderTarget();
    }

    /** False while chunks are still being built. */
    static boolean complete(Minecraft client) {
        return client.level == null || client.levelRenderer.hasRenderedAllSections();
    }

    /** The game keeps queueing work, such as animated textures, that normally goes out with each drawn frame. */
    static void submitQueuedWork() {
        try {
            if (submit == null) {
                Method getDevice = RenderSystem.class.getMethod("getDevice");
                createEncoder = getDevice.getReturnType().getMethod("createCommandEncoder");
                submit = createEncoder.getReturnType().getMethod("submit");
                device = getDevice.invoke(null);
            }
            submit.invoke(createEncoder.invoke(device));
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException("Could not submit graphics work while hidden", e);
        }
    }

    static void release(Minecraft client) {
        if (released) {
            return;
        }
        released = true;
        // The renderer only hears about chunks as they load or unload, and a reset makes it forget the ones it has.
        // Changes made while hidden queue up in the chunk cache and reach it with the first frame.
        var graph = (SectionOcclusionGraphAccessor) client.levelRenderer.sectionOcclusionGraph();
        LongOpenHashSet loadedChunks = graph.hydra$loadedChunks().clone();
        LongOpenHashSet emptySections = graph.hydra$emptySections().clone();
        client.levelRenderer.resetLevelRenderData();
        graph.hydra$loadedChunks().addAll(loadedChunks);
        graph.hydra$emptySections().addAll(emptySections);
        MenuBackground.release(client);
        client.gameRenderer.resize(RELEASED_BUFFER_SIZE, RELEASED_BUFFER_SIZE);
        // Vulkan only frees memory once the frames that may still use it are done.
        for (int i = 0; i <= FRAMES_IN_FLIGHT; i++) {
            submitQueuedWork();
        }
        // Meshes and loading leave a lot of garbage behind. A pause here goes unseen.
        System.gc();
    }

    /** Vanilla resizes its own buffers on the next frame, so only the world needs a nudge. */
    static void restore(Minecraft client) {
        if (released) {
            released = false;
            client.levelExtractor.allChanged();
        }
    }
}
