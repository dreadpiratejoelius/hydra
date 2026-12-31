package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.client.Minecraft;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Minecraft.class)
abstract class MinecraftMixin {
    @Inject(method = "renderFrame", at = @At("HEAD"), cancellable = true)
    private void hydra$skipHiddenFrames(boolean advanceGameTime, CallbackInfo ci) {
        if (Headless.skipFrame((Minecraft) (Object) this)) {
            ci.cancel();
        }
    }

    /** A hidden window never has focus, which would otherwise open the pause menu. */
    @Inject(method = "pauseIfInactive", at = @At("HEAD"), cancellable = true)
    private void hydra$neverPauseHidden(CallbackInfo ci) {
        if (Headless.active()) {
            ci.cancel();
        }
    }
}
