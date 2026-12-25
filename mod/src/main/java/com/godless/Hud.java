package com.godless;

import com.godless.Core.Module;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.multiplayer.PlayerInfo;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.world.entity.EquipmentSlot;
import net.minecraft.world.item.ItemStack;

/** Draws the modules. Text is rebuilt once per tick, not once per frame. */
final class Hud {
    private static final int BG = 0xC0000000, FG = 0xFFFFFFFF, KEY = 20;
    private static final DateTimeFormatter TIME = DateTimeFormatter.ofPattern("HH:mm");
    private static final EquipmentSlot[] ARMOR = {
            EquipmentSlot.HEAD, EquipmentSlot.CHEST, EquipmentSlot.LEGS, EquipmentSlot.FEET};

    private final Core.Cps left = new Core.Cps(), right = new Core.Cps();
    private final String[] text = new String[Module.values().length];

    void tick(Minecraft mc) {
        LocalPlayer p = mc.player;
        if (p == null) return;
        set(Module.FPS, "FPS " + mc.getFps());
        set(Module.COORDS, String.format("XYZ %.1f %.1f %.1f  %s", p.getX(), p.getY(), p.getZ(), p.getDirection().getName()));
        double dx = p.getX() - p.xo, dz = p.getZ() - p.zo;
        set(Module.SPEED, String.format("%.2f b/s", Math.sqrt(dx * dx + dz * dz) * 20));
        PlayerInfo info = mc.getConnection() == null ? null : mc.getConnection().getPlayerInfo(p.getUUID());
        set(Module.PING, info == null ? "Ping -" : "Ping " + info.getLatency() + " ms");
        set(Module.CLOCK, LocalTime.now().format(TIME));
        Runtime r = Runtime.getRuntime();
        set(Module.MEMORY, "Mem " + ((r.totalMemory() - r.freeMemory()) >> 20) + " / " + (r.maxMemory() >> 20) + " MB");
        StringBuilder armor = new StringBuilder();
        for (EquipmentSlot slot : ARMOR) {
            ItemStack s = p.getItemBySlot(slot);
            if (s.isEmpty() || !s.isDamageableItem()) continue;
            armor.append(armor.length() == 0 ? "Armor " : " | ").append(s.getMaxDamage() - s.getDamageValue());
        }
        set(Module.ARMOR, armor.length() == 0 ? "Armor -" : armor.toString());
    }

    private void set(Module m, String s) { text[m.ordinal()] = s; }

    int width(Module m) {
        return m == Module.KEYS ? KEY * 3 + 4 : Minecraft.getInstance().font.width(label(m)) + 6;
    }

    int height(Module m) { return m == Module.KEYS ? KEY * 3 + 4 : 12; }

    private String label(Module m) {
        if (m == Module.CPS) return "CPS " + left.value() + " | " + right.value();
        String s = text[m.ordinal()];
        return s == null ? m.title : s;
    }

    void draw(GuiGraphicsExtractor g, boolean editing) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null) return;
        long now = System.currentTimeMillis();
        left.sample(mc.options.keyAttack.isDown(), now);
        right.sample(mc.options.keyUse.isDown(), now);
        for (Module m : Module.values()) {
            if (!m.on) continue;
            int w = width(m), h = height(m);
            int x = Core.clamp(m.x, w, g.guiWidth()), y = Core.clamp(m.y, h, g.guiHeight());
            if (m == Module.KEYS) {
                key(g, mc, x + KEY + 2, y, KEY, "W", mc.options.keyUp.isDown());
                key(g, mc, x, y + KEY + 2, KEY, "A", mc.options.keyLeft.isDown());
                key(g, mc, x + KEY + 2, y + KEY + 2, KEY, "S", mc.options.keyDown.isDown());
                key(g, mc, x + 2 * (KEY + 2), y + KEY + 2, KEY, "D", mc.options.keyRight.isDown());
                key(g, mc, x, y + 2 * (KEY + 2), KEY * 3 + 4, "SPACE", mc.options.keyJump.isDown());
            } else {
                g.fill(x, y, x + w, y + h, BG);
                g.text(mc.font, label(m), x + 3, y + 2, FG, false);
            }
            if (editing) g.outline(x, y, w, h, FG);
        }
    }

    private void key(GuiGraphicsExtractor g, Minecraft mc, int x, int y, int w, String name, boolean down) {
        g.fill(x, y, x + w, y + KEY, down ? FG : BG);
        g.text(mc.font, name, x + (w - mc.font.width(name)) / 2, y + 6, down ? 0xFF000000 : FG, false);
    }
}
