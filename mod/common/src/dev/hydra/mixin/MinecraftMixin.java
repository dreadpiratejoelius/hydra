package dev.hydra.mixin;

import dev.hydra.Headless;
import dev.hydra.Picture;
import net.minecraft.client.Minecraft;
import net.minecraft.util.Util;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Minecraft.class)
abstract class MinecraftMixin {
    @Shadow private long lastActiveTime;

    @Inject(method = "renderFrame", at = @At("HEAD"), cancellable = true)
    private void hydra$skipHiddenFrames(boolean advanceGameTime, CallbackInfo ci) {
        if (Headless.skipFrame((Minecraft) (Object) this)) {
            ci.cancel();
        }
    }

    @Inject(method = "renderFrame", at = @At("RETURN"))
    private void hydra$frameDrawn(boolean advanceGameTime, CallbackInfo ci) {
        Picture.frameDrawn();
    }

    @Inject(method = "pauseIfInactive", at = @At("HEAD"), cancellable = true)
    private void hydra$ignoreFocusLoss(CallbackInfo ci) {
        if (Headless.ignoreFocusLoss((Minecraft) (Object) this)) {
            lastActiveTime = Util.getMillis();
            ci.cancel();
        }
    }
}
