import com.godless.Core;
import com.godless.Core.Module;
import java.util.Properties;

public class CoreTest {
    static void check(boolean b, String what) { if (!b) throw new AssertionError(what); }

    public static void main(String[] args) {
        Core.Cps c = new Core.Cps();
        c.sample(true, 0); c.sample(true, 10); c.sample(false, 20); c.sample(true, 30);
        check(c.value() == 2, "held button counts once");
        c.sample(false, 1000);
        check(c.value() == 1, "old click expires");
        check(Core.clamp(-5, 10, 100) == 0 && Core.clamp(99, 10, 100) == 90 && Core.clamp(5, 200, 100) == 0, "clamp");

        Module.FPS.on = false; Module.FPS.x = 77;
        Properties p = Core.save();
        Module.FPS.reset();
        Core.load(p);
        check(!Module.FPS.on && Module.FPS.x == 77, "round trip");
        p.setProperty("FPS.x", "junk");
        Core.load(p);
        check(Module.FPS.x == 4, "bad number falls back");
        Core.load(new Properties());
        check(Module.FPS.on && Module.FPS.x == 4, "defaults");
        System.out.println("ALL MOD CORE TESTS PASSED");
    }
}
