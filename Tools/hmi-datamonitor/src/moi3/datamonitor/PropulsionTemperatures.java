package moi3.datamonitor;

import de.vw.mib.rsi.RsiSubscription;
import de.vw.mib.rsi.framework.lowlevel.*;
import java.util.*;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Supplier;

/** Read-only RSI subscriptions, one name-filtered resource per visible temperature. */
final class PropulsionTemperatures {
    private static final long REFRESH_MS=5000;
    private static final Map<String,String> NAMES=new HashMap<String,String>();
    static {NAMES.put("oil","primaryEngineOilTemperatureIndication");NAMES.put("coolant","primaryEngineCoolantTemperatureIndication");}
    private final SignalBook book;private final Supplier<RsiAccess> access;
    private final Map<String,Binding> bindings=new ConcurrentHashMap<String,Binding>();
    private final Map<String,Long> retry=new HashMap<String,Long>();
    PropulsionTemperatures(SignalBook book){this(book,()->(RsiAccess)DataMonitor.service(RsiAccess.class.getName()));}
    PropulsionTemperatures(SignalBook book,Supplier<RsiAccess> access){this.book=book;this.access=access;}
    void reconcile(Set<String> demand) {
        for(String id:new ArrayList<String>(bindings.keySet()))if(!demand.contains(id)){
            Binding binding=bindings.remove(id);binding.close();book.pause(id);retry.remove(id);
        }
        long now=VehicleSources.now();
        for(String id:NAMES.keySet())if(demand.contains(id)&&!bindings.containsKey(id)&&now>=retry.getOrDefault(id,0L)){
            retry.put(id,now+5000);Binding binding=new Binding(id);bindings.put(id,binding);book.waiting(id,"RSI propulsion; awaiting value");
            try{binding.open();}catch(Exception|LinkageError unavailable){binding.close();bindings.remove(id,binding);book.note(id,"RSI unavailable: "+unavailable.getClass().getSimpleName());}
        }
        // RSI subscriptions are the primary source. A bounded read keeps a visible slow
        // temperature current if a subscription silently stops delivering callbacks.
        for(Binding binding:bindings.values())binding.refresh(now);
    }
    private final class Binding {
        final String id;volatile boolean active=true;boolean reported,subscribedValue;RsiSubscription<RsiResource> subscription;
        RsiAccess api;RsiParams params;long lastUpdate,lastRead,callbackGeneration;long readGeneration;
        Binding(String id){this.id=id;}
        boolean live(){return active&&bindings.get(id)==this;}
        void open(){
            api=access.get();if(api==null)throw new IllegalStateException("RSI service unavailable");
            params=new RsiParamsCreator().setPropertySearch("name="+NAMES.get(id)).setLimit(1).create();
            subscription=api.subscribeToResource("propulsion","valueIndications",params);
            subscription.thenAccept(rows->accept(rows,false));
            subscription.onError(error->{synchronized(this){if(live())book.note(id,"RSI reconnect: "+error.getClass().getSimpleName());}});
            read(VehicleSources.now());
        }
        synchronized void refresh(long now){if(!live()||api==null||now-lastRead<REFRESH_MS||now-lastUpdate<REFRESH_MS)return;read(now);}
        private synchronized void read(long now){
            lastRead=now;long generation=++readGeneration,startedAfter=callbackGeneration;
            try{api.readResource("propulsion","valueIndications",params)
                .thenAccept(rows->acceptRead(rows,generation,startedAfter))
                .onError(error->{synchronized(this){if(live()&&generation==readGeneration)book.note(id,"RSI read: "+error.getClass().getSimpleName());}});
            }catch(RuntimeException error){if(live())book.note(id,"RSI read: "+error.getClass().getSimpleName());}
        }
        synchronized void acceptRead(RsiResource rows,long generation,long startedAfter){
            if(generation!=readGeneration||callbackGeneration!=startedAfter)return;
            accept(rows,true);
        }
        synchronized void accept(RsiResource rows,boolean initial){if(!live()||rows==null)return;for(Map<String,Object> row:rows)if(NAMES.get(id).equals(row.get("name"))){if(!initial){subscribedValue=true;lastUpdate=VehicleSources.now();callbackGeneration++;}observe(id,row);if(!reported){SignalBook.Signal sample=book.signal(id);System.err.println("[PROPULSION TEMPERATURE] "+id+" value="+sample.raw+" unit="+sample.unit+" valid="+sample.valid);reported=true;}break;}}
        void close(){synchronized(this){active=false;}if(subscription!=null)try{subscription.unsubscribe();}catch(RuntimeException failure){System.err.println("[PROPULSION TEMPERATURE] unsubscribe: "+failure.getClass().getSimpleName());}}
    }
    void observe(String id,Map<String,Object> row){
        Object raw=row.get("currentValue"),unit=row.get("unitTemperature"),state=row.get("specialState");
        if(state==RsiHelper.UNDEFINED)state=null;
        boolean valid=raw instanceof Number&&Double.isFinite(((Number)raw).doubleValue())&&("C".equals(unit)||"F".equals(unit));
        if(state!=null&&!state.toString().isEmpty()&&!Arrays.asList("valid","normal","ok").contains(state.toString()))valid=false;
        if(valid){double n=((Number)raw).doubleValue();Object min=row.get("minValue"),max=row.get("maxValue");if(min instanceof Number&&n<((Number)min).doubleValue()||max instanceof Number&&n>((Number)max).doubleValue())valid=false;}
        book.bounds(id,row.get("minValue"),row.get("maxValue"),unit instanceof String?(String)unit:"");
        book.observe(id,raw,unit instanceof String?(String)unit:"?",valid,true,"RSI propulsion/"+NAMES.get(id)+" specialState="+String.valueOf(state),VehicleSources.now());
    }
}
