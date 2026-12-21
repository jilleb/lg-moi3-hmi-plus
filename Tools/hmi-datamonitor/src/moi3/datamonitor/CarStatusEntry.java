package moi3.datamonitor;

import de.vw.mib.cio.*;
import de.vw.mib.cio.framework.CioVisualizationService;
import de.vw.mib.widgets.models.*;
import de.vw.mib.widgets.TouchArea;
import de.vw.mib.graphics.Insets;
import de.vw.mib.graphics.image.Image;
import de.vw.mib.graphics.image.ScaleImage;
import de.vw.mib.widgets.controller.AbstractWidgetController;
import de.vw.mib.widgets.params.TouchAreaParams;
import de.vw.mib.widgets.ui.TouchAreaUI;
import de.vw.mib.event.*;
import java.lang.reflect.Field;
import java.util.Arrays;

/** Register with the factory car tab bar; no widget replacement or supplier override. */
final class CarStatusEntry {
    private CioIntent provider;
    private final String identity;private volatile String label;private final int installedSlot;
    private ContentInformationObject registeredAction;
    private Image menuIcon;
    private String hostedApp;private String stage="new";
    String stage(){return stage;}
    boolean isHosted(){return hostedApp!=null;}
    void hosted(String app){hostedApp=app;}
    boolean active(){return registeredAction!=null&&registeredAction.isActive();}
    // ScaleImage takes the skin bitmap ID, not the generated getImage() logical ID.
    void icon(int bitmapId){
        if(menuIcon==null||menuIcon.getCurrentImage().getImageId()!=bitmapId)
            menuIcon=new Image(new ScaleImage(bitmapId,new Insets(),ScaleImage.SCALEMODE_INTERPOLATE));
    }
    CarStatusEntry(String identity,String label,int slot){this.identity=identity;this.label=label;this.installedSlot=slot;}
    void label(String value){if(!label.equals(value)){label=value;if(registeredAction!=null)registeredAction.setCustomTextOfVisualization(value);}}
    void tick(Object[] views,Runnable open)throws Exception {
        CioFactory factory=(CioFactory)DataMonitor.service(CioFactory.class.getName());
        CioDictionary dictionary=(CioDictionary)DataMonitor.service(CioDictionary.class.getName());
        CioDispatcher dispatcher=(CioDispatcher)DataMonitor.service(CioDispatcher.class.getName());
        stage="services";if(factory==null||dictionary==null||dispatcher==null)return;
        CioIntent registration=dictionary.getCioIntent("RegisterTabBarContent","CarDesktop");
        stage="desktop-registration";if(registration==null)return;
        int slot=-1;ContainerModel sidebar=null;
        for(Object view:views)if(view instanceof WidgetModel) {
            WidgetModel tab=find((WidgetModel)view,"TABBAR_MAIN");
            if(tab!=null&&tab.getQualifiedName().contains(".ScreenArea_CarDesktopTabbar.")) {
                if(registration==provider){stage="registered";hitArea((ContainerModel)tab,installedSlot,open);if(hostedApp!=null&&registeredAction!=null)registeredAction.setActive(CarScreens.visible(hostedApp));return;}
                sidebar=(ContainerModel)tab;
                for(int i=installedSlot;i<=installedSlot;i++) {
                    WidgetModel container=find(tab,"ContainerButton"+i);
                    WidgetModel button=container==null?null:find(container,"Button");
                    WidgetModel text=container==null?null:find(container,"TextArea");
                    boolean owned=hostedApp!=null?registeredAction!=null:text instanceof TextAreaModel&&label.equals(((TextAreaModel)text).get_text());
                    if(button!=null&&(owned||!button.is_visible())){slot=i;break;}
                }
            }
            if(slot>=0)break;
        }
        stage="free-slot";if(slot<0)return;
        CioIntent source=null,bind=null;
        for(CioIntent intent:dictionary.getCioIntents("TabBarButtonAction")) {
            Object definition=DataMonitor.call(intent,"getAppDefinition");
            if("CarBoardComputer".equals(DataMonitor.call(definition,"getAppName"))&&intent.isAvailable()){source=intent;break;}
        }
        stage="source-action";if(source==null)return;
        Object definition=DataMonitor.call(source,"getAppDefinition");
        String app=String.valueOf(DataMonitor.call(definition,"getAppName"));
        String instance=String.valueOf(DataMonitor.call(definition,"getAppInstanceName"));
        for(CioIntent intent:dictionary.getCioIntents("BindHostedApp")) {
            Object owner=DataMonitor.call(intent,"getAppDefinition");
            if((hostedApp==null?app:hostedApp).equals(DataMonitor.call(owner,"getAppName"))&&(hostedApp==null?instance:hostedApp).equals(DataMonitor.call(owner,"getAppInstanceName"))){bind=intent;break;}
        }
        stage="bind:"+hostedApp;if(bind==null)return;
        long visualizationId=0;
        if(hostedApp!=null){
            NativeCarScreenGate gate=CarScreens.gate(hostedApp);
            CioVisualizationService visuals=(CioVisualizationService)DataMonitor.service(CioVisualizationService.class.getName());
            stage="visualization";if(gate==null||visuals==null)return;
            visualizationId=gate.menuVisualization(visuals,source.getVisualizationId(),menuIcon,()->label);
            if(visualizationId==0)return;
        }
        ContentInformationObject action=registeredAction;
        if(action==null){action=factory.createCio(hostedApp==null?app:hostedApp,hostedApp==null?instance:hostedApp)
            .setCioName("Moi3"+identity+"CarStatus").setCioIntentName("Moi3"+identity+"CarStatus")
            .register("TabBarButtonAction",identity,new CioExecutor(){
                public void execute(ContentInformationObject cio,CioActionParameters args){if(hostedApp!=null)cio.setActive(true);else open.run();}
                public boolean onCioIntentRegistration(ContentInformationObject cio){return true;}
            });
        if(hostedApp==null)inheritVisualization(source,action);else setVisualization(action,visualizationId);
        action.setCustomTextOfVisualization(label);action.setAvailable(true);
        registeredAction=action;
        }stage="registered";
        CioActionParameters parameters=factory.createActionParameters(registration)
            .setString("ActionName","CarDesktopTabAction"+slot)
            .setCioIntent("ActionCio",(CioIntent)action).setCioIntent("BindHostedAppCio",bind)
            .setCioIntent("DigitCio",null).setBoolean("AvoidAppRebinds",true).finishActionParams();
        dispatcher.dispatch(registration,parameters);provider=registration;
        hitArea(sidebar,slot,open);
        System.err.println("[DATA MONITOR] Registered native CarDesktop sidebar slot "+slot+" for "+label);
    }
    private void hitArea(ContainerModel sidebar,int slot,Runnable open) {
        if(sidebar==null||slot<0)return;
        WidgetModel container=find(sidebar,"ContainerButton"+slot);
        WidgetModel button=container==null?null:find(container,"Button");
        if(button==null)return;
        if(hostedApp==null&&menuIcon!=null&&button instanceof ButtonModel){
            ButtonModel model=(ButtonModel)button;
            Image[] current=model.get_imagesStateSecondary();
            Image[] states=new Image[Math.max(18,current==null?0:current.length)];
            Arrays.fill(states,menuIcon);model.set_imagesStateSecondary(states);
            WidgetModel icon=find(container,"Icon");
            if(icon instanceof StaticImageModel)((StaticImageModel)icon).set_image(menuIcon);
        }
        if(hostedApp!=null)return; // Native button -> CarDesktop router -> TabBarService -> BindHostedApp.
        String name=identity+"_CarStatus_HitArea";
        WidgetModel target=find(sidebar,name);
        if(target==null) {
            TouchAreaParams params=new TouchAreaParams();params.width=button.get_width();params.height=button.get_height();params.layoutable=false;
            TouchArea area=new TouchArea();area.init(params,name,0);area.setUI(new TouchAreaUI());
            // Factory CarDesktop maps only its configured context indexes. Consume this new
            // entry's touches before that fixed router; retain the actual native button visuals.
            area.setController(new AbstractWidgetController(){
                public boolean consumeHMIEvent(HMIEvent event,String eventName){return false;}
                public boolean consumeTouchEvent(TouchEvent event){if(event.getType()==TouchEvent.CLICK)open.run();return true;}
            });
            WidgetModel[] children=sidebar.getChildren(),updated=Arrays.copyOf(children,children.length+1);updated[children.length]=area;
            sidebar.setChildren(updated);area.init(sidebar.getView());area.activate();target=area;
        }
        target.set_x(button.getAbsX()-sidebar.getAbsX());target.set_y(button.getAbsY()-sidebar.getAbsY());
        target.set_width(button.get_width());target.set_height(button.get_height());target.set_visible(button.is_visible());
    }
    private static void setVisualization(Object action,long id)throws Exception {
        for(Class<?> type=action.getClass();type!=null;type=type.getSuperclass())try{
            Field field=type.getDeclaredField("visualizationIds");field.setAccessible(true);field.set(action,new long[]{id});return;
        }catch(NoSuchFieldException ignored){}
        throw new NoSuchFieldException("CIO visualizationIds");
    }
    private static void inheritVisualization(Object source,Object target)throws Exception {
        for(Class<?> type=source.getClass();type!=null;type=type.getSuperclass())try {
            Field field=type.getDeclaredField("visualizationIds");field.setAccessible(true);
            field.set(target,((long[])field.get(source)).clone());return;
        }catch(NoSuchFieldException absent){}
        throw new NoSuchFieldException("CIO visualizationIds");
    }
    private static WidgetModel find(WidgetModel root,String name) {
        if(name.equals(root.get_name()))return root;
        if(root instanceof ContainerModel)for(WidgetModel child:((ContainerModel)root).getChildren()) {
            WidgetModel result=find(child,name);if(result!=null)return result;
        }
        return null;
    }
}
