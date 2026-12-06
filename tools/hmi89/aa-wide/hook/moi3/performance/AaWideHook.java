package moi3.performance;

import java.lang.reflect.Method;

/**
 * View-creation hook added to tile-runtime's LocalViewHandlerFactory for the
 * H89 aa-wide test build. It forwards each new view handler to the optional
 * aa-wide module. Missing module or any error turns the hook off for the
 * rest of the session; the view handler itself is never replaced.
 */
public final class AaWideHook {
    private static volatile Method observe;
    private static volatile boolean off;

    private AaWideHook() {
    }

    public static void observe(Object handler, String pkg, String name) {
        if (off) {
            return;
        }
        try {
            Method method = observe;
            if (method == null) {
                method = Class.forName("moi3.aawide.AaWide")
                        .getMethod("observe", Object.class, String.class, String.class);
                observe = method;
            }
            method.invoke(null, handler, pkg, name);
        } catch (Throwable error) {
            off = true;
        }
    }
}
