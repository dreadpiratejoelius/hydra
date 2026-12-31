package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.client.resources.sounds.SoundInstance;
import net.minecraft.client.resources.sounds.TickableSoundInstance;
import net.minecraft.client.sounds.SoundEngine;
import net.minecraft.client.sounds.SoundManager;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(SoundManager.class)
abstract class SoundManagerMixin {
    /** With the audio device closed, vanilla would take every tick for a lost device and try to reopen it. */
    @Inject(method = "tick(Z)V", at = @At("HEAD"), cancellable = true)
    private void hydra$skipTick(boolean paused, CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }

    @Inject(method = "play", at = @At("HEAD"), cancellable = true)
    private void hydra$mutePlay(SoundInstance sound, CallbackInfoReturnable<SoundEngine.PlayResult> cir) {
        if (Headless.active()) {
            cir.setReturnValue(SoundEngine.PlayResult.NOT_STARTED);
        }
    }

    @Inject(method = "playDelayed", at = @At("HEAD"), cancellable = true)
    private void hydra$muteDelayed(SoundInstance sound, int delay, CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }

    @Inject(method = "queueTickingSound", at = @At("HEAD"), cancellable = true)
    private void hydra$muteTicking(TickableSoundInstance sound, CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }
}
