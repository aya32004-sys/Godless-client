package com.godless;

import com.mojang.blaze3d.platform.InputConstants;
import java.io.IOException;
import java.io.Reader;
import java.io.Writer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.keymapping.v1.KeyMappingHelper;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.fabricmc.fabric.api.client.rendering.v1.hud.VanillaHudElements;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.KeyMapping;
import net.minecraft.resources.Identifier;

public final class GodlessMod implements ClientModInitializer {
    private static Path config() { return FabricLoader.getInstance().getConfigDir().resolve("godless.properties"); }

    static void save() {
        try (Writer w = Files.newBufferedWriter(config())) {
            Core.save().store(w, "Godless HUD");
        } catch (IOException e) {
            System.err.println("[Godless] cannot save config: " + e);
        }
    }

    private static Identifier id(String path) { return Identifier.fromNamespaceAndPath("godless", path); }

    @Override
    public void onInitializeClient() {
        if (Files.exists(config())) {
            Properties p = new Properties();
            try (Reader r = Files.newBufferedReader(config())) {
                p.load(r);
                Core.load(p);
            } catch (IOException | IllegalArgumentException e) {
                System.err.println("[Godless] cannot read config: " + e);
            }
        }

        Hud hud = new Hud();
        HudElementRegistry.attachElementBefore(VanillaHudElements.CHAT, id("hud"), graphics -> hud.draw(graphics, false));

        KeyMapping menu = KeyMappingHelper.registerKeyMapping(new KeyMapping(
                "key.godless.menu", InputConstants.KEY_RSHIFT, KeyMapping.Category.register(id("main"))));

        ClientTickEvents.END_CLIENT_TICK.register(client -> {
            hud.tick(client);
            while (menu.consumeClick()) client.gui.setScreen(new MenuScreen(hud));
        });
    }
}
