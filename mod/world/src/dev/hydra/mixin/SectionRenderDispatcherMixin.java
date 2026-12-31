package dev.hydra.mixin;

import dev.hydra.BufferPool;
import dev.hydra.Headless;
import java.util.concurrent.TimeUnit;
import net.minecraft.client.renderer.SectionBufferBuilderPool;
import net.minecraft.client.renderer.chunk.SectionRenderDispatcher;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(SectionRenderDispatcher.class)
abstract class SectionRenderDispatcherMixin {
    /** Building one chunk takes milliseconds. The limit only keeps a stuck thread from freezing the game. */
    @Unique private static final long hydra$MAX_WAIT_NANOS = TimeUnit.SECONDS.toNanos(5);

    @Shadow @Final private SectionBufferBuilderPool bufferPool;

    @Shadow
    public abstract void clearCompileQueue();

    /**
     * Vanilla frees the buffers without waiting for the threads that are still writing chunks into them, which can
     * crash. It rarely matters there, but every Hide goes through here. The chunks are already cancelled by now.
     */
    @Inject(method = "dispose", at = @At("HEAD"))
    private void hydra$waitForBuilders(CallbackInfo ci) {
        if (!Headless.MANAGED) {
            return;
        }
        clearCompileQueue();
        BufferPool pool = (BufferPool) bufferPool;
        long start = System.nanoTime();
        while (!pool.hydra$idle() && System.nanoTime() - start < hydra$MAX_WAIT_NANOS) {
            Thread.onSpinWait();
        }
        if (Headless.active()) {
            pool.hydra$freeUnused();
        }
    }
}
