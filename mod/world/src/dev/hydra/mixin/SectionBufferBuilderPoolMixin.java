package dev.hydra.mixin;

import dev.hydra.BufferPool;
import dev.hydra.Headless;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.atomic.AtomicInteger;
import net.minecraft.client.renderer.SectionBufferBuilderPack;
import net.minecraft.client.renderer.SectionBufferBuilderPool;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyVariable;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * The game sets aside 9 MB per processor thread for building chunks and never frees it. Managed games make these
 * buffers when a thread needs one, keep a few for reuse while visible, and none while hidden.
 */
@Mixin(SectionBufferBuilderPool.class)
abstract class SectionBufferBuilderPoolMixin implements BufferPool {
    @Unique private static final int hydra$KEPT_WHILE_VISIBLE = 2;

    @Shadow @Final private ArrayBlockingQueue<SectionBufferBuilderPack> freeBuffers;
    @Unique private final AtomicInteger hydra$inUse = new AtomicInteger();

    @ModifyVariable(method = "allocate", at = @At("HEAD"), argsOnly = true)
    private static int hydra$startSmall(int count) {
        return Headless.MANAGED ? Math.min(count, hydra$KEPT_WHILE_VISIBLE) : count;
    }

    @Inject(method = "acquire", at = @At("HEAD"), cancellable = true)
    private void hydra$acquire(CallbackInfoReturnable<SectionBufferBuilderPack> cir) {
        if (Headless.MANAGED) {
            hydra$inUse.incrementAndGet();
            SectionBufferBuilderPack pack = freeBuffers.poll();
            cir.setReturnValue(pack != null ? pack : new SectionBufferBuilderPack());
        }
    }

    @Inject(method = "release", at = @At("HEAD"), cancellable = true)
    private void hydra$release(SectionBufferBuilderPack pack, CallbackInfo ci) {
        if (Headless.MANAGED) {
            if (Headless.active() || !freeBuffers.offer(pack)) {
                pack.close();
            }
            hydra$inUse.decrementAndGet();
            ci.cancel();
        }
    }

    @Override
    public boolean hydra$idle() {
        return hydra$inUse.get() == 0;
    }

    @Override
    public void hydra$freeUnused() {
        for (SectionBufferBuilderPack pack; (pack = freeBuffers.poll()) != null; ) {
            pack.close();
        }
    }
}
