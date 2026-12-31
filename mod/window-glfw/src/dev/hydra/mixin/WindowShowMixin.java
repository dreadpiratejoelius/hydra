package dev.hydra.mixin;

import dev.hydra.Headless;
import net.minecraft.client.Minecraft;
import org.lwjgl.glfw.GLFW;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Redirect;

@Mixin(Minecraft.class)
abstract class WindowShowMixin {
    /** 26.2 shows its window by hand once it is set up. 26.1 does not, so finding nothing is fine. */
    @Redirect(method = "<init>", require = 0, at = @At(value = "INVOKE", target = "Lorg/lwjgl/glfw/GLFW;glfwShowWindow(J)V"))
    private void hydra$stayHidden(long window) {
        if (!Headless.active()) {
            GLFW.glfwShowWindow(window);
        }
    }
}
