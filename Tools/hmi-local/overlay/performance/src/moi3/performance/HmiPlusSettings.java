package moi3.performance;

import static moi3.performance.TileText.text;
import java.util.Arrays;

/** The single HMI+ home and its native category rows. */
public final class HmiPlusSettings {
    static final int DISPLAY=500,MAPS=501,VEHICLE=502,UPDATES=503,NATIVE_NAVIGATION=504,CREDITS=506,STARTSCREEN=507,RESOURCES=508,CUSTOMIZATION=509,SOUNDS=510;
    static final int CREDIT_DEVELOPER=520,CREDIT_CO_DEVELOPER=521,CREDIT_THANKS=522,CREDIT_DISTRIBUTION=523,CREDIT_COPYRIGHT=524,CREDIT_NO_THANKS=525;
    static final int CREDIT_POLISH=526,CREDIT_PORTUGUESE=527,CREDIT_DFERRANDIZMONT=528,CREDIT_FRENCH=529;
    static final int CREDIT_PURCHASE_WARNING=530,CREDIT_CARPLAY=531,CREDIT_RUSSIAN=532,CREDIT_DANISH=533;
    private HmiPlusSettings(){}
    // Optional modules use this marker to keep their authored preferences in the hub.
    public static boolean consolidated(){return true;}
    static boolean owns(int kind){return kind>=DISPLAY&&kind<=NATIVE_NAVIGATION||kind>=CREDITS&&kind<=SOUNDS;}
    static boolean creditInformation(int kind){return kind>=CREDIT_DEVELOPER&&kind<=CREDIT_DANISH;}
    static boolean creditNote(int kind){return kind>=CREDIT_DISTRIBUTION&&kind<=CREDIT_COPYRIGHT||kind==CREDIT_PURCHASE_WARNING;}
    static int[] creditRows(){return new int[]{CREDIT_DEVELOPER,CREDIT_CO_DEVELOPER,CREDIT_CARPLAY,CREDIT_DFERRANDIZMONT,CREDIT_FRENCH,CREDIT_POLISH,CREDIT_PORTUGUESE,CREDIT_RUSSIAN,CREDIT_DANISH,
        CREDIT_THANKS,CREDIT_NO_THANKS,CREDIT_DISTRIBUTION,CREDIT_PURCHASE_WARNING,CREDIT_COPYRIGHT};}
    static int[] kinds(){
        int[] rows={DISPLAY,MAPS,VEHICLE,CUSTOMIZATION,UPDATES,STARTSCREEN,RESOURCES,CREDITS};
        if(VehicleSettings.soundsAvailable()){rows=Arrays.copyOf(rows,rows.length+1);rows[rows.length-1]=SOUNDS;}
        try{Class.forName("LocalScreens").getMethod("requestNavCustomization");rows=Arrays.copyOf(rows,rows.length+1);rows[rows.length-1]=NATIVE_NAVIGATION;}
        catch(ReflectiveOperationException absent){}
        return rows;
    }
    static NativeExpertMenu.Model expertMenu(){
        try{return (NativeExpertMenu.Model)Class.forName("moi3.expert.ExpertScreens").getMethod("createMenu").invoke(null);}
        catch(ClassNotFoundException absent){return null;}
        catch(ReflectiveOperationException|LinkageError failure){System.err.println("[EXPERT SETTINGS] "+failure);return null;}
    }
    static String label(int kind){
        switch(kind){
            case DISPLAY:return text("settings.display");
            case MAPS:return text("settings.maps");
            case VEHICLE:return text("settings.vehicle");
            case UPDATES:return text("settings.updates");
            case CUSTOMIZATION:return text("settings.customization");
            case SOUNDS:return text("settings.lifecycleSounds");
            case STARTSCREEN:return text("startscreen.title");
            case RESOURCES:return text("resources.title");
            case CREDITS:return text("settings.credits");
            case CREDIT_DEVELOPER:return text("credits.developer");
            case CREDIT_CO_DEVELOPER:return text("credits.coDeveloper");
            case CREDIT_CARPLAY:return text("credits.carplay");
            case CREDIT_DFERRANDIZMONT:return text("credits.dferrandizmont");
            case CREDIT_FRENCH:return text("credits.french");
            case CREDIT_POLISH:return text("credits.polish");
            case CREDIT_PORTUGUESE:return text("credits.portuguese");
            case CREDIT_RUSSIAN:return text("credits.russian");
            case CREDIT_DANISH:return text("credits.danish");
            case CREDIT_THANKS:return text("credits.thanks");
            case CREDIT_NO_THANKS:return text("credits.noThanks");
            case CREDIT_DISTRIBUTION:return text("credits.distribution");
            case CREDIT_PURCHASE_WARNING:return text("credits.purchaseWarning");
            case CREDIT_COPYRIGHT:return text("credits.copyright");
            default:return text("settings.mapCustomization");
        }
    }
    static int parent(int kind){
        if(kind==STARTSCREEN||kind==RESOURCES||kind==SOUNDS)return ClusterSettingsNavigation.CUSTOMIZATION;
        return kind==NATIVE_NAVIGATION?ClusterSettingsNavigation.CLUSTER:ClusterSettingsNavigation.HOME;
    }
    static boolean customizationChild(int page){return page==ClusterSettingsNavigation.STARTSCREEN||page==ClusterSettingsNavigation.RESOURCES||page==ClusterSettingsNavigation.SOUNDS;}
    static int destination(int kind){
        switch(kind){
            case RESOURCES:return ClusterSettingsNavigation.RESOURCES;
            case STARTSCREEN:return ClusterSettingsNavigation.STARTSCREEN;
            case SOUNDS:return ClusterSettingsNavigation.SOUNDS;
            case CUSTOMIZATION:return ClusterSettingsNavigation.CUSTOMIZATION;
            case CREDITS:return ClusterSettingsNavigation.CREDITS;
            case DISPLAY:return ClusterSettingsNavigation.TILES;
            case MAPS:return ClusterSettingsNavigation.CLUSTER;
            case VEHICLE:return ClusterSettingsNavigation.VEHICLE;
            default:return ClusterSettingsNavigation.TOOLBOX;
        }
    }
    static String title(int page){
        switch(page){
            case ClusterSettingsNavigation.HOME:return "HMI+";
            case ClusterSettingsNavigation.RESOURCES:return label(RESOURCES);
            case ClusterSettingsNavigation.STARTSCREEN:return label(STARTSCREEN);
            case ClusterSettingsNavigation.SOUNDS:return label(SOUNDS);
            case ClusterSettingsNavigation.CUSTOMIZATION:return label(CUSTOMIZATION);
            case ClusterSettingsNavigation.CREDITS:return label(CREDITS);
            case ClusterSettingsNavigation.TILES:return label(DISPLAY);
            case ClusterSettingsNavigation.CLUSTER:return label(MAPS);
            case ClusterSettingsNavigation.AA_PAGE:return text("maps.androidAutoSettings");
            case ClusterSettingsNavigation.CARPLAY_PAGE:return text("maps.carplaySettings");
            case ClusterSettingsNavigation.CARPLAY_SAFE_AREA_PAGE:return text("maps.carplaySafeArea");
            case ClusterSettingsNavigation.VEHICLE:return label(VEHICLE);
            default:return label(UPDATES);
        }
    }
    static void nativeNavigation(){
        try{Class.forName("LocalScreens").getMethod("requestNavCustomization").invoke(null);}
        catch(ReflectiveOperationException failure){System.err.println("[LOCAL NAV CUSTOMIZATION] "+failure);}
    }
    public static boolean showExpertMenu(String group){return TileSettingsPanel.openExpert(group);}
    public static void closeExpertMenu(){TileSettingsPanel.closeExpert();}
    public static boolean mainSettingsActive(){return ClusterSettingsNavigation.active();}
    public static boolean systemSettingsActive(){return mainSettingsActive()||TileSettingsPanel.active();}
    public static boolean showHomeForExpert(){return ClusterSettingsNavigation.showHome();}
}
