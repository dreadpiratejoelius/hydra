package dev.hydra.mixin;

import dev.hydra.Headless;
import java.util.concurrent.Executor;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyVariable;

@Mixin(targets = "com.mojang.datafixers.DataFixerBuilder", remap = false)
abstract class DataFixerBuilderMixin {
    /**
     * Up to 1.19.3 the game prepares every rule for upgrading old worlds at startup, which keeps half the processor
     * busy for a minute. The rules are also made on demand, so drop the tasks that prepare them. Later versions only
     * prepare a few and have no such method.
     */
    @ModifyVariable(method = {"build(Ljava/util/concurrent/Executor;)Lcom/mojang/datafixers/DataFixer;",
            "buildOptimized(Ljava/util/concurrent/Executor;)Lcom/mojang/datafixers/DataFixer;"},
            at = @At("HEAD"), argsOnly = true, require = 0, remap = false)
    private Executor hydra$prepareOnDemand(Executor executor) {
        return Headless.MANAGED ? task -> {} : executor;
    }
}
