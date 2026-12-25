package com.godless;

import java.util.ArrayDeque;
import java.util.Properties;

/** No Minecraft imports: compiled and tested on its own (mod/test/CoreTest.java). */
public final class Core {
    private Core() {}

    public enum Module {
        FPS("FPS", true, 4, 4),
        CPS("CPS", true, 4, 18),
        KEYS("Keystrokes", true, 4, 36),
        COORDS("Coordinates", true, 4, 104),
        SPEED("Speed", false, 4, 118),
        PING("Ping", false, 4, 132),
        CLOCK("Clock", false, 4, 146),
        MEMORY("Memory", false, 4, 160),
        ARMOR("Armor durability", true, 4, 176);

        public final String title;
        final boolean defaultOn;
        final int defaultX, defaultY;
        public boolean on;
        public int x, y;

        Module(String title, boolean on, int x, int y) {
            this.title = title;
            this.defaultOn = on;
            this.defaultX = x;
            this.defaultY = y;
            reset();
        }

        public void reset() { on = defaultOn; x = defaultX; y = defaultY; }
    }

    /** Clicks during the last second. */
    public static final class Cps {
        private final ArrayDeque<Long> times = new ArrayDeque<>();
        private boolean was;

        public void sample(boolean down, long nowMs) {
            if (down && !was) times.add(nowMs);
            was = down;
            while (!times.isEmpty() && nowMs - times.peekFirst() >= 1000) times.removeFirst();
        }

        public int value() { return times.size(); }
    }

    public static int clamp(int v, int size, int screen) { return Math.max(0, Math.min(v, screen - size)); }

    public static void load(Properties p) {
        for (Module m : Module.values()) {
            m.reset();
            m.on = Boolean.parseBoolean(p.getProperty(m.name() + ".on", String.valueOf(m.on)));
            m.x = number(p.getProperty(m.name() + ".x"), m.x);
            m.y = number(p.getProperty(m.name() + ".y"), m.y);
        }
    }

    public static Properties save() {
        Properties p = new Properties();
        for (Module m : Module.values()) {
            p.setProperty(m.name() + ".on", String.valueOf(m.on));
            p.setProperty(m.name() + ".x", String.valueOf(m.x));
            p.setProperty(m.name() + ".y", String.valueOf(m.y));
        }
        return p;
    }

    private static int number(String s, int fallback) {
        if (s == null) return fallback;
        try { return Integer.parseInt(s.trim()); } catch (NumberFormatException e) { return fallback; }
    }
}
