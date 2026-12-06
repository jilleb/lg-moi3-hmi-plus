import de.vw.mib.event.HMIEvent;
import de.vw.mib.event.TouchEvent;
import de.vw.mib.animation.control.AnimatedPropertiesAccessor;
import de.vw.mib.view.internal.LifeCycle;
import de.vw.mib.view.internal.tree.CloneData;
import de.vw.mib.viewmanager.internal.ViewHandler;
import de.vw.mib.widgets.models.CanvasModel;
import de.vw.mib.widgets.models.ViewModel;
import de.vw.mib.widgets.models.WidgetModel;
import generated.de.vw.mib.appui.smartphoneintegration.internal.view.Am__0;
import moi3.aawide.AaWide;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Proxy;
import java.util.HashMap;
import java.util.Map;

/** Offline behaviour test of the aa-wide module (c9) against the real .89 HMI classes. */
public class AaWideTest {
    static int failures;

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    /** Fake raw AA view handler with the two fields the module reads. */
    public static class FakeHandler {
        Object viewNodeController;
        LifeCycle lifeCycle = LifeCycle.INITIALIZED;
    }

    /** Fake raw bar view handler: getView() throws once destroyed, like the real HMI. */
    public static class FakeBar implements ViewHandler {
        LifeCycle lifeCycle = LifeCycle.INITIALIZED;
        final String name;
        final ViewModel view;
        FakeBar(String name, ViewModel view) { this.name = name; this.view = view; }
        public String getName() { return name; }
        public ViewModel getView() {
            if (lifeCycle == LifeCycle.DESTROYED)
                throw new IllegalStateException("Invalid life cycle in " + name + ". Expect at least CREATED but was DESTROYED.");
            return view;
        }
        public void create() {} public void setup() {} public void init(boolean b) {} public void activate() {}
        public void deactivate() {} public void deinit() {} public void teardown() {} public void destroy() {}
        public boolean consumeEvent(HMIEvent e) { return false; } public boolean consumeEvent(TouchEvent e) { return false; }
        public boolean isFastAccessible() { return false; }
        public AnimatedPropertiesAccessor getAnimatedPropertiesAccessor() { return null; }
    }

    static <T> T widget(final Class<T> type, final Map<String, Object> state) {
        InvocationHandler h = new InvocationHandler() {
            public Object invoke(Object proxy, java.lang.reflect.Method m, Object[] args) {
                String n = m.getName();
                if (n.startsWith("set_")) { state.put(n.substring(4), args[0]); return null; }
                if (n.equals("getChildren")) return state.get("children");
                if (n.startsWith("get_")) return state.get(n.substring(4));
                if (n.startsWith("is_")) return state.get(n.substring(3));
                if (n.equals("hashCode")) return System.identityHashCode(proxy);
                if (n.equals("equals")) return proxy == args[0];
                if (n.equals("toString")) return type.getSimpleName() + state;
                Class<?> r = m.getReturnType();
                return r == boolean.class ? Boolean.FALSE : r == int.class ? Integer.valueOf(0) : null;
            }
        };
        return type.cast(Proxy.newProxyInstance(AaWideTest.class.getClassLoader(), new Class<?>[]{type}, h));
    }

    static Map<String, Object> visible() {
        Map<String, Object> m = new HashMap<String, Object>();
        m.put("visible", Boolean.TRUE);
        m.put("x", Integer.valueOf(0));
        return m;
    }

    static boolean parked(Map<String, Object> m) {
        return Integer.valueOf(-4000).equals(m.get("x")) && Boolean.TRUE.equals(m.get("visible"));
    }

    static boolean home(Map<String, Object> m) {
        return Integer.valueOf(0).equals(m.get("x"));
    }

