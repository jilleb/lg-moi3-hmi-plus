package moi3.performance;

import com.lge.mib3oi.dsi.base.ServiceManager;
import de.vw.mib.asl.clientapi.ASLClientAPIRegistry;
import de.vw.mib.asl.clientapi.homescreen2.seat.*;
import de.vw.mib.asl.framework.api.persistence.ASLPersistenceFactory;
import de.vw.mib.asl.framework.api.persistence.AslPersistenceSyncApi;
import de.vw.mib.asl.framework.api.persistence2.AbstractPersistable;
import de.vw.mib.asl.framework.api.persistence2.PersistenceModule;
import de.vw.mib.asl.framework.internal.persistence.internal.db.AbstractRecord;
import de.vw.mib.asl.framework.internal.persistence.internal.persistence2.PersistenceKeyUtil;
import de.vw.mib.asl.framework.internal.persistence.internal.persistence2.PersistableService;
import de.vw.mib.asl.framework.internal.persistence.internal.persistence2.impl.ModuleDescriptor;
import de.vw.mib.asl.framework.internal.persistence.internal.servicesprovider.PersistenceServices;
import de.vw.mib.asl.framework.internal.persistence.internal.servicesprovider.PersistenceServicesProvider;
import de.vw.mib.asl.homescreenseat.persistence.PersistedHomescreenSeat;
import de.vw.mib.asl.homescreenseat.persistence.PersistedTileSeat;
import de.vw.mib.cio.*;
import org.osgi.framework.ServiceReference;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** Restore the factory six-slot desktop through native, profile-aware persistence before uninstall. */
public final class DesktopCleanup {
    private static final int STOCK_SLOTS=6;
    // The .153 factory reset service enumerates persisted HMI profiles 1 through 7.
    private static final int LAST_PROFILE=7;
    private static Job job;
    private DesktopCleanup(){}

    public static boolean active(){return job!=null;}

    private static Path directory(){
        String explicit=System.getProperty("hmiplus.control.directory", "");
        return Paths.get(!explicit.isEmpty()?explicit:Boolean.getBoolean("moi3.oncar")?"/run/hmiplus":System.getProperty("moi3.local.root", "")+"/tmp/hmiplus");
    }

    static void tick(CioDictionary dictionary){
        try {
            Path request=directory().resolve("desktop-cleanup.request");
            if(!Files.isRegularFile(request,LinkOption.NOFOLLOW_LINKS)||Files.size(request)>80){job=null;return;}
            String id=new String(Files.readAllBytes(request),StandardCharsets.US_ASCII).trim();
            if(!id.matches("[a-f0-9]{32}")){job=null;return;}
            if(job==null||!id.equals(job.id))job=new Job(id);
            if(!job.finished&&dictionary!=null)job.advance(dictionary);
        }catch(Exception failure){
            if(job!=null&&!job.finished){
                System.err.println("[DESKTOP CLEANUP] "+failure);
                try{job.report("failed");}catch(Exception ignored){}
            }
        }
    }

    private static HomescreenSeatApi api(){
        ServiceReference ref=ServiceManager.bundleContext.getServiceReference(ASLClientAPIRegistry.class.getName());
        if(ref==null)return null;
        ASLClientAPIRegistry registry=(ASLClientAPIRegistry)ServiceManager.bundleContext.getService(ref);
        return registry==null?null:registry.getAPI(HomescreenSeatApi.class,0);
    }

    private static long[] factoryIds(CioDictionary dictionary){
        CioIntent[] intents=dictionary.getCioIntents("CreateHostedApp","SEATTile");
        if(intents==null)return null;
        long[] ids=new long[STOCK_SLOTS];
        for(CioIntent intent:intents)if(intent!=null&&intent.isAvailable())
            for(int slot=0;slot<STOCK_SLOTS;slot++)if(("SEAT-CarTile_"+slot).equals(intent.getCioIntentName()))ids[slot]=intent.getCioIntentId();
        return ids;
    }

    private static boolean custom(CioDictionary dictionary,int slot,long id){return NativePerformance.isCustomTile(dictionary.getCioIntent(id),slot,id);}

    static TileContainerSeat[] factoryLayout(HomescreenSeatApi api,TileContainerSeat.List source,CioDictionary dictionary,long[] stock){
        TileContainerSeat[] result=new TileContainerSeat[STOCK_SLOTS];
        for(TileContainerSeat entry:source.toArray()){
            int slot=entry.getPosition();
            if(slot>=STOCK_SLOTS&&slot<9)continue;
            if(slot<0||slot>=STOCK_SLOTS||result[slot]!=null)return null;
            if(custom(dictionary,slot,entry.getCioIntentId())){
                if(stock[slot]==0)return null;
                result[slot]=api.factory().createTileContainerSeat_Builder().copy(entry).setCioIntentId(stock[slot]).setPage(0).createTileContainerSeat();
            }else result[slot]=entry;
        }
        for(TileContainerSeat tile:result)if(tile==null)return null;
        return result;
    }

    private static boolean same(TileContainerSeat[] expected,TileContainerSeat.List actual){
        if(actual==null||actual.size()!=expected.length)return false;
        boolean[] seen=new boolean[expected.length];
        for(TileContainerSeat tile:actual.toArray()){
            int slot=tile.getPosition();
            if(slot<0||slot>=expected.length||seen[slot]||tile.getCioIntentId()!=expected[slot].getCioIntentId()||tile.getPage()!=expected[slot].getPage())return false;
            seen[slot]=true;
        }
        return true;
    }

