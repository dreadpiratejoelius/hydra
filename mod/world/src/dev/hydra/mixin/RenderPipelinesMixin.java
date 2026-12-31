package dev.hydra.mixin;

import dev.hydra.Headless;
import java.util.List;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** For 26.2 and 26.3. {@link RenderPipelines264Mixin} does the same from 26.4 on. */
@Pseudo
@Mixin(targets = "net.minecraft.client.renderer.RenderPipelines")
abstract class RenderPipelinesMixin {
    /**
     * The game asks for these to compile every pipeline while loading. One that is missing is compiled when it is
     * first drawn with, so a hidden game can leave out the many it will not use. The method was split in two in 26.3.
     */
    @Inject(
            method = {"getStaticPipelines", "requiredPipelines", "optionalPipelines"},
            at = @At("HEAD"),
            cancellable = true)
    private static void hydra$compileWhenNeeded(CallbackInfoReturnable<List<?>> cir) {
        if (Headless.active()) {
            cir.setReturnValue(List.of());
        }
    }
}
