package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.class_1041;
import org.lwjgl.glfw.GLFW;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(class_1041.class)
abstract class WindowMixin {
    private static final int GLFW_VISIBLE = 0x20004;

    @Inject(method = "<init>", remap = false, at = @At(value = "INVOKE", shift = At.Shift.AFTER, remap = false,
            target = "Lorg/lwjgl/glfw/GLFW;glfwDefaultWindowHints()V"))
    private void hydra$startHidden(CallbackInfo ci) {
        if (Headless.active()) {
            GLFW.glfwWindowHint(GLFW_VISIBLE, 0);
        }
    }
}
