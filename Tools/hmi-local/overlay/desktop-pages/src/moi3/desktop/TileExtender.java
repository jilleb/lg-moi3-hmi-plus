package moi3.desktop;

import com.lge.mib3oi.dsi.base.ServiceManager;
import java.lang.reflect.*;
import java.nio.file.*;
import java.io.*;
import java.util.*;
import de.vw.mib.app.framework.assembly.*;
import org.osgi.framework.ServiceReference;
import de.vw.mib.widgets.models.*;
import de.vw.mib.cio.*;
import de.vw.mib.asl.clientapi.ASLClientAPIRegistry;
import de.vw.mib.asl.clientapi.homescreen2.seat.*;
import moi3.performance.HostedTileSkin;
import moi3.performance.NativePerformance;

/** Independent desktop-page module. Prototype is local until lifecycle validation passes. */
public final class TileExtender {
    private static final String[] EXTRA_CUSTOM={"Performance","Tyres","Temperatures"};
    private static final String[] EXTRA_STOCK={"CarControlsTile","CarTile","ClimateTile"};
    private static final int FALLBACK_GRACE_CHECKS=2;
    private static boolean inspected;
    private static boolean migrating;
    private static boolean ready;
    private static int fallbackChecks;
    private static final Map<Object,Integer> actualSlots=Collections.synchronizedMap(new WeakHashMap<Object,Integer>());
    public static int displaySlot(Object owner,int actual){actualSlots.put(owner,actual);return moi3.ui.TileSlots.display(actual);}
    public static int actualSlot(Object owner,int fallback){Integer actual=actualSlots.get(owner);return actual==null?fallback:actual;}
    private static long lastStatus;
    private static String status="";
    private static String savedExtras="";
    private static void state(String message){if(!message.equals(status)){status=message;System.err.println("[TILE EXTENDER] "+message);}}
    private static Object service(String name){ServiceReference ref=ServiceManager.bundleContext.getServiceReference(name);return ref==null?null:ServiceManager.bundleContext.getService(ref);}
    public static void tick()throws Exception{
        if(moi3.performance.DesktopCleanup.active())return;
        boolean onCar=Boolean.getBoolean("moi3.oncar");
        HomeSkinFallback.refresh();
        Object desktop=service("de.vw.mib.desktop.DesktopManager");boolean layout=false;
        if(desktop!=null){Object[] views=(Object[])desktop.getClass().getMethod("getCurrentViews").invoke(desktop);boolean editor=false;for(Object view:views)if(view instanceof WidgetModel&&"vSEATEditHomeScreenTile".equals(((WidgetModel)view).get_name()))editor=true;DesktopLayout.editor(editor);
            for(Object view:views)if(view instanceof WidgetModel)layout|=DesktopLayout.visit((WidgetModel)view);}
        if(layout)migrate();else fallbackChecks=0;
        if(onCar)return; // Assembly/status dumps and sidecar persistence are simulator diagnostics only.
        long now=System.nanoTime()/1000000;if(now-lastStatus>2000){
            lastStatus=now;StringBuilder report=new StringBuilder(DesktopLayout.status());HomeSkinFallback.appendStatus(report);
            Files.write(Paths.get(System.getProperty("moi3.local.root","")+"/tmp/desktop-pages-status.txt"),report.toString().getBytes("UTF-8"));
        }
        if(inspected)return;
        Object config=service("de.vw.mib.configuration.ConfigurationManager");if(config==null)return;
        Object provider=config.getClass().getMethod("getAppDefinitionDataProvider").invoke(config);
        Field field=provider.getClass().getDeclaredField("appIdentifier2AppDefinitionDataImpl");field.setAccessible(true);
        Map<?,?> definitions=(Map<?,?>)field.get(provider);StringBuilder text=new StringBuilder();
        for(Object key:new TreeSet<Object>((Set)definitions.keySet())){
            AppDefinitionData app=(AppDefinitionData)definitions.get(key);
            text.append(key).append(" | ").append(app.getAppName()).append(" | instance=").append(app.getAppInstanceName()).append('/').append(app.getAppInstanceId()).append(" uid=").append(app.getUniqueId()).append(" type=").append(app.getAppType()).append("\n");
            text.append(" provided=").append(Arrays.toString(app.getProvidedScreenAreas())).append(" used=").append(app.getUsedScreenAreas()).append("\n");
            for(CioIntentData cio:app.getCioIntents())text.append(" cio=").append(cio.getIntentName()).append(" action=").append(cio.getActionId()).append("\n");
        }
        Path temp=Paths.get(System.getProperty("moi3.local.root","")+"/tmp");Files.write(temp.resolve("desktop-pages-assembly.txt"),text.toString().getBytes("UTF-8"));
        String[] strings=(String[])config.getClass().getMethod("getAppAssemblyStringData").invoke(config);
        int[] ints=(int[])config.getClass().getMethod("getAppAssemblyIntData").invoke(config);
        // Keep the simulator's per-value writes in memory until a buffer fills.
        try(DataOutputStream out=new DataOutputStream(new BufferedOutputStream(Files.newOutputStream(temp.resolve("desktop-pages-assembly.bin"))))){
            out.writeInt(strings.length);for(String s:strings){byte[] b=s==null?new byte[0]:s.getBytes("UTF-8");out.writeInt(b.length);out.write(b);}out.writeInt(ints.length);for(int i:ints)out.writeInt(i);
        }
        inspected=true;System.err.println("[TILE EXTENDER] Captured factory assembly; additional pages not enabled yet");
    }
    /** Driver distraction: the factory flag behind isNHTSASpeedLimitExceeded (isNHTSA_BlockingActive, id 421). Unknown state counts as not blocked. */
    static boolean blocked(){try{Object config=service("de.vw.mib.configuration.ConfigurationManager");return config!=null&&((Boolean)Class.forName("de.vw.mib.configuration.ConfigurationManager").getMethod("isFeatureFlagSet",int.class).invoke(config,421)).booleanValue();}catch(Exception failure){return false;}}
    static void edit(int slot){try{
        if(moi3.performance.DesktopCleanup.active())return;
        System.err.println("[TILE EXTENDER] Opening tile editor for slot="+slot);if(slot>=6)DesktopLayout.expectThirdPageReturn();
        CioDictionary dictionary=(CioDictionary)service(CioDictionary.class.getName());CioFactory factory=(CioFactory)service(CioFactory.class.getName());CioDispatcher dispatcher=(CioDispatcher)service(CioDispatcher.class.getName());
        for(CioIntent intent:dictionary.getCioIntents("ShowTileEditionView"))dispatcher.dispatch(intent,factory.createActionParameters(intent).setInt("index",slot).finishActionParams());
    }catch(Exception failure){System.err.println("[TILE EXTENDER] Editor unavailable: "+failure);}}
    private static void migrate()throws Exception{
        ASLClientAPIRegistry registry=(ASLClientAPIRegistry)service(ASLClientAPIRegistry.class.getName());if(registry==null){state("ASL registry unavailable");return;}
        HomescreenSeatApi api=registry.getAPI(HomescreenSeatApi.class,0);if(api==null||!api.attributes().isHomescreenSeatValid()){state("Homescreen API="+(api!=null)+" valid=false");return;}
        TileContainerSeat.List current=api.attributes().getHomescreenSeat();String next="valid="+api.attributes().isHomescreenSeatValid()+" tiles="+(current==null?-1:current.size());if(!next.equals(status)){status=next;System.err.println("[TILE EXTENDER] "+next);}
        CioDictionary dictionary=(CioDictionary)service(CioDictionary.class.getName());if(dictionary==null)return;
        if(current!=null&&current.size()==9){migrating=false;fallbackChecks=0;if(!ready){ready=true;System.err.println("[TILE EXTENDER] ACTIVE nine native slots");}remember(current,dictionary);if(!Boolean.getBoolean("moi3.oncar"))saveExtras(current,dictionary);return;}
        if(current==null||current.size()!=6||migrating)return;
        int skin=HostedTileSkin.active();
        if(skin==HostedTileSkin.UNKNOWN)return;
        boolean supported=HostedTileSkin.supportsTiles(skin);
        CioIntent[] intents=dictionary.getCioIntents("CreateHostedApp","SEATTile");
        if(intents==null)return;
        Properties remembered=new Properties();Path settings=extraFile();if(!Boolean.getBoolean("moi3.oncar")&&Files.isRegularFile(settings))try(InputStream in=Files.newInputStream(settings)){remembered.load(in);}
        synchronized(sessionExtras){for(String key:sessionExtras.stringPropertyNames())remembered.setProperty(key,sessionExtras.getProperty(key));} // On-car there is no sidecar file: a factory reset to six slots must not drop this session's custom choices.
        TileContainerSeat[] expanded=Arrays.copyOf(current.toArray(),9);
        boolean usingFallback=false;
        for(int slot=6;slot<9;slot++){
            String stored=remembered.getProperty(slot+".tile","");
            boolean energy=stored.equals("SEAT-EnergyTile_"+slot)||stored.equals("SEAT-FactoryEnergyTile_"+slot);
            for(String label:new String[]{"Performance","Electrical","Tyres","Temperatures","Offroad","Energy","Vehicle"})if(stored.equals("SEAT-"+label+"Tile_"+slot))stored="SEAT-Factory"+label+"Tile_"+slot;
            if(energy)stored="SEAT-FactoryElectricalTile_"+slot;
            if(!stored.startsWith("SEAT-")||!stored.endsWith("_"+slot))stored="";
            CioIntent selected=extraIntent(intents,slot,stored,supported);
            boolean restored=!stored.isEmpty()&&selected!=null;
            if(selected==null){
                usingFallback=true;
                selected=availableIntent(intents,"SEAT-"+EXTRA_STOCK[slot-6]+"_"+slot);
            }
            if(selected==null)return;
            int page=0;
            if(restored){
                try{page=Integer.parseInt(remembered.getProperty(slot+".page","0"));}catch(NumberFormatException ignored){}
                if(page< -1||page>64)page=0;
                if(energy)page=page==1?2:1;
            }
            TileContainerSeat_Builder builder=api.factory().createTileContainerSeat_Builder();builder.setPosition(slot);builder.setPage(page);builder.setCioIntentId(selected.getCioIntentId());expanded[slot]=builder.createTileContainerSeat();
        }
        // The extender can tick before the feature modules publish their availability.
        if(usingFallback&&fallbackChecks++<FALLBACK_GRACE_CHECKS)return;
        fallbackChecks=0;
        Path backup=Paths.get(System.getProperty("moi3.local.root","")+"/tmp/desktop-pages-first-six.txt");if(!Boolean.getBoolean("moi3.oncar")&&!Files.exists(backup)){StringBuilder text=new StringBuilder();for(TileContainerSeat tile:current.toArray())text.append(tile.getPosition()).append(' ').append(tile.getCioIntentId()).append(' ').append(tile.getPage()).append('\n');Files.write(backup,text.toString().getBytes("UTF-8"));}
        migrating=true;api.requests().setHomescreenSeat(new HomescreenSeatApi.Response.Adapter(){public void request_finished(int result){System.err.println("[TILE EXTENDER] Nine-slot configuration result="+result);if(result!=0)migrating=false;}},api.factory().createTileContainerSeat_Builder().createTileContainerSeatList(expanded));
    }
    static CioIntent extraIntent(CioIntent[] intents,int slot,String stored,boolean supported){
        if(stored.isEmpty())return supported?availableIntent(intents,"SEAT-Factory"+EXTRA_CUSTOM[slot-6]+"Tile_"+slot):null;
        if(NativePerformance.isCustomTileName(stored,slot)){
            // These are saved choices. The Home listener supplies the stock view
            // on unsupported skins without discarding the slot or its subpage.
            for(CioIntent intent:intents)if(intent!=null&&stored.equals(intent.getCioIntentName()))return intent;
            return null;
        }
        return availableIntent(intents,stored);
    }
    static CioIntent availableIntent(CioIntent[] intents,String name){
        for(CioIntent intent:intents){
            if(intent!=null&&name.equals(intent.getCioIntentName())&&intent.isAvailable())return intent;
        }
        return null;
    }
    private static final Properties sessionExtras=new Properties();
    private static void remember(TileContainerSeat.List tiles,CioDictionary dictionary){
        for(TileContainerSeat tile:tiles.toArray())if(tile.getPosition()>=6&&tile.getPosition()<9){CioIntent intent=dictionary.getCioIntent(tile.getCioIntentId());if(intent==null)continue;
            synchronized(sessionExtras){sessionExtras.setProperty(tile.getPosition()+".tile",intent.getCioIntentName());sessionExtras.setProperty(tile.getPosition()+".page",Integer.toString(tile.getPage()));}}
    }
    private static Path extraFile(){return Paths.get(System.getProperty("moi3.local.root","")+"/tmp/desktop-extra-tiles.properties");}
    private static void saveExtras(TileContainerSeat.List tiles,CioDictionary dictionary)throws Exception{
        StringBuilder text=new StringBuilder();
        for(TileContainerSeat tile:tiles.toArray())if(tile.getPosition()>=6&&tile.getPosition()<9){CioIntent intent=dictionary.getCioIntent(tile.getCioIntentId());if(intent==null)return;
            text.append(tile.getPosition()).append(".tile=").append(intent.getCioIntentName()).append('\n').append(tile.getPosition()).append(".page=").append(tile.getPage()).append('\n');}
        String next=text.toString();if(next.equals(savedExtras))return;
        Path file=extraFile(),temp=file.resolveSibling(file.getFileName()+".next");Files.write(temp,next.getBytes("UTF-8"));Files.move(temp,file,StandardCopyOption.REPLACE_EXISTING);savedExtras=next;
    }
}
