// Copyright (c) 2026 jilleb, https://github.com/jilleb/lg-moi3-hmi-plus
package moi3.performance;

import de.vw.mib.asl.baseservice.phoneconnectionmanager.PhoneConnectionManagerBaseServiceAPI;
import de.vw.mib.asl.internal.smartphoneintegration.common.DeviceASLExtended;
import de.vw.mib.asl.internal.smartphoneintegration.processor.Processor;
import de.vw.mib.asl.internal.smartphoneintegration.target.HsmTarget;
import java.io.ByteArrayOutputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

/** Apple CarPlay cluster choices in carplay.ini. Never used by Android Auto. */
final class CarplaySettings {
    static final int PAGE=140, SAFE_AREA=141, CENTER_MAP=142, VIEW=143, POSITION=144,
        SPEED_LIMIT=145, COMPASS=146, ETA=147, RECONNECT=148, RESET=149,
        PRESET=150, INSET_TOP=151, INSET_BOTTOM=152, INSET_LEFT=153, INSET_RIGHT=154;
    private static final int CUSTOM_PRESET=4, DEFAULT_PRESET=1, DEFAULT_VIEW=1, DEFAULT_POSITION=2, DEFAULT_FEATURE=0;
    private static final String[] VIEW_VALUES={"full","map","card"};
    private static final String[] VIEW_LABELS={"maps.mapAndCard","maps.mapOnly","maps.cardOnly"};
    private static final String[] POSITION_VALUES={"left","right","top","-"};
    private static final String[] POSITION_LABELS={"maps.left","maps.right","maps.top","maps.automatic"};
    private static final String[] FEATURE_VALUES={"u","1","0"};
    private static final String[] FEATURE_LABELS={"maps.preference","common.on","common.off"};
    private static final String[] PRESET_LABELS={"maps.fullscreen","maps.splitScreen","maps.sport","maps.classic","maps.carplayCustom"};
    /** Fullscreen, Split-screen, Sport and Classic rectangles as T,B,L,R inside 1280x480. */
    private static final int[][] PRESET_INSETS={{72,96,112,112},{56,80,368,368},{104,144,240,240},{72,128,496,496}};
    private static final int[] DEFAULT_INSETS={56,80,368,368};
    private static final int[] DEFAULT_SCENE={DEFAULT_VIEW,DEFAULT_POSITION,DEFAULT_FEATURE,DEFAULT_FEATURE,DEFAULT_FEATURE};
    private static final int MAX_BYTES=256;
    private static boolean loaded,centerMap=true,customInitialized;
    private static int preset=DEFAULT_PRESET;
    private static int[] insets=DEFAULT_INSETS.clone(),scene=DEFAULT_SCENE.clone();
    private static byte[] loadedFile;
    private static long revision;
    private static String reconnectStatus;
    private static long reconnectUntil;
    private static String message="maps.status.queued";

    private CarplaySettings(){}

    static int[] kinds(){return new int[]{CENTER_MAP,SAFE_AREA,VIEW,POSITION,SPEED_LIMIT,COMPASS,ETA,RECONNECT,RESET,
        PRESET,INSET_TOP,INSET_BOTTOM,INSET_LEFT,INSET_RIGHT};}
    static boolean owns(int kind){return kind>=PAGE&&kind<=INSET_RIGHT;}
    static boolean ownsInset(int kind){return kind>=INSET_TOP&&kind<=INSET_RIGHT;}
    static boolean isBoolean(int kind){return kind==CENTER_MAP;}
    static boolean available(){return MapSourceSettings.carplayAvailable();}
    private static boolean providerSelected(){return MapSourceSettings.selected(MapSourceSettings.CLUSTER)==MapSourceSettings.CARPLAY;}
    static synchronized boolean checked(int kind){load();return kind==CENTER_MAP&&centerMap;}
    static synchronized void toggle(int kind){if(isBoolean(kind))select(kind,checked(kind)?0:1);}
    static Path path(){return MapSourceSettings.path().resolveSibling("carplay.ini");}

