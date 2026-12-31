package dev.hydra;

import java.io.IOException;
import java.nio.file.Path;
import java.util.function.Consumer;

/** Reads what the game has drawn. */
final class Camera {
    interface Image {
        void writeAndClose(Path file) throws IOException;
    }

    private Camera() {}

    /** Nothing is freed while hidden in these versions, so there is nothing to wait for. */
    static boolean settled() {
        return true;
    }

    static void take(Consumer<Image> then) {
        Versioned.screenshot(image -> then.accept(file -> Versioned.writeAndClose(image, file)));
    }
}
