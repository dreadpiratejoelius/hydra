package dev.hydra.mixin;

import dev.hydra.Headless;
import java.util.stream.Stream;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** {@link RenderPipelinesMixin} for 26.4, which moved the class and its lists. */
@Pseudo
@Mixin(targets = "net.minecraft.client.renderer.pipeline.RenderPipelines")
abstract class RenderPipelines264Mixin {
    @Inject(
            method = {"staticPipelinesToPrecompile", "dynamicPipelinesToPrecompile"},
            at = @At("HEAD"),
            cancellable = true)
    private static void hydra$compileWhenNeeded(CallbackInfoReturnable<Stream<?>> cir) {
        if (Headless.active()) {
            cir.setReturnValue(Stream.empty());
        }
    }
}