    static synchronized boolean enabled(int kind){
        load();
        if(kind==PAGE)return available()&&providerSelected();
        if(!available()||!providerSelected())return false;
        if(kind==SAFE_AREA)return !centerMap;
        if(kind==RECONNECT)return reconnectStatus==null;
        if(kind==PRESET)return !centerMap;
        if(ownsInset(kind))return !centerMap&&preset==CUSTOM_PRESET;
        return true;
    }
    static String shortLabel(int kind){
        switch(kind){
            case PAGE:return TileText.text("maps.carplaySettings");
            case SAFE_AREA:return TileText.text("maps.carplaySafeArea");
            case CENTER_MAP:return TileText.text("maps.centerMap");
            case VIEW:return TileText.text("maps.view");
            case POSITION:return TileText.text("maps.position");
            case SPEED_LIMIT:return TileText.text("maps.speedLimit");
            case COMPASS:return TileText.text("maps.compass");
            case ETA:return TileText.text("maps.eta");
            case RECONNECT:return TileText.text("maps.reconnect");
            case RESET:return TileText.text("maps.carplayReset");
            case PRESET:return TileText.text("maps.carplayPreset");
            case INSET_TOP:return TileText.text("maps.topInsetShort");
            case INSET_BOTTOM:return TileText.text("maps.bottomInsetShort");
            case INSET_LEFT:return TileText.text("maps.leftInsetShort");
            case INSET_RIGHT:return TileText.text("maps.rightInsetShort");
            default:return "";
        }
    }
    static String label(int kind){return shortLabel(kind);}
    static synchronized int count(int kind){
        load();
        if(kind==VIEW)return VIEW_VALUES.length;
        if(kind==POSITION)return POSITION_VALUES.length;
        if(kind>=SPEED_LIMIT&&kind<=ETA)return FEATURE_VALUES.length;
        if(kind==PRESET)return PRESET_LABELS.length;
        if(kind==RESET||kind==CENTER_MAP)return 2;
        if(kind==RECONNECT||kind==PAGE||kind==SAFE_AREA)return 1;
        if(ownsInset(kind))return insetMaximum(kind)+1;
        return 0;
    }
    static synchronized int selected(int kind){
        load();
        if(kind==VIEW)return scene[0];
        if(kind==POSITION)return scene[1];
        if(kind>=SPEED_LIMIT&&kind<=ETA)return scene[kind-SPEED_LIMIT+2];
        if(kind==PRESET)return preset;
        if(ownsInset(kind))return currentInsets()[kind-INSET_TOP];
        if(kind==CENTER_MAP)return centerMap?1:0;
        return 0;
    }
    static synchronized String option(int kind,int index){
        load();
        if(index<0||index>=count(kind))throw new IllegalArgumentException("Invalid CarPlay option");
        switch(kind){
            case VIEW:return TileText.text(VIEW_LABELS[index]);
            case POSITION:return TileText.text(POSITION_LABELS[index]);
            case SPEED_LIMIT:case COMPASS:case ETA:return TileText.text(FEATURE_LABELS[index]);
            case PRESET:return TileText.text(PRESET_LABELS[index]);
            case RESET:return TileText.text(index==0?"maps.keepCurrent":"maps.restoreDefaults");
            case RECONNECT:return reconnectStatus==null?"":TileText.text(reconnectStatus);
            case CENTER_MAP:return TileText.text(centerMap?"common.on":"common.off");
            default:return ownsInset(kind)?index+" px":"";
        }
    }
    static synchronized String status(){load();return TileText.text(message);}
    static synchronized long revision(){
        load();
        if(reconnectStatus!=null&&System.nanoTime()-reconnectUntil>=0){reconnectStatus=null;revision++;}
        return revision;
    }
    static synchronized void reload(){loaded=false;load();revision++;}
    static synchronized void select(int kind,int index){
        load();
        if(!owns(kind)||!enabled(kind)||index<0||index>=count(kind))return;
        if(kind==RECONNECT){
            reconnectStatus=reconnectCarPlay();
            reconnectUntil=System.nanoTime()+5_000_000_000L;
            revision++;return;
        }
        if(kind==CENTER_MAP){
            boolean next=index==1;if(next==centerMap)return;centerMap=next;
        }else if(kind==RESET){
            if(index!=1)return;
            if(centerMap&&preset==DEFAULT_PRESET&&Arrays.equals(insets,DEFAULT_INSETS)&&Arrays.equals(scene,DEFAULT_SCENE))return;
            centerMap=true;preset=DEFAULT_PRESET;insets=DEFAULT_INSETS.clone();System.arraycopy(DEFAULT_SCENE,0,scene,0,scene.length);customInitialized=false;
        }else if(kind==PRESET){
            if(index==preset)return;
            if(index==CUSTOM_PRESET&&!customInitialized){
                insets=presetGeometry(preset);customInitialized=true;
            }
            preset=index;
        }else if(kind==VIEW){
            if(scene[0]==index)return;scene[0]=index;
        }else if(kind==POSITION){
            if(scene[1]==index)return;scene[1]=index;
        }else if(kind>=SPEED_LIMIT&&kind<=ETA){
            int at=kind-SPEED_LIMIT+2;if(scene[at]==index)return;scene[at]=index;
        }else if(ownsInset(kind)){
            if(preset!=CUSTOM_PRESET)return;
            int at=kind-INSET_TOP;int[] next=insets.clone();next[at]=index;
            try{validateInsets(next);}catch(IllegalArgumentException invalid){message="maps.status.margins";revision++;return;}
            if(Arrays.equals(next,insets))return;
            insets=next;customInitialized=true;
        }else return;
        try{save();message="maps.status.queued";revision++;}
        catch(IOException failure){
            loaded=false;load();
            message=failure.getMessage()!=null&&failure.getMessage().startsWith("reopen settings")?"maps.status.reopen":"maps.status.saveFailed";
            revision++;System.err.println("[CARPLAY SETTINGS] "+failure);
        }
    }

