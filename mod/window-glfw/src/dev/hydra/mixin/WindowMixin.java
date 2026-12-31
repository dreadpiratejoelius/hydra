package dev.hydra.mixin;

import com.mojang.blaze3d.platform.Window;
import dev.hydra.Headless;
import org.lwjgl.glfw.GLFW;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(Window.class)
abstract class WindowMixin {
    private static final int GLFW_VISIBLE = 0x20004;

    /** Runs once per graphics backend the game tries, after the backend has set its own hints. */
    @Inject(method = "createGlfwWindow", at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/glfw/GLFW;glfwCreateWindow(IILjava/lang/CharSequence;JJ)J"))
    private static void hydra$startHidden(CallbackInfoReturnable<Long> cir) {
        if (Headless.active()) {
            GLFW.glfwWindowHint(GLFW_VISIBLE, 0);
        }
    }
}
