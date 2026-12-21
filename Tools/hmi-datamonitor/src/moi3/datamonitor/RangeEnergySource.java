package moi3.datamonitor;

import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;
import de.vw.mib.asl.framework.api.dsiproxy.DSIProxyFactory;
import de.vw.mib.asl.framework.api.dsiproxy.DSIServiceStateListener;
import org.dsi.ifc.careco.DSICarEco;
import org.dsi.ifc.careco.DSICarEcoListener;
import org.dsi.ifc.careco.RangeDataResidualEnergy;
import java.util.Set;
import java.util.function.Supplier;

/** Current RangeData readings, available only while a consumer requests them. */
final class RangeEnergySource {
    static final String FUEL="fuel.remaining", ENERGY="battery.remainingEnergy";
    private static final int[] ATTRIBUTES={DSICarEco.ATTR_RDRESIDUALENERGY1,DSICarEco.ATTR_RDRESIDUALENERGY2};
    private final SignalBook book;
    private final Supplier<DSIProxy> access;
    private Binding binding;
    private long retryAt;

    RangeEnergySource(SignalBook book){this(book,()->DSIProxyFactory.getDSIProxyAPI().getDSIProxy());}

    RangeEnergySource(SignalBook book,Supplier<DSIProxy> access){
        this.book=book;
        this.access=access;
        book.define(FUEL,"Remaining fuel","DSI.CarEco.RDResidualEnergy1");
        book.define(ENERGY,"Remaining HV energy","DSI.CarEco.RDResidualEnergy2");
    }

    void reconcile(Set<String> demand){
        boolean needed=demand.contains(FUEL)||demand.contains(ENERGY);
        if(binding!=null&&(!needed||!binding.active)){
            binding.close();
            binding=null;
        }
        if(!needed){retryAt=0;return;}
        long now=VehicleSources.now();
        if(binding!=null||now<retryAt)return;
        retryAt=now+5000;
        try {
            DSIProxy proxy=access.get();
            if(proxy==null)throw new IllegalStateException("DSI proxy unavailable");
            binding=new Binding(proxy);
            binding.open();
        }catch(Exception|LinkageError error){
            if(binding!=null){binding.close();binding=null;}
            waiting("RangeData unavailable: "+error.getClass().getSimpleName());
        }
    }

    private void waiting(String note){
        book.waiting(FUEL,note);
        book.waiting(ENERGY,note);
    }

    private final class Binding implements DSICarEcoListener,DSIServiceStateListener {
        private final DSIProxy proxy;
        private DSICarEco service;
        private volatile boolean active=true;

        Binding(DSIProxy proxy){this.proxy=proxy;}

        void open(){
            waiting("RangeData; awaiting callback");
            service=(DSICarEco)proxy.getService(null,DSICarEco.class);
            if(service==null)throw new IllegalStateException("DSICarEco unavailable");
            proxy.addServiceStateListener(DSICarEco.class,0,this);
            proxy.addResponseListener(null,DSICarEcoListener.class,this);
            service.setNotification(ATTRIBUTES,this);
        }

        @Override public void updateRDResidualEnergy1(RangeDataResidualEnergy value,int flag){
            accept(FUEL,"L",DSICarEco.RDENERGYUNIT_LITER,value,flag);
        }

        @Override public void updateRDResidualEnergy2(RangeDataResidualEnergy value,int flag){
            accept(ENERGY,"kWh",DSICarEco.RDENERGYUNIT_KWH,value,flag);
        }

        private synchronized void accept(String id,String unit,int expectedUnit,RangeDataResidualEnergy value,int flag){
            if(!active)return;
            // The DSI value is in physical units. RangeData reserves BAP words 0xfff0 and above.
            boolean valid=flag==ATTRVALIDFLAG_VALID&&value!=null&&value.unit==expectedUnit&&
                Float.isFinite(value.value)&&value.value>=0&&value.value<0xfff0*0.05f;
            String detail=value==null?"no energy object":"unit="+value.unit+" state="+value.state;
            book.observeSubscription(id,value==null?null:value.value,unit,valid,
                "RangeData "+detail+" validFlag="+flag,VehicleSources.now());
        }

        @Override public void registered(String name,int instance){}

        @Override public void unregistered(String name,int instance){
            if(instance==0&&DSICarEco.class.getName().equals(name))invalidate();
        }

        private synchronized void invalidate(){
            if(!active)return;
            active=false;
            book.pause(FUEL);
            book.pause(ENERGY);
        }

        void close(){
            invalidate();
            try {if(service!=null)service.clearNotification(ATTRIBUTES,this);}
            catch(RuntimeException|LinkageError error){report(error);}
            try {proxy.removeResponseListener(null,DSICarEcoListener.class,this);}
            catch(RuntimeException|LinkageError error){report(error);}
            try {proxy.removeServiceStateListener(DSICarEco.class,0,this);}
            catch(RuntimeException|LinkageError error){report(error);}
        }

        private void report(Throwable error){
            System.err.println("[RANGE DATA] unsubscribe: "+error.getClass().getSimpleName());
        }
    }
}
