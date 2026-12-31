package dev.hydra.mixin;

import dev.hydra.MenuBackground;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.CubeMap;
import net.minecraft.client.renderer.texture.TextureManager;
import net.minecraft.resources.Identifier;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(CubeMap.class)
abstract class CubeMapMixin {
    @Shadow @Final private Identifier location;

    @Shadow
    public abstract void registerTextures(TextureManager textures);

    @Inject(method = "registerTextures", at = @At("HEAD"))
    private void hydra$registered(CallbackInfo ci) {
        MenuBackground.registered(location);
    }

    @Inject(method = "render", at = @At("HEAD"))
    private void hydra$restore(CallbackInfo ci) {
        MenuBackground.restore(location, () -> registerTextures(Minecraft.getInstance().getTextureManager()));
    }
}
