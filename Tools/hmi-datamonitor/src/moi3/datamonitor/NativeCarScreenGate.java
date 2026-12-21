package moi3.datamonitor;
import de.vw.mib.app.*;
import de.vw.mib.cio.framework.CioVisualizationService;
import de.vw.mib.graphics.image.Image;
import de.vw.mib.app.framework.AppDefinition;
import de.vw.mib.app.internal.AppSystemServices;
import de.vw.mib.hmi.internal.CommonHmiServices;
import de.vw.mib.sm.internal.StatemachineServices;
import de.vw.mib.desktop.view.MainViewMetaInfo;
import de.vw.mib.sm.MainStatemachineContext;
import de.vw.mib.viewmanager.internal.ViewHandler;
import de.vw.mib.widgets.*;
import de.vw.mib.widgets.models.*;
import de.vw.mib.widgets.params.ViewParams;
import de.vw.mib.widgets.ui.ViewUI;
import de.vw.mib.event.*;
import de.vw.mib.animation.control.AnimatedPropertiesAccessor;
import de.vw.mib.threads.MIBInvoker;
import java.util.*;

/** A framework-owned main view. No desktop-root children or synthetic touch targets. */
public abstract class NativeCarScreenGate implements AppUIGate {
 private final String appName,viewName;private final MIBInvoker statemachine;private final CarScreenVisualization menu;private final AppDefinition definition;private String phase="constructed";private AppLifecycleService lifecycle;private AppUIService ui;
 private MainViewMetaInfo meta;private volatile Handler handler;private volatile boolean granted,covered,entered;private volatile long visibilityRevision;
 private final MainStatemachineContext context=new MainStatemachineContext(){
  public int getStatemachineId(){return viewName.hashCode();}
  public AppDefinition getAppDefinition(){return definition;}
  public short getPriorityCategory(){return 0;}public short getSubPriority(){return 0;}public int getSequenceNumber(){return 0;}
  public void activate(){covered=false;}public void deactivate(){}
  public void covered(){covered=true;screenHidden();}public void uncovered(){covered=false;}
  public void handleHMIEvent(HMIEvent event){}
 };private int enters,leaves;
 protected NativeCarScreenGate(AppDefinition app,AppSystemServices system,StatemachineServices sm,CommonHmiServices common,String viewName){
  definition=app;statemachine=system.getEventDispatcher();appName=app.getAppName();this.viewName=viewName;menu=new CarScreenVisualization(appName);system.getCioVisualizationRegister().registerRelayService(definition,menu);CarScreens.register(appName,this);
 }
 public final long menuVisualization(CioVisualizationService source,long template,Image icon,java.util.function.Supplier<String> text){return menu.configure(source,template,icon,text);}
 protected abstract Container createScreen(int width,int height);
 protected void screenHidden(){}
 public abstract void refresh();
 public abstract boolean rendered();
 public abstract String[] demand();
 public final boolean visible(){return granted&&!covered&&handler!=null&&handler.active;}
 public final Map<String,String> lifecycleSnapshot(){Map<String,String> m=new LinkedHashMap<String,String>();m.put("framework.app",appName);m.put("framework.phase",phase);m.put("framework.granted",Boolean.toString(granted));m.put("framework.covered",Boolean.toString(covered));m.put("framework.handlerActive",Boolean.toString(handler!=null&&handler.active));m.put("framework.cios",Arrays.toString(definition.getCioIntents()));m.put("framework.view",viewName);m.put("framework.visible",Boolean.toString(visible()));m.put("framework.enters",Integer.toString(enters));m.put("framework.leaves",Integer.toString(leaves));if(handler!=null&&handler.view!=null){WidgetModel p=handler.view.getParent();m.put("framework.parent",p==null?"":p.get_name());m.put("framework.path",handler.view.getQualifiedName());}return m;}
 public void initialize(AppLifecycleService service){lifecycle=service;phase="initialized";service.initialized();}
 public void start(AppUIService service){ui=service;phase="started";lifecycle.started(null);}
 public void ready(){phase="ready";}
 public void stop(){if(granted)revokeVisibility("Main");lifecycle.stopped();}
 public void denyVisibility(String layer){}
 public void grantVisibility(String layer){if(!"Main".equals(layer)||granted)return;
  final MainViewMetaInfo next=ui.createMainViewMetaInfo(viewName).setLongViewName(viewName).setMainStatemachineContext(context).setResetView(false).finish();
  meta=next;granted=true;covered=false;final long revision=++visibilityRevision;
  // Match factory HMI-event ordering: old statemachine leave -> new desktop enter.
  statemachine.invoke(()->{if(!granted||revision!=visibilityRevision)return;
   try{ui.enterView(next);entered=true;enters++;}catch(RuntimeException error){granted=false;meta=null;throw error;}
   System.err.println("[CAR SCREENS] Enter "+appName+" "+viewName);
  });
 }
 public void revokeVisibility(String layer){if(!"Main".equals(layer)||!granted)return;granted=false;++visibilityRevision;
  screenHidden();
  if(entered&&meta!=null){ui.leaveView(meta);leaves++;}entered=false;meta=null;DataMonitor.dismissExternalScreen(appName);
  System.err.println("[CAR SCREENS] Leave "+appName);
 }
 public ViewHandler getViewHandler(String name){if(!viewName.equals(name))throw new IllegalArgumentException("Unknown native car view "+name);if(handler==null)handler=new Handler();return handler;}
 public void onBusinessComponentAvailable(String name,Object object){}public void onBusinessComponentUnavailable(String name,Object object){}
 public String onNewLanguage(String language){return language;}public int onNewSkin(int skin){return skin;}public int onNewSkinmode(int mode){return mode;}
 private final class Handler implements ViewHandler {
  private View view;private Container content;private volatile boolean active;
  public String getName(){return viewName;}public ViewModel getView(){return view;}
  public void create(){view=new View();}
  public void setup(){ViewParams p=new ViewParams();p.width=1560;p.height=700;p.viewTypes=new int[]{269316745,269316745,269316745,269316745};p.layoutable=false;p.opaque=true;p.covering=true;
   view.init(p,viewName,0);view.setUI(new ViewUI());content=createScreen(p.width-190,p.height-65);content.set_x(190);content.set_y(65);view.setChildren(new WidgetModel[]{content});
  }
  public void init(boolean reset){view.init();}
  public void activate(){view.activate();active=true;refresh();}
  public void deactivate(){active=false;screenHidden();view.deActivate();DataMonitor.dismissExternalScreen(appName);}
  public void deinit(){view.deInit();}
  public void teardown(){}
  public void destroy(){view=null;content=null;handler=null;}
  public boolean consumeEvent(HMIEvent e){return content!=null&&content.consumeHMIEvent(e,"");}
  public boolean consumeEvent(TouchEvent e){return active&&content.consumeTouchEvent(e);}
  public boolean isFastAccessible(){return false;}
  public AnimatedPropertiesAccessor getAnimatedPropertiesAccessor(){return null;}
 }
}
