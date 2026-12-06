package moi3.performance;

/**
 * H42.325.89 build: hides HMI+ main menu entries for features that are not
 * installed in this package.
 *
 * HmiPlusSettings.kinds() passes its row list through top() before returning.
 * Removed: Display & tiles (500: tile pages/appearance, no tile modules
 * installed), Navigation & maps (501: cluster/tile maps, impossible without
 * factory navigation) and Navigation map customization (504). Vehicle
 * preferences, Updates & information and Credits stay. Vehicle preferences
 * already hides the welcome/goodbye rows itself when lifecycle-sound is absent.
 */
public final class MenuFilter {
    static final int[] HIDDEN = {500, 501, 504};

    private MenuFilter() {
    }

    public static int[] top(int[] kinds) {
        try {
            int count = 0;
            int[] kept = new int[kinds.length];
            for (int kind : kinds) {
                if (!hidden(kind)) {
                    kept[count++] = kind;
                }
            }
            if (count == 0) {
                return kinds;   // never leave the menu empty
            }
            int[] result = new int[count];
            System.arraycopy(kept, 0, result, 0, count);
            return result;
        } catch (Throwable error) {
            return kinds;
        }
    }

    private static boolean hidden(int kind) {
        for (int value : HIDDEN) {
            if (value == kind) {
                return true;
            }
        }
        return false;
    }
}
