package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.client.sounds.SoundEngine;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(SoundEngine.class)
abstract class SoundEngineMixin {
    /** Hidden games never open the audio device. {@link Headless#show} opens it. */
    @Inject(method = "loadLibrary", at = @At("HEAD"), cancellable = true)
    private void hydra$noDeviceWhileHidden(CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }
}
