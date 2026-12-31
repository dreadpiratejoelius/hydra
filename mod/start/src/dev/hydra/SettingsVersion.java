package dev.hydra;

import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.Reader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.entrypoint.PreLaunchEntrypoint;

/**
 * Settings the launcher wrote for a new instance have no version, so the game would take them for ancient ones and
 * convert some of them away. This adds the version of the running game before it reads them.
 */
public final class SettingsVersion implements PreLaunchEntrypoint {
    @Override
    @SuppressWarnings("deprecation") // The replacement for new JsonParser() is not in the Gson of older versions.
    public void onPreLaunch() {
        Path options = FabricLoader.getInstance().getGameDir().resolve("options.txt");
        if (!Boolean.getBoolean("hydra.managed") || !Files.exists(options)) {
            return;
        }
        try (InputStream in = SettingsVersion.class.getResourceAsStream("/version.json")) {
            List<String> lines = new ArrayList<>(Files.readAllLines(options, StandardCharsets.UTF_8));
            if (in == null || lines.stream().anyMatch(line -> line.startsWith("version:"))) {
                return;
            }
            Reader reader = new InputStreamReader(in, StandardCharsets.UTF_8);
            JsonObject game = new JsonParser().parse(reader).getAsJsonObject();
            lines.add(0, "version:" + game.get("world_version").getAsInt());
            Files.write(options, lines, StandardCharsets.UTF_8);
        } catch (IOException | RuntimeException e) {
            System.err.println("[Hydra] Could not mark the version of the settings: " + e);
        }
    }
}
