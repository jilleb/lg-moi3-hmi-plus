package moi3.performance;

import de.vw.mib.app.appadapter.*;
import de.vw.mib.app.appadapter.modelapi.ModelApiService;
import de.vw.mib.asl.clientapi.homescreen2.seat.*;
import de.vw.mib.cio.*;

/** The tile owns its creation identity and page writes; no Driving-data adapter is reused. */
public final class NativePerformanceAdapter extends AbstractAppAdapter implements CioExecutor {
    private final AppAdapterSystemServices services;
    private int slot;int page;private long identity;private NativeTileSpec spec;
    private boolean writing;private Integer pending;
    public NativePerformanceAdapter(AppAdapterSystemServices services){super(services);this.services=services;}
    public ModelApiService[] getModelApiServices(){return new ModelApiService[0];}
    public CioExecutor getCioExecutor(){return this;}
    public boolean onCioIntentRegistration(ContentInformationObject cio){
        if(spec!=null&&spec.key(slot).equals(cio.getCioIntentName()))PerformanceExtension.applyAvailability(cio,spec,supported());
        return false;
    }
    public void init(int id,String name){slot=id;spec=NativeTileSpec.forApp(services.getAppName());NativePerformance.adapters.put(spec.key(slot),this);}
    public void start(){}
    public void ready(){
        for(CioIntent cio:services.getCioDictionary().getCioIntents("CreateHostedApp","SEATTile"))if(spec.key(slot).equals(cio.getCioIntentName())) {
            identity=cio.getCioIntentId();
            readSavedPage();
            if(cio instanceof ContentInformationObject){ContentInformationObject mutable=(ContentInformationObject)cio;mutable.setCustomTextOfVisualization(spec.displayTitle());
                PerformanceExtension.applyAvailability(mutable,spec,supported());
                String icon=TileIcons.uri(spec.label);if(icon!=null)mutable.setCustomDynamicImage(icon);}
        }
    }
    private void readSavedPage(){
        HomescreenSeatApi api=api();
        if(api==null||!api.attributes().isHomescreenSeatValid())return;
        TileContainerSeat.List tiles=api.attributes().getHomescreenSeat();
        if(tiles==null)return;
        for(TileContainerSeat tile:tiles.toArray())if(tile.getPosition()==slot&&tile.getCioIntentId()==identity&&tile.isPageSet()){
            page=spec.normalize(tile.getPage());
            return;
        }
    }
    public void stop(){NativePerformance.adapters.remove(spec.key(slot),this);}
    private HomescreenSeatApi api(){return services.getASLClientAPIRegistry().getAPI(HomescreenSeatApi.class,0);}
    private boolean supported(){return HostedTileSkin.supportsTiles(HostedTileSkin.active(services.getConfigurationManager()));}
    public void execute(ContentInformationObject cio,CioActionParameters parameters){
        if(cio.getActionId()!=1||!supported())return;
        if(parameters.hasValue("pages")) {
            if(!PerformanceExtension.enabled(spec.label)||!spec.hasVisiblePages())return;
            long selected=parameters.getLong("intentId");
            if(identity==0)ready();
            if(selected!=identity)throw new IllegalArgumentException("Native Performance creation identity mismatch");
            write(0,true);
        }
        if(parameters.hasValue("page")) {page=spec.normalize(parameters.getInt("page"));NativePerformance.restore(spec,slot,page);}
    }
    static int normalize(int page){return page>=0&&page<3?page:0;}
    long identity(){return identity;}
    boolean hasPendingWrite(){return writing;}
    void save(int selected){if(!supported())return;selected=spec.normalize(selected);if(page==selected)return;page=selected;write(selected,false);}
    private void write(final int value,boolean selection){
        if(!supported()||DesktopCleanup.active())return;
        HomescreenSeatApi api=api();if(api==null||!api.attributes().isHomescreenSeatValid()||identity==0)return;
        if(writing){pending=value;return;}
        TileContainerSeat.List list=api.attributes().getHomescreenSeat();if(list==null)return;
        TileContainerSeat[] copy=list.toArray();boolean found=false;
        for(int i=0;i<copy.length;i++)if(copy[i].getPosition()==slot) {
            if(!selection&&copy[i].getCioIntentId()!=identity)return;
            copy[i]=api.factory().createTileContainerSeat_Builder().copy(copy[i]).setCioIntentId(identity).setPage(value).createTileContainerSeat();found=true;
        }
        if(!found)return;page=value;writing=true;
        api.requests().setHomescreenSeat(new HomescreenSeatApi.Response.Adapter(){public void request_finished(int result){
            writing=false;System.err.println("[NATIVE PERFORMANCE] Saved slot="+slot+" page="+value+" result="+result);
            Integer next=pending;pending=null;if(result==0&&next!=null)write(next,false);
        }},api.factory().createTileContainerSeat_Builder().createTileContainerSeatList(copy));
        NativePerformance.restore(spec,slot,value);
    }
}
