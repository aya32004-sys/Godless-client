package com.godless;

import com.godless.Core.Module;
import com.mojang.blaze3d.platform.InputConstants;
import java.util.Random;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.input.MouseButtonEvent;
import net.minecraft.network.chat.Component;

/** Black and white menu: toggle modules on the right, drag HUD elements anywhere else. */
final class MenuScreen extends Screen {
    private static final int WHITE = 0xFFFFFFFF, BLACK = 0xFF000000, ROW = 18, PANEL = 150;
    private static final int[][] EDGES = {
            {0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3}, {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7}};

    private final Hud hud;
    private final float[][] nodes = new float[24][4];   // x, y (0..1), vx, vy
    private Module dragged;
    private int grabX, grabY;
    private double mouseX = -1, mouseY = -1;

    MenuScreen(Hud hud) {
        super(Component.literal("Godless"));
        this.hud = hud;
        Random r = new Random(7);
        for (float[] n : nodes) {
            n[0] = r.nextFloat();
            n[1] = r.nextFloat();
            n[2] = (r.nextFloat() - .5f) * .03f;
            n[3] = (r.nextFloat() - .5f) * .03f;
        }
    }

    @Override
    public boolean isPauseScreen() { return false; }

    @Override
    public void onClose() {
        GodlessMod.save();
        super.onClose();
    }

    private int panelX() { return width - PANEL - 8; }
    private int rowY(int i) { return 30 + i * ROW; }

    @Override
    public void extractBackground(GuiGraphicsExtractor g) {
        g.fill(0, 0, width, height, 0xD8000000);
        float t = (System.currentTimeMillis() % 3_600_000L) / 1000f;
        int[][] at = new int[nodes.length][2];
        for (int i = 0; i < nodes.length; i++) {
            at[i][0] = (int) (bounce(nodes[i][0] + nodes[i][2] * t) * width);
            at[i][1] = (int) (bounce(nodes[i][1] + nodes[i][3] * t) * height);
        }
        for (int i = 0; i < nodes.length; i++) {
            for (int j = i + 1; j < nodes.length; j++) {
                int dx = at[i][0] - at[j][0], dy = at[i][1] - at[j][1];
                if (dx * dx + dy * dy < 80 * 80) line(g, at[i][0], at[i][1], at[j][0], at[j][1], 0x30FFFFFF);
            }
            if (i % 4 == 0) cube(g, at[i][0], at[i][1], 9, t * .5f + i);
            else g.fill(at[i][0] - 1, at[i][1] - 1, at[i][0] + 1, at[i][1] + 1, 0x80FFFFFF);
        }
    }

    private static float bounce(float v) {
        float m = v % 2f;
        if (m < 0) m += 2f;
        return m > 1f ? 2f - m : m;
    }

    private static void line(GuiGraphicsExtractor g, int x0, int y0, int x1, int y1, int color) {
        int steps = Math.max(1, Math.max(Math.abs(x1 - x0), Math.abs(y1 - y0)) / 2);
        for (int s = 0; s <= steps; s++) {
            int x = x0 + (x1 - x0) * s / steps, y = y0 + (y1 - y0) * s / steps;
            g.fill(x, y, x + 1, y + 1, color);
        }
    }

    private static void cube(GuiGraphicsExtractor g, int cx, int cy, float size, float angle) {
        int[][] p = new int[8][2];
        float ca = (float) Math.cos(angle), sa = (float) Math.sin(angle);
        float cb = (float) Math.cos(angle * .6f), sb = (float) Math.sin(angle * .6f);
        for (int i = 0; i < 8; i++) {
            float x = (i & 1) == 0 ? -1 : 1, y = (i & 2) == 0 ? -1 : 1, z = (i & 4) == 0 ? -1 : 1;
            float rx = x * ca - z * sa, rz = x * sa + z * ca, ry = y * cb - rz * sb;
            float k = size * 4 / (4 + y * sb + rz * cb);
            p[i][0] = cx + Math.round(rx * k);
            p[i][1] = cy + Math.round(ry * k);
        }
        for (int[] e : EDGES) line(g, p[e[0]][0], p[e[0]][1], p[e[1]][0], p[e[1]][1], 0x70FFFFFF);
    }

    @Override
    public void extractRenderState(GuiGraphicsExtractor g) {
        hud.draw(g, true);
        int x = panelX();
        Module[] all = Module.values();
        g.fill(x, 8, x + PANEL, rowY(all.length) + 22, BLACK);
        g.outline(x, 8, PANEL, rowY(all.length) + 14, WHITE);
        g.text(font, "G O D L E S S", x + 8, 15, WHITE, false);
        for (int i = 0; i < all.length; i++) {
            int y = rowY(i);
            if (over(x, y, PANEL, ROW)) g.fill(x + 1, y, x + PANEL - 1, y + ROW, 0xFF222222);
            g.text(font, all[i].title, x + 8, y + 5, WHITE, false);
            g.outline(x + PANEL - 20, y + 4, 10, 10, WHITE);
            if (all[i].on) g.fill(x + PANEL - 18, y + 6, x + PANEL - 12, y + 12, WHITE);
        }
        g.text(font, "Reset positions", x + 8, rowY(all.length) + 7, 0xFFAAAAAA, false);
        g.text(font, "Drag boxes to move. Esc saves.", 8, height - 14, 0xFFAAAAAA, false);
    }

    private boolean over(int x, int y, int w, int h) {
        return mouseX >= x && mouseX < x + w && mouseY >= y && mouseY < y + h;
    }

    @Override
    public void mouseMoved(double x, double y) {
        mouseX = x;
        mouseY = y;
    }

    @Override
    public boolean mouseClicked(MouseButtonEvent event, boolean doubleClick) {
        if (event.button() != InputConstants.MOUSE_BUTTON_LEFT) return super.mouseClicked(event, doubleClick);
        mouseX = event.x();
        mouseY = event.y();
        int x = panelX();
        Module[] all = Module.values();
        for (int i = 0; i < all.length; i++)
            if (over(x, rowY(i), PANEL, ROW)) {
                all[i].on = !all[i].on;
                return true;
            }
        if (over(x, rowY(all.length), PANEL, ROW)) {
            for (Module m : all) {
                boolean on = m.on;
                m.reset();
                m.on = on;
            }
            return true;
        }
        for (Module m : all) {
            int w = hud.width(m), h = hud.height(m);
            int mx = Core.clamp(m.x, w, width), my = Core.clamp(m.y, h, height);
            if (m.on && over(mx, my, w, h)) {
                dragged = m;
                grabX = (int) mouseX - mx;
                grabY = (int) mouseY - my;
                return true;
            }
        }
        return super.mouseClicked(event, doubleClick);
    }

    @Override
    public boolean mouseDragged(MouseButtonEvent event, double dx, double dy) {
        if (dragged == null) return super.mouseDragged(event, dx, dy);
        mouseX = event.x();
        mouseY = event.y();
        dragged.x = Core.clamp((int) mouseX - grabX, hud.width(dragged), width);
        dragged.y = Core.clamp((int) mouseY - grabY, hud.height(dragged), height);
        return true;
    }

    @Override
    public boolean mouseReleased(MouseButtonEvent event) {
        dragged = null;
        return super.mouseReleased(event);
    }
}
