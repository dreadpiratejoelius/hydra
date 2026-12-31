package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.class_310;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(class_310.class)
abstract class MinecraftMixin {
    /** Minecraft.pauseGame; it had another name in 1.14. */
    @Inject(method = {"method_20539", "method_16889"}, at = @At("HEAD"), cancellable = true, remap = false)
    private void hydra$ignoreFocusLoss(CallbackInfo ci) {
        if (Headless.ignoreFocusLoss()) {
            ci.cancel();
        }
    }
}