    private static int[] presetGeometry(int index){
        return PRESET_INSETS[index>=0&&index<PRESET_INSETS.length?index:DEFAULT_PRESET].clone();
    }
    private static int insetMaximum(int kind){
        return kind==INSET_LEFT||kind==INSET_RIGHT?1279:479;
    }
    private static int[] currentInsets(){
        return preset==CUSTOM_PRESET?insets:presetGeometry(preset);
    }
    static void validateInsets(int[] values){
        if(values==null||values.length!=4)throw new IllegalArgumentException("Invalid insets");
        for(int i=0;i<4;i++)if(values[i]<0||values[i]>insetMaximum(INSET_TOP+i))throw new IllegalArgumentException("Invalid inset");
        if(values[0]+values[1]>=480||values[2]+values[3]>=1280)throw new IllegalArgumentException("Insets overlap");
    }
    private static void validateScene(int[] values){
        if(values==null||values.length!=5||values[0]<0||values[0]>=VIEW_VALUES.length
                ||values[1]<0||values[1]>=POSITION_VALUES.length)throw new IllegalArgumentException("Invalid scene");
        for(int i=2;i<5;i++)if(values[i]<0||values[i]>=FEATURE_VALUES.length)throw new IllegalArgumentException("Invalid scene feature");
    }
    static String serialize(boolean center,int presetValue,int[] insetValues,int[] sceneValues){
        if(presetValue<0||presetValue>=PRESET_LABELS.length)throw new IllegalArgumentException("Invalid preset");
        validateInsets(insetValues);validateScene(sceneValues);
        return "center="+(center?1:0)+"\npreset="+presetValue+"\ninsets="+insetValues[0]+","+insetValues[1]+","+insetValues[2]+","+insetValues[3]
            +"\nscene="+VIEW_VALUES[sceneValues[0]]+","+POSITION_VALUES[sceneValues[1]]+","+FEATURE_VALUES[sceneValues[2]]
            +","+FEATURE_VALUES[sceneValues[3]]+","+FEATURE_VALUES[sceneValues[4]]+"\n";
    }
    private static void load(){
        if(loaded)return;loaded=true;
        centerMap=true;preset=DEFAULT_PRESET;insets=DEFAULT_INSETS.clone();System.arraycopy(DEFAULT_SCENE,0,scene,0,scene.length);
        customInitialized=false;loadedFile=null;message="maps.status.queued";
        Path path=path();
        if(!Files.exists(path,LinkOption.NOFOLLOW_LINKS))return;
        try{
            byte[] bytes=read(path);loadedFile=bytes;
            String text=new String(bytes,StandardCharsets.US_ASCII);
            boolean nextCenter=true;int nextPreset=DEFAULT_PRESET;int[] nextInsets=DEFAULT_INSETS.clone();int[] nextScene=DEFAULT_SCENE.clone();
            Set<String> seen=new HashSet<String>();
            for(String raw:text.split("\n",-1)){
                String line=raw.endsWith("\r")?raw.substring(0,raw.length()-1):raw;
                if(line.isEmpty())continue;
                int eq=line.indexOf('=');if(eq<=0)throw new IllegalArgumentException("Invalid CarPlay line");
                String key=line.substring(0,eq),value=line.substring(eq+1);
                if(!seen.add(key))throw new IllegalArgumentException("Duplicate CarPlay setting");
                if(key.equals("center")){
                    if(!value.equals("0")&&!value.equals("1"))throw new IllegalArgumentException("Invalid center map");
                    nextCenter=value.equals("1");
                }else if(key.equals("preset")){
                    if(!value.matches("[0-4]"))throw new IllegalArgumentException("Invalid preset");
                    nextPreset=Integer.parseInt(value);
                }else if(key.equals("insets")){
                    String[] fields=value.split(",",-1);if(fields.length!=4)throw new IllegalArgumentException("Invalid insets");
                    for(int i=0;i<4;i++)if(!fields[i].matches("[0-9]{1,4}"))throw new IllegalArgumentException("Invalid inset");
                    for(int i=0;i<4;i++)nextInsets[i]=Integer.parseInt(fields[i]);
                    validateInsets(nextInsets);
                }else if(key.equals("scene")){
                    String[] fields=value.split(",",-1);if(fields.length!=5)throw new IllegalArgumentException("Invalid scene");
                    nextScene[0]=indexOf(VIEW_VALUES,fields[0]);nextScene[1]=indexOf(POSITION_VALUES,fields[1]);
                    nextScene[2]=indexOf(FEATURE_VALUES,fields[2]);nextScene[3]=indexOf(FEATURE_VALUES,fields[3]);nextScene[4]=indexOf(FEATURE_VALUES,fields[4]);
                    validateScene(nextScene);
                }else throw new IllegalArgumentException("Unknown CarPlay setting");
            }
            if(seen.size()!=4)throw new IllegalArgumentException("Incomplete CarPlay settings");
            centerMap=nextCenter;preset=nextPreset;insets=nextInsets;scene=nextScene;
            customInitialized=preset==CUSTOM_PRESET||!Arrays.equals(insets,DEFAULT_INSETS);
        }catch(IOException|IllegalArgumentException failure){System.err.println("[CARPLAY SETTINGS] Keeping defaults: "+failure);}
    }
    private static int indexOf(String[] values,String value){
        for(int i=0;i<values.length;i++)if(values[i].equals(value))return i;
        return -1;
    }
    private static byte[] read(Path path)throws IOException{
        if(Files.isSymbolicLink(path)||!Files.isRegularFile(path,LinkOption.NOFOLLOW_LINKS))throw new IOException("Invalid CarPlay settings file");
        try(InputStream in=Files.newInputStream(path)){
            ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] buffer=new byte[128];int n;
            while((n=in.read(buffer))!=-1){if(out.size()+n>MAX_BYTES)throw new IOException("CarPlay settings too large");out.write(buffer,0,n);}
            byte[] result=out.toByteArray();for(byte b:result)if(b==0||b<0)throw new IOException("Invalid CarPlay settings bytes");return result;
        }
    }
    private static void save()throws IOException{
        Path path=path(),parent=path.toAbsolutePath().getParent();
        byte[] bytes=serialize(centerMap,preset,insets,scene).getBytes(StandardCharsets.US_ASCII);
        if(bytes.length>MAX_BYTES)throw new IOException("CarPlay settings too large");
        byte[] current=Files.exists(path,LinkOption.NOFOLLOW_LINKS)?read(path):null;
        if(!Arrays.equals(current,loadedFile))throw new IOException("reopen settings; CarPlay settings changed");
        Files.createDirectories(parent);Path temp=Files.createTempFile(parent,".carplay-",".ini");
        try{
            try(FileOutputStream out=new FileOutputStream(temp.toFile())){out.write(bytes);out.getFD().sync();}
            Files.move(temp,path,StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);loadedFile=bytes;
        }finally{Files.deleteIfExists(temp);}
    }
    private static String reconnectCarPlay(){
        try{
            Processor processor=Processor.getInstance();
            HsmTarget target=processor.getTarget();
            if(target==null||target.getGlobalProperties()==null)return "vehicle.status.temporary";
            DeviceASLExtended device=target.getGlobalProperties().getCurrentConnectedDevice();
            if(device==null)return "vehicle.status.temporary";
            int service=processor.mapTechnologyToServiceType(device.getCurrentConnectedTechnology());
            if(service!=PhoneConnectionManagerBaseServiceAPI.Enumerations.ServiceType.SERVICETYPE_CARPLAY)return "vehicle.status.temporary";
            String id=device.getUniqueDeviceID();
            PhoneConnectionManagerBaseServiceAPI manager=target.getPhoneConnectionManagerBaseService();
            if(manager==null||id==null||id.isEmpty())return "vehicle.status.temporary";
            manager.requests().reconnectService(new PhoneConnectionManagerBaseServiceAPI.Response.Adapter(),id,service);
            return "maps.status.restartRequested";
        }catch(RuntimeException|LinkageError failure){
            System.err.println("[CARPLAY SETTINGS] CarPlay reconnect: "+failure);
            return "maps.status.restartFailed";
        }
    }
}
