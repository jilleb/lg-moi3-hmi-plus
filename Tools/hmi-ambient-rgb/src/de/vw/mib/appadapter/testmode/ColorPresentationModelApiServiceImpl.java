package de.vw.mib.appadapter.testmode;

import de.vw.mib.app.appadapter.AppAdapterSystemServices;
import de.vw.mib.asl.clientapi.car.ambiencelight.CarAmbienceLightAPI;
import de.vw.mib.asl.clientapi.car.ambiencelight.FunctionState;
import generated.de.vw.mib.appadapter.testmode.ColorPresentationModelApiService;

/** Tester-only replacement. Never turn skin feedback into outbound vehicle commands. */
public class ColorPresentationModelApiServiceImpl implements ColorPresentationModelApiService {
    private final AppAdapterSystemServices services;
    // Preserve the factory adapter's initial channel values; not vehicle readback.
    private int red=20, green=127, blue=255;
    public ColorPresentationModelApiServiceImpl(AppAdapterSystemServices services) {
        this.services=services;
    }
    public void _mda_redValueChanged(int value) { if(valid(value)){red=value;send();} }
    public void _mda_greenValueChanged(int value) { if(valid(value)){green=value;send();} }
    public void _mda_blueValueChanged(int value) { if(valid(value)){blue=value;send();} }
    private static boolean valid(int value) {
        if(value>=0 && value<=255)return true;
        log("ignored out-of-range channel="+value);return false;
    }
    private void send() {
        final int color=(red<<16)|(green<<8)|blue;
        try {
            // Resolve on demand: no subscriptions or retained API lifecycle to leak on page exit.
            CarAmbienceLightAPI api=services.getASLClientAPIRegistry().getAPI(CarAmbienceLightAPI.class,0);
            if(api==null || api.getAPIState()!=1){log("not connected");return;}
            FunctionState state=api.attributes().getAmbienceColorFunctionState();
            if(state==null || !state.getExist() || !state.getAvailable()) {
                log("color unavailable");return;
            }
            log("request rgb="+Integer.toHexString(color));
            api.requests().setAmbienceLightColor(new CarAmbienceLightAPI.Response.Adapter(){
                public void request_finished(int result){log("response rgb="+Integer.toHexString(color)+" result="+result);}
            },color);
        } catch(RuntimeException unavailable) {
            log("request failed: "+unavailable);
        }
    }
    private static void log(String message){System.out.println("[ambient-rgb] "+message);}
}
