package dev.hydra;

import java.io.IOException;
import java.nio.file.Path;
import java.util.function.Consumer;
import net.minecraft.client.Minecraft;
import net.minecraft.client.Screenshot;

/** Reads what the game has drawn. */
final class Camera {
    interface Image {
        void writeAndClose(Path file) throws IOException;
    }

    private Camera() {}

    static boolean settled() {
        return World.complete(Minecraft.getInstance());
    }

    static void take(Consumer<Image> then) {
        Screenshot.takeScreenshot(World.target(Minecraft.getInstance()), image -> then.accept(file -> {
            try (image) {
                image.writeToFile(file);
            }
        }));
    }
}
