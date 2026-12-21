package moi3.performance;

import moi3.i18n.HmiLanguage;

/** Presentation bridge to the existing preference owners; opening a page sends no requests. */
final class VehicleSettings {
    static final int STOP_START=600,PROFILE=601,STOP_STATUS=602,PROFILE_STATUS=603,WELCOME=604,GOODBYE=605;
    static final int ALL_PROFILES=606,ALL_PROFILES_STATUS=607,LANE_ASSIST=608,LANE_STATUS=609;
    private VehicleSettings(){}
    static boolean owns(int kind){return kind>=STOP_START&&kind<=LANE_STATUS||LifecycleSoundSettings.owns(kind);}
    static boolean information(int kind){return kind==STOP_STATUS||kind==PROFILE_STATUS||kind==ALL_PROFILES_STATUS||kind==LANE_STATUS;}
    static boolean sound(int kind){return kind==WELCOME||kind==GOODBYE||LifecycleSoundSettings.owns(kind);}
    static boolean soundsAvailable(){
        try{Class.forName("moi3.sound.SoundModule");return true;}
        catch(ClassNotFoundException absent){return false;}
    }
    static int[] kinds(){
        if(soundsAvailable())return new int[]{STOP_START,STOP_STATUS,PROFILE,PROFILE_STATUS,LANE_ASSIST,LANE_STATUS,ALL_PROFILES,ALL_PROFILES_STATUS,WELCOME,LifecycleSoundSettings.WELCOME,GOODBYE,LifecycleSoundSettings.GOODBYE};
        return new int[]{STOP_START,STOP_STATUS,PROFILE,PROFILE_STATUS,LANE_ASSIST,LANE_STATUS,ALL_PROFILES,ALL_PROFILES_STATUS};
    }
    static String label(int kind){
        if(LifecycleSoundSettings.owns(kind))return LifecycleSoundSettings.label(kind);
        if(kind==STOP_START)return TileText.text("vehicle.stopStart");
        if(kind==LANE_ASSIST)return TileText.text("vehicle.rememberLaneAssist");
        if(kind==PROFILE)return TileText.text("vehicle.rememberProfile");
        if(kind==ALL_PROFILES)return TileText.text("vehicle.allProfiles");
        if(kind==WELCOME||kind==GOODBYE){
            String key=kind==WELCOME?"welcome":"goodbye";
            return HmiLanguage.text("lifecycle-sound",key,kind==WELCOME?"Welcome sound":"Goodbye sound");
        }
        return localizedStatus(status(kind));
    }
    private static String status(int kind){
        if(kind==ALL_PROFILES_STATUS)return AllDrivingProfiles.status();
        if(kind==LANE_STATUS){LaneAssistMemory state=LaneAssistSettings.state();return state==null?"Vehicle data unavailable":state.status();}
        if(kind==STOP_STATUS){StartStopMemory state=StartStopSettings.state();return state==null?"Vehicle data unavailable":state.status();}
        DrivingProfileMemory profile=DrivingProfileSettings.state();return profile==null?"Waiting for driving profile data":profile.status();
    }
    static boolean showInformation(int kind){String state=status(kind);return !"On".equals(state)&&!"Off".equals(state);}
    private static String localizedStatus(String state){
        switch(state){
            case "On":return TileText.text("common.on");
            case "Off":return TileText.text("common.off");
            case "Vehicle data unavailable":return TileText.text("vehicle.status.dataUnavailable");
            case "Not supported by this vehicle":return TileText.text("vehicle.status.unsupported");
            case "Temporarily unavailable":return TileText.text("vehicle.status.temporary");
            case "Changing…":return TileText.text("vehicle.status.changing");
            case "Change not confirmed":return TileText.text("vehicle.status.unconfirmed");
            case "Change rejected":return TileText.text("vehicle.status.rejected");
            case "Loading preference…":return TileText.text("vehicle.status.loading");
            case "Saving preference…":return TileText.text("vehicle.status.saving");
            case "Waiting for driving profile data":return TileText.text("vehicle.profile.waitingData");
            case "Loading driving profile memory…":return TileText.text("vehicle.profile.loadingMemory");
            case "Saving driving profile memory…":return TileText.text("vehicle.profile.savingMemory");
            case "Driving profiles unavailable":return TileText.text("vehicle.profile.unavailable");
            case "Restoring driving profile…":return TileText.text("vehicle.profile.restoring");
            case "Waiting for valid driving profile data":return TileText.text("vehicle.profile.waitingValid");
            case "Driving profile saved for next start":return TileText.text("vehicle.profile.saved");
            case "Waiting for vehicle standstill data":return TileText.text("vehicle.profile.waitingStandstill");
            case "Saved driving profile unavailable":return TileText.text("vehicle.profile.savedUnavailable");
            case "Waiting to restore driving profile":return TileText.text("vehicle.profile.waitingRestore");
            case "Driving profile request rejected":return TileText.text("vehicle.profile.requestRejected");
            case "Driving profile restore not confirmed":return TileText.text("vehicle.profile.restoreUnconfirmed");
            case "Driving profile restore skipped while driving":return TileText.text("vehicle.profile.skipped");
            case "Loading driving profiles…":return TileText.text("vehicle.profile.loadingAll");
            case "Saving driving profiles…":return TileText.text("vehicle.profile.savingAll");
            case "Waiting for available vehicle profile service":return TileText.text("vehicle.profile.waitingService");
            default:
                String waiting="Waiting for vehicle to confirm profile ";
                String rejected="Vehicle did not confirm profile ";
                if(state.startsWith(waiting)&&state.endsWith("…"))
                    return TileText.format("vehicle.profile.awaitingConfirmation",state.substring(waiting.length(),state.length()-1));
                if(state.startsWith(rejected))
                    return TileText.format("vehicle.profile.notConfirmed",state.substring(rejected.length()));
                return state;
        }
    }
    static boolean available(int kind){
        if(information(kind))return false;
        if(kind==ALL_PROFILES)return AllDrivingProfiles.available();
        if(kind==STOP_START){StartStopMemory state=StartStopSettings.state();return state!=null&&state.available();}
        if(kind==LANE_ASSIST){LaneAssistMemory state=LaneAssistSettings.state();return state!=null&&state.available();}
        if(kind==PROFILE){DrivingProfileMemory state=DrivingProfileSettings.state();return state!=null&&state.available();}
        try{return (Boolean)Class.forName("moi3.sound.SoundModule").getMethod("available").invoke(null);}
        catch(ReflectiveOperationException absent){return false;}
    }
    static boolean checked(int kind){
        if(kind==ALL_PROFILES)return AllDrivingProfiles.enabled();
        if(kind==STOP_START){StartStopMemory state=StartStopSettings.state();return state!=null&&state.disabled();}
        if(kind==LANE_ASSIST){LaneAssistMemory state=LaneAssistSettings.state();return state!=null&&state.enabled();}
        if(kind==PROFILE){DrivingProfileMemory state=DrivingProfileSettings.state();return state!=null&&state.enabled();}
        try{return (Boolean)Class.forName("moi3.sound.SoundModule").getMethod("enabled",boolean.class).invoke(null,kind==WELCOME);}
        catch(ReflectiveOperationException absent){return false;}
    }
    static void toggle(int kind){
        if(!available(kind))return;
        if(kind==STOP_START)StartStopSettings.state().toggle(System.nanoTime());
        else if(kind==LANE_ASSIST)LaneAssistSettings.state().toggle();
        else if(kind==PROFILE)DrivingProfileSettings.state().toggle();
        else if(kind==ALL_PROFILES)AllDrivingProfiles.toggle();
        else try{Class.forName("moi3.sound.SoundModule").getMethod("setEnabled",boolean.class,boolean.class).invoke(null,kind==WELCOME,!checked(kind));}
        catch(ReflectiveOperationException failure){System.err.println("[HMI+ SOUND] "+failure);}
    }
}
