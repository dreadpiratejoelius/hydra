package dev.hydra.mixin;

import dev.hydra.Headless;
import dev.hydra.Picture;
import net.minecraft.class_757;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyVariable;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(class_757.class)
abstract class GameRendererMixin {
    /** GameRenderer.render. Its parameters changed in 1.21, so they are left out here. */
    @Inject(method = "method_3192", at = @At("HEAD"), cancellable = true, remap = false)
    private void hydra$skipHiddenFrames(CallbackInfo ci) {
        if (Headless.skipFrame()) {
            ci.cancel();
        }
    }

    @Inject(method = "method_3192", at = @At("RETURN"), remap = false)
    private void hydra$frameDrawn(CallbackInfo ci) {
        Picture.frameDrawn();
    }

    /** The first boolean says whether to draw the world, in every version. */
    @ModifyVariable(method = "method_3192", at = @At("HEAD"), argsOnly = true, ordinal = 0, remap = false)
    private boolean hydra$noWorldBeforeLoaded(boolean drawWorld) {
        return drawWorld && Headless.canDrawWorld();
    }
}