    /** Inactive profiles are accessed by the supplier's profile-specific reader, without changing user profiles. */
    static boolean cleanPersisted(PersistedHomescreenSeat root,CioDictionary dictionary,long[] stock){
        List tiles=root.getTiles();boolean changed=false;
        for(int i=tiles.size()-1;i>=0;i--){
            PersistedTileSeat tile=(PersistedTileSeat)tiles.get(i);int slot=tile.getPosition();
            if(slot>=STOCK_SLOTS&&slot<9){tiles.remove(i);changed=true;}
            else if(slot>=0&&slot<STOCK_SLOTS&&custom(dictionary,slot,tile.getCioIntentId())){
                if(stock[slot]==0)throw new IllegalStateException("Factory Car tile unavailable for slot "+slot);
                tile.setCioIntentId(stock[slot]);tile.setPage(0);changed=true;
            }
        }
        return changed;
    }

    private static boolean clean(PersistedHomescreenSeat root,CioDictionary dictionary){
        for(Object value:root.getTiles()){
            PersistedTileSeat tile=(PersistedTileSeat)value;int slot=tile.getPosition();
            if(slot>=STOCK_SLOTS&&slot<9||custom(dictionary,slot,tile.getCioIntentId()))return false;
        }
        return true;
    }

    private static boolean canClean(PersistedHomescreenSeat root,CioDictionary dictionary,long[] stock){
        for(Object value:root.getTiles()){
            PersistedTileSeat tile=(PersistedTileSeat)value;int slot=tile.getPosition();
            if(slot>=0&&slot<STOCK_SLOTS&&stock[slot]==0&&custom(dictionary,slot,tile.getCioIntentId()))return false;
        }
        return true;
    }

    private static final class Job {
        final String id;
        boolean finished,submitted,flushed;
        int response=-1,profile=-1;
        TileContainerSeat[] expected;
        long[] stock;
        PersistenceServices services;
        PersistenceModule module;
        final Map<Integer,PersistedHomescreenSeat> profiles=new LinkedHashMap<>();
        final Set<Integer> changed=new HashSet<>();
        Job(String id){this.id=id;}

        void advance(CioDictionary dictionary)throws Exception{
            HomescreenSeatApi api=api();
            if(api==null||!api.attributes().isHomescreenSeatValid())return;
            AslPersistenceSyncApi sync=ASLPersistenceFactory.getPersistenceApi().getPersistenceSyncApi();
            if(sync.isProfileChangeRunning())return;
            int selected=sync.getActiveProfile();
            if(selected<1||selected>LAST_PROFILE)return;
            if(submitted&&selected!=profile){job=new Job(id);return;}
            if(!submitted){
                if(NativeTileMigration.hasPendingWrite()||NativePerformance.hasPendingTileWrites())return;
                stock=factoryIds(dictionary);if(stock==null)return;
                TileContainerSeat.List current=api.attributes().getHomescreenSeat();if(current==null)return;
                expected=factoryLayout(api,current,dictionary,stock);if(expected==null)return;
                services=PersistenceServicesProvider.getPersistenceServices();
                for(Object value:services.getModuleDescriptorRegistry().getDescriptors()){
                    PersistenceModule candidate=((ModuleDescriptor)value).getPersistenceModule();
                    if(candidate!=null&&"HomescreenSeat".equals(candidate.getName())){module=candidate;break;}
                }
                if(module==null||!module.isUserSpecific())return;
                PersistableService persistence=services.getPersistableService();
                profile=selected;
                for(int number=1;number<=LAST_PROFILE;number++)profiles.put(number,(PersistedHomescreenSeat)persistence.loadPersistable(module,1,(byte)number));
                for(PersistedHomescreenSeat root:profiles.values())if(!canClean(root,dictionary,stock))return;
                submitted=true;
                if(same(expected,current))response=0;
                else {
                    changed.add(profile);
                    api.requests().setHomescreenSeat(new HomescreenSeatApi.Response.Adapter(){
                        @Override public void request_finished(int result){response=result;}
                    },api.factory().createTileContainerSeat_Builder().createTileContainerSeatList(expected));
                }
                return;
            }
            if(response<0)return;
            if(response!=0){report("failed");return;}
            if(!same(expected,api.attributes().getHomescreenSeat())||!clean(profiles.get(profile),dictionary))return;
            if(!flushed){
                for(Map.Entry<Integer,PersistedHomescreenSeat> entry:profiles.entrySet())if(entry.getKey()!=profile&&cleanPersisted(entry.getValue(),dictionary,stock))changed.add(entry.getKey());
                sync.flushDatabase(false);
                flushed=true;
                return;
            }
            for(PersistedHomescreenSeat root:profiles.values())if(!clean(root,dictionary))return;
            int namespace=services.getPersistenceKeyProvider().retrieveNamespace(module.getName());
            for(Map.Entry<Integer,PersistedHomescreenSeat> entry:profiles.entrySet()){
                int number=entry.getKey();PersistedHomescreenSeat root=entry.getValue();
                if(((AbstractPersistable)root).isDirty())return;
                if(!changed.contains(number)&&root.getTiles().isEmpty())continue;
                AbstractRecord record=services.getApiPersDb().getCachedRecord(namespace,PersistenceKeyUtil.calcUserKey(1,(byte)number));
                if(record==null?changed.contains(number):services.getApiPersDb().isRecordDirty(record))return;
            }
            report("done");
        }

        void report(String state)throws Exception{
            Path result=directory().resolve("requests").resolve("desktop-cleanup-"+id+".result");
            Path temp=Files.createTempFile(result.getParent(),".desktop-cleanup-",".tmp");
            try{
                Files.write(temp,(state+"\n").getBytes(StandardCharsets.US_ASCII));
                Files.move(temp,result,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
                finished=true;
                System.err.println("[DESKTOP CLEANUP] "+state+" profiles="+profiles.size());
            }finally{Files.deleteIfExists(temp);}
        }
    }
}
