package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.class_1140;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(class_1140.class)
abstract class SoundEngineMixin {
    /** SoundEngine.loadLibrary. Hidden games never open the audio device; showing the window opens it. */
    @Inject(method = "method_4846", at = @At("HEAD"), cancellable = true, remap = false)
    private void hydra$noDeviceWhileHidden(CallbackInfo ci) {
        Headless.soundEngineCreated((class_1140) (Object) this);
        if (Headless.active()) {
            ci.cancel();
        }
    }
}
