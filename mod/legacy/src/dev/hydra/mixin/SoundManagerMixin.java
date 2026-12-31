package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.class_1144;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(class_1144.class)
abstract class SoundManagerMixin {
    /**
     * tick, playDelayed and, from 1.15, queueTickingSound. With the audio device closed, ticking would try to reopen
     * it, and queued sounds would never be taken off their queues.
     */
    @Inject(method = {"method_18670", "method_4872", "method_22140"}, at = @At("HEAD"), cancellable = true,
            remap = false)
    private void hydra$silentWhileHidden(CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }
}
