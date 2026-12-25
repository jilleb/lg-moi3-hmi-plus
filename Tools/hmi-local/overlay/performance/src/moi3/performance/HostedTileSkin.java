package moi3.performance;

import com.lge.mib3oi.dsi.base.ServiceManager;
import de.vw.mib.configuration.ConfigurationManager;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.util.HashMap;
import java.util.Map;
import java.util.Properties;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.osgi.framework.ServiceReference;

/** Active factory skin and its build-verified bindings for the shared tile recipes. */
public final class HostedTileSkin {
    public static final int UNKNOWN = -1;
    private static final Map<Integer,Properties> profiles = new HashMap<>();

    private HostedTileSkin() {}

    public static int active() {
        if (ServiceManager.bundleContext == null) return UNKNOWN;
        ServiceReference reference = ServiceManager.bundleContext.getServiceReference(ConfigurationManager.class.getName());
        return reference == null ? UNKNOWN : active((ConfigurationManager) ServiceManager.bundleContext.getService(reference));
    }

    public static int active(ConfigurationManager configuration) {
        // A cold boot can already have a configured skin while the change
        // transaction state is still UNINITIALIZED. Only a change in flight
        // makes the configured ID unusable here.
        if (configuration == null || configuration.getLscState() == ConfigurationManager.LSCS_CHANGING) return UNKNOWN;
        return configuration.getCurrentSkinId();
    }

    public static boolean supportsTiles(int skin) {
        return bindings(skin) != null;
    }

    static boolean matchesActiveSkin(ConfigurationManager configuration,int loadedSkin) {
        return loadedSkin==active(configuration)&&supportsTiles(loadedSkin);
    }

    private static final String FIRMWARE = firmwareVersion();

    private static String firmwareVersion() {
        URL main = HostedTileSkin.class.getResource("/de/vw/mib/MIBMain.class");
        if (main == null) return null;
        Matcher jar = Pattern.compile("/MIBHMI-STD-(H\\d+\\.\\d+\\.\\d+)-bin\\.jar!/")
                .matcher(main.getPath());
        return jar.find() ? jar.group(1) : null;
    }

    static synchronized Properties bindings(int skin) {
        if (skin <= 0) return null;
        if (profiles.containsKey(skin)) return profiles.get(skin);
        Properties profile = null;
        String file = "skin-" + skin + ".properties";
        try (InputStream source = HostedTileSkin.class.getResourceAsStream("factory/" + file)) {
            if (source != null) {
                Properties loaded = new Properties();
                loaded.load(source);
                if (FIRMWARE != null) {
                    try (InputStream overrides = HostedTileSkin.class.getResourceAsStream(
                            "factory/" + FIRMWARE + "/" + file)) {
                        if (overrides != null) loaded.load(overrides);
                    }
                }
                Integer.parseInt(loaded.getProperty("background.shift"));
                profile = loaded;
            }
        } catch (IOException | IllegalArgumentException error) {
            System.err.println("[FACTORY TILES] Skin " + skin + " bindings unavailable: " + error);
        }
        profiles.put(skin, profile);
        return profile;
    }
}
