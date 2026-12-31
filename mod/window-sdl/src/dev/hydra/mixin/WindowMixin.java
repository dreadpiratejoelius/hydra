package dev.hydra.mixin;

import com.mojang.blaze3d.platform.Window;
import dev.hydra.Headless;
import net.minecraft.client.Minecraft;
import org.lwjgl.sdl.SDLVideo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyArg;
import org.spongepowered.asm.mixin.injection.Redirect;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Window.class)
abstract class WindowMixin {
    @ModifyArg(method = "createWindow", index = 3, at = @At(value = "INVOKE",
            target = "Lcom/mojang/renderpearl/api/device/GpuBackend;createWindow(Ljava/lang/String;IIJ)J"))
    private long hydra$startHidden(long flags) {
        return Headless.active() ? flags | SDLVideo.SDL_WINDOW_HIDDEN : flags;
    }

    /** From 26.4 the game creates its window hidden and shows it here once it is set up. 26.3 has no such step. */
    @Redirect(method = "show", require = 0, at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/sdl/SDLVideo;SDL_ShowWindow(J)Z"))
    private boolean hydra$stayHidden(long window) {
        return Headless.active() || SDLVideo.SDL_ShowWindow(window);
    }

    /** Closing a managed window sends the account back to the background; the launcher's Stop button quits. */
    @Inject(method = "requestClose", at = @At("HEAD"), cancellable = true)
    private void hydra$closeMeansHide(CallbackInfo ci) {
        if (Headless.MANAGED) {
            Headless.hide(Minecraft.getInstance());
            ci.cancel();
        }
    }
}
