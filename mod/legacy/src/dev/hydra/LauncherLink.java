package dev.hydra;

import com.google.gson.JsonObject;
import java.io.BufferedReader;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.io.UnsupportedEncodingException;
import java.nio.charset.StandardCharsets;
import net.minecraft.class_310;
import net.minecraft.class_437;

/**
 * Talks to the launcher over this process's own stdin and stdout: one command per line in, one
 * {@code @hydra {json}} status line per second out. Only the process that started the game can reach it.
 */
final class LauncherLink {
    private static final long STATUS_INTERVAL_MILLIS = 1000L;

    /** The raw stream: Minecraft replaces System.out with one that adds log prefixes. */
    private static final PrintStream OUT = rawOutput();

    private LauncherLink() {}

    static void start() {
        startThread("Hydra commands", LauncherLink::readCommands);
        startThread("Hydra status", LauncherLink::reportStatus);
    }

    static boolean inWorld(class_310 client) {
        return client.field_1687 != null && client.field_1724 != null && client.method_18506() == null
                && !isConnecting(client.field_1755);
    }

    /** ConnectScreen, ReceivingLevelScreen (to 1.21.8) and LevelLoadingScreen. */
    private static boolean isConnecting(class_437 screen) {
        return Versioned.isScreen(screen, "class_412", "class_434", "class_3928");
    }

    private static void readCommands() {
        try (BufferedReader in = new BufferedReader(
                new InputStreamReader(new FileInputStream(FileDescriptor.in), StandardCharsets.UTF_8))) {
            for (String line; (line = in.readLine()) != null; ) {
                String command = line.trim();
                class_310 client = class_310.method_1551();
                Versioned.runOnGameThread(client, () -> run(client, command));
            }
        } catch (IOException e) {
            System.err.println("[Hydra] Lost the launcher connection: " + e);
        }
        // End of input means the launcher is gone. Leave cleanly rather than run unseen forever.
        class_310 client = class_310.method_1551();
        Versioned.runOnGameThread(client, client::method_1592);
    }

    private static void run(class_310 client, String command) {
        switch (command) {
            case "show":
                Headless.show(client);
                break;
            case "hide":
                Headless.hide(client);
                break;
            case "picture":
                Headless.takePicture(client);
                break;
            case "stop":
                client.method_1592();
                break;
            default:
                System.err.println("[Hydra] Unknown launcher command: " + command);
        }
        report(client);
    }

    /** @param json one line; any thread may send */
    static void send(String json) {
        OUT.println("@hydra " + json);
    }

    private static void reportStatus() {
        try {
            while (true) {
                class_310 client = class_310.method_1551();
                if (client != null) {
                    Versioned.runOnGameThread(client, () -> report(client));
                }
                Thread.sleep(STATUS_INTERVAL_MILLIS);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    private static void report(class_310 client) {
        JsonObject status = new JsonObject();
        class_437 screen = client.field_1755;
        status.addProperty("visible", !Headless.active());
        if (client.method_18506() != null) {
            status.addProperty("state", "loading");
        } else if (Versioned.isScreen(screen, "class_419")) {
            status.addProperty("state", "disconnected");
            status.addProperty("reason", Versioned.disconnectReason(screen).replace('\n', ' '));
        } else if (isConnecting(screen)) {
            status.addProperty("state", "connecting");
        } else if (inWorld(client)) {
            status.addProperty("state", "in_world");
            status.addProperty("health", client.field_1724.method_6032());
            status.addProperty("x", Versioned.position(client.field_1724, 0));
            status.addProperty("y", Versioned.position(client.field_1724, 1));
            status.addProperty("z", Versioned.position(client.field_1724, 2));
        } else {
            status.addProperty("state", "menu");
        }
        send(status.toString());
    }

    private static void startThread(String name, Runnable task) {
        Thread thread = new Thread(task, name);
        thread.setDaemon(true);
        thread.start();
    }

    private static PrintStream rawOutput() {
        try {
            return new PrintStream(new FileOutputStream(FileDescriptor.out), true, "UTF-8");
        } catch (UnsupportedEncodingException e) {
            throw new IllegalStateException(e); // Every Java has UTF-8.
        }
    }
}