    public static void main(String[] args) {
        Map<String, Object> canvasState = new HashMap<String, Object>();
        canvasState.put("x", 200); canvasState.put("y", 4); canvasState.put("width", 1344); canvasState.put("height", 696);
        CanvasModel canvas = widget(CanvasModel.class, canvasState);
        Map<String, Object> other = new HashMap<String, Object>();
        other.put("x", 0); other.put("y", 0); other.put("width", 1560); other.put("height", 700);
        WidgetModel background = widget(ViewModel.class, other);
        Am__0 controller = new Am__0();
        controller.cloneMaster = new CloneData(new WidgetModel[]{background, background, canvas});
        FakeHandler aa = new FakeHandler();
        aa.viewNodeController = controller;

        Map<String, Object> climate = visible(), notReady = visible(), menu = visible(), popup = visible();
        FakeBar climateBar = new FakeBar("SEAT_CLIMATEBAR_2ZONES", widget(ViewModel.class, climate));
        FakeBar notReadyBar = new FakeBar("SEAT_CLIMATEBAR_NOT_READY", widget(ViewModel.class, notReady));
        FakeBar menuBar = new FakeBar("vSEATMenuBar", widget(ViewModel.class, menu));
        FakeBar popupBar = new FakeBar("PO_SEAT_MENU_BAR_SPEED_TOO_HIGH", widget(ViewModel.class, popup));
        Map<String, Object> status = visible(), tab = visible(), desktop = visible(), desktopTabbar = visible();
        desktopTabbar.put("x", -185); desktopTabbar.put("name", "Container_AppConnectDesktopTabbar");
        desktop.put("children", new WidgetModel[]{widget(de.vw.mib.widgets.models.ContainerModel.class, desktopTabbar)});
        FakeBar desktopView = new FakeBar("APPCONNECTDESKTOP_MAIN", widget(ViewModel.class, desktop));
        status.put("x", 0); status.put("y", 0); status.put("width", 1560); status.put("height", 76);
        status.put("alpha", 255); status.put("name", "vStatusBar");
        FakeBar statusBar = new FakeBar("vStatusBar", widget(ViewModel.class, status));
        FakeBar tabBar = new FakeBar("TABBAR_MAIN", widget(ViewModel.class, tab));

        System.out.println("== stream size requested from the phone");
        int h = AaWide.streamHeight(1344, 696), w = AaWide.streamWidth(1344, h);
        check(w == 1552 && h == 696, "skin full-screen 1344x696 -> 1552x696 (default position 8 px) = canvas size (car log path)");
        h = AaWide.streamHeight(1280, 640); w = AaWide.streamWidth(1280, h);
        check(w == 1280 && h == 574, "config 1280x640 -> 1280x574 (screen proportions)");
        h = AaWide.streamHeight(800, 480); w = AaWide.streamWidth(800, h);
        check(w == 800 && h == 480, "unexpected stock size left unchanged");
        check(AaWide.streamWidth(1344, 600) == 1344, "width untouched without a matching height call");

        System.out.println("== views created, AA not yet active");
        AaWide.observe(aa, "generated.de.vw.mib.appui.smartphoneintegration.internal.view", "Am@82247b");
        AaWide.observe(notReadyBar, "generated.de.vw.mib.appui.seatclimatebar.internal.view", "Scnr@8069c956");
        AaWide.observe(climateBar, "generated.de.vw.mib.appui.seatclimatebar.internal.view", "Sc2@8069c956");
        AaWide.observe(menuBar, "generated.de.vw.mib.appui.seatmenubar.internal.view", "Vsb@1");
        AaWide.observe(popupBar, "generated.de.vw.mib.appui.seatmenubar.internal.view", "Psmbsth@1");
        AaWide.observe(statusBar, "generated.de.vw.mib.appui.seatstatusbar.internal.view", "Vsb@2");
        AaWide.observe(tabBar, "generated.de.vw.mib.appui.tabbar.internal.view", "Tm@3");
        AaWide.observe(desktopView, "generated.de.vw.mib.appui.appconnectdesktop.internal.view", "Am@4");
        AaWide.tick();
        check(controller.setDimensionSoa5DataSource[2] == 1552 && controller.setDimensionSoa6DataSource[2] == 0
                && controller.setDimensionSoa4DataSource[2] == 696 && controller.setDimensionSoa7DataSource[2] == 4,
                "skin data sources patched (0,4 1552x696)");
        check(Integer.valueOf(200).equals(canvasState.get("x")), "canvas untouched while AA inactive");
        check(home(climate) && home(menu) && Boolean.TRUE.equals(climate.get("visible")), "bars in place while AA inactive");

        System.out.println("== AA view activated");
        aa.lifeCycle = LifeCycle.ACTIVATED;
        AaWide.tick();
        check(Integer.valueOf(0).equals(canvasState.get("x")) && Integer.valueOf(4).equals(canvasState.get("y"))
                && Integer.valueOf(1552).equals(canvasState.get("width")) && Integer.valueOf(696).equals(canvasState.get("height")),
                "canvas at 0,4 1552x696 (screen x 8..1560 inside the desktop at 8)");
        check(Integer.valueOf(1560).equals(other.get("width")), "non-canvas widgets untouched");
        check(parked(climate) && parked(notReady), "climate bar views parked off-screen, visibility untouched");
        check(parked(menu), "menu bar parked off-screen");
        check(home(popup) && Boolean.TRUE.equals(popup.get("visible")), "menu bar popup not observed / untouched");
        check(parked(status), "status bar (notification icon) parked off-screen");
        check(home(tab) && Boolean.TRUE.equals(tab.get("visible")), "other bars untouched");
        check(Integer.valueOf(-4000).equals(desktopTabbar.get("x")), "App Connect desktop tab bar strip parked");
        check(home(desktop), "App Connect desktop view itself untouched");

        System.out.println("== AA view left (car switched off: factory hid the menu bar for the clock screen)");
        menu.put("visible", Boolean.FALSE);
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();
        check(home(climate) && home(menu) && home(status), "bars back at their original x");
        check(Integer.valueOf(-185).equals(desktopTabbar.get("x")), "desktop tab bar back at x=-185");
        check(Boolean.FALSE.equals(menu.get("visible")), "factory-hidden menu bar stays hidden (clock screen bug)");
        check(Boolean.TRUE.equals(climate.get("visible")), "factory-visible bars stay visible");
        menu.put("visible", Boolean.TRUE);

        System.out.println("== HMI destroys a bar view, AA entered again (c1 car failure)");
        notReadyBar.lifeCycle = LifeCycle.DESTROYED;
        aa.lifeCycle = LifeCycle.ACTIVATED;
        canvasState.put("x", 200); canvasState.put("width", 1344);
        for (int i = 0; i < 5; i++) AaWide.tick();
        check(Integer.valueOf(0).equals(canvasState.get("x")), "still active: canvas widened");
        check(parked(climate) && parked(menu), "still active: bars parked");
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();
        aa.lifeCycle = LifeCycle.ACTIVATED;
        AaWide.tick();
        check(parked(climate), "third entry still works");
        check(AaWide.streamHeight(1344, 696) == 696 && AaWide.streamWidth(1344, 696) == 1552, "module not disabled");
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();

        System.out.println("== view recreated with new stock arrays");
        Am__0 second = new Am__0();
        second.cloneMaster = controller.cloneMaster;
        aa.viewNodeController = second;
        AaWide.tick();
        check(second.setDimensionSoa5DataSource[0] == 1552, "new controller patched");

        System.out.println("== position setting changed to 20 px, next Android Auto session");
        System.setProperty("moi3.aawide.shift", "20");
        check(AaWide.streamHeight(1344, 696) == 696 && AaWide.streamWidth(1344, 696) == 1540, "phone asked for 1540x696");
        aa.lifeCycle = LifeCycle.ACTIVATED;
        AaWide.tick();
        check(second.setDimensionSoa5DataSource[0] == 1540 && second.setDimensionSoa6DataSource[0] == 12,
                "our earlier values re-patched (12,4 1540x696), module not disabled");
        check(Integer.valueOf(12).equals(canvasState.get("x")) && Integer.valueOf(1540).equals(canvasState.get("width")),
                "canvas at screen x 20..1560");
        check(parked(climate) && parked(menu), "bars parked with the new position");
        System.setProperty("moi3.aawide.shift", "7");
        check(AaWide.streamWidth(1344, AaWide.streamHeight(1344, 696)) == 1552, "invalid setting -> default 8 px");
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();
        System.clearProperty("moi3.aawide.shift");

        System.out.println("== full screen switched off (Vehicle preferences), next Android Auto session");
        System.setProperty("moi3.aawide.enabled", "false");
        check(AaWide.streamHeight(1344, 696) == 696 && AaWide.streamWidth(1344, 696) == 1344, "phone asked for the stock 1344x696");
        aa.lifeCycle = LifeCycle.ACTIVATED;
        canvasState.put("x", 200); canvasState.put("width", 1344);
        AaWide.tick();
        AaWide.tick();
        check(second.setDimensionSoa5DataSource[0] == 1344 && second.setDimensionSoa6DataSource[2] == 200
                && second.setDimensionSoa4DataSource[0] == 700, "factory canvas values restored");
        check(Integer.valueOf(200).equals(canvasState.get("x")) && Integer.valueOf(1344).equals(canvasState.get("width")),
                "canvas left at the factory size");
        check(home(climate) && home(menu) && home(status), "bars stay in place");
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();
        System.out.println("== switched on again, next session");
        System.setProperty("moi3.aawide.enabled", "true");
        check(AaWide.streamWidth(1344, AaWide.streamHeight(1344, 696)) == 1552, "phone asked for 1552x696 again");
        aa.lifeCycle = LifeCycle.ACTIVATED;
        AaWide.tick();
        check(second.setDimensionSoa5DataSource[0] == 1552 && Integer.valueOf(0).equals(canvasState.get("x")),
                "full screen again");
        check(parked(climate) && parked(menu), "bars parked again");
        aa.lifeCycle = LifeCycle.INITIALIZED;
        AaWide.tick();
        System.clearProperty("moi3.aawide.enabled");

        System.out.println("== unexpected skin values -> module stays inactive");
        Am__0 odd = new Am__0();
        odd.setDimensionSoa5DataSource = new int[]{1200, 1200, 1200};
        odd.cloneMaster = controller.cloneMaster;
        aa.viewNodeController = odd;
        canvasState.put("x", 200); canvasState.put("width", 1344);
        aa.lifeCycle = LifeCycle.ACTIVATED;
        AaWide.tick();
        AaWide.tick();
        check(odd.setDimensionSoa5DataSource[0] == 1200, "unknown skin values not modified");
        check(Integer.valueOf(200).equals(canvasState.get("x")), "canvas left alone on unknown skin");
        check(home(climate), "bars in place when inactive");
        check(AaWide.streamHeight(1344, 696) == 696 && AaWide.streamWidth(1344, 696) == 1344, "phone gets stock size once disabled");

        System.out.println("\nRESULT: " + (failures == 0 ? "ALL PASSED" : failures + " FAILED"));
        System.exit(failures == 0 ? 0 : 1);
    }
}
