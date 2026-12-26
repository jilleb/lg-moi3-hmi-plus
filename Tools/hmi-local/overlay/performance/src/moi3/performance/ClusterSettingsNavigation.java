package moi3.performance;

import de.vw.mib.widgets.*;
import de.vw.mib.widgets.models.*;
import de.vw.mib.widgets.controller.ListItemController;
import de.vw.mib.widgets.event.OutEventAdapter;
import de.vw.mib.datapool.LocalListItemControl;
import de.vw.mib.widgets.list.ListItemTransfer;
import java.util.*;

/** Native System settings entry. Reuses the supplier Screen route as the page host. */
final class ClusterSettingsNavigation {
    private static final Map<ViewModel,State> states=new WeakHashMap<ViewModel,State>();
    private static long requested;
    static final int SCREEN=0,CLUSTER=1,TILES=2,NAVIGATION=3,TOOLBOX=5,HOME=6,VEHICLE=7,CREDITS=8;
    static final int EXPERT=9,AA_PAGE=16,CARPLAY_PAGE=17,CARPLAY_SAFE_AREA_PAGE=18,STARTSCREEN=20,RESOURCES=21,CUSTOMIZATION=22,SOUNDS=23;
    private static int requestedPage;
    private static WidgetModel navigationTemplate;
    static WidgetModel navigationTemplate(){return navigationTemplate;}
    static int peekRequest(){return requested!=0&&System.nanoTime()-requested<30000000000L?requestedPage:SCREEN;}
    static int takeRequest(){int page=peekRequest();requested=0;requestedPage=SCREEN;return page;}
    static void install(ViewModel view){
        if(states.containsKey(view))throw new IllegalStateException("Settings navigation already installed");
        WidgetModel donor=NativeSettingsWidgets.find(view,"ListItemDisplay");
        if(!(donor instanceof ListItemModel)||!(donor.getParent() instanceof AbstractTemplateList))throw new IllegalStateException("Screen navigation template unavailable");
        navigationTemplate=NativeSettingsWidgets.copy(donor,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"HMIPlus_Navigation_Template");
        State state=new State((AbstractTemplateList)donor.getParent(),donor);
        ArrayList<WidgetModel> children=new ArrayList<WidgetModel>(Arrays.asList(state.original));
        children.add(state.list.is_orderInverted()?0:children.size(),state.make(HOME));
        states.put(view,state);
        try{state.list.setListItemTransfer(TileSettingsPanel.authoredTransfer(state.transfer));state.list.setChildren(children.toArray(new WidgetModel[children.size()]));}
        catch(RuntimeException failure){rollback(view);throw failure;}
    }
    static void initialized(ViewModel view){State state=states.get(view);if(state!=null)state.live=true;}
    static void activated(ViewModel view){State state=states.get(view);if(state!=null)state.active=true;}
    static void deactivated(ViewModel view){State state=states.get(view);if(state!=null)state.active=false;}
    static void deinitialized(ViewModel view){State state=states.get(view);if(state!=null)state.live=false;}
    static boolean active(){for(State state:states.values())if(state.active&&state.live)return true;return false;}
    static boolean showHome(){
        for(State state:states.values())if(state.active&&state.live)return state.open(HOME);
        return false;
    }
    static void appendSimulatorRows(StringBuilder output) {
        for(State state:states.values()) {
            if(!state.active||!state.live||!(state.list instanceof WidgetListModel))continue;
            WidgetListModel list=(WidgetListModel)state.list;
            int count=list.get_itemCount();
            int first=Math.max(0,list.getFirstVisibleIndex()),last=Math.min(count-1,list.getLastVisibleIndex());
            for(int index=first;index<=last;index++) {
                ListItemModel item=list.getItemMaster(index);
                if(item==null||item!=state.donor&&!(item instanceof Entry))continue;
                int y=list.getAbsY()+list.getItemY(index)-list.getViewport().y;
                int top=Math.max(y,list.getAbsY());
                int bottom=Math.min(y+list.getItemHeight(index),list.getAbsY()+list.get_height());
                if(bottom-top>=24)output.append("systemSetting ").append(item.get_name()).append(" index=").append(index)
                        .append(" count=").append(count).append(" y=").append((top+bottom)/2).append('\n');
            }
        }
    }
    static void rollback(ViewModel view){State state=states.remove(view);if(state==null)return;
        state.list.setChildren(state.original);state.list.setListItemTransfer(state.transfer);
        for(Entry row:new ArrayList<Entry>(state.rows))row.dispose();
    }
    private static final class State {
        final AbstractTemplateList list;final WidgetModel donor;final WidgetModel[] original;final ListItemTransfer transfer;
        final Set<Entry> rows=Collections.newSetFromMap(new IdentityHashMap<Entry,Boolean>());boolean live,active;
        State(AbstractTemplateList list,WidgetModel donor){this.list=list;this.donor=donor;original=list.getChildren();transfer=list.getListItemTransfer();}
        Entry make(int page){Entry row=new Entry(this,page);NativeSettingsWidgets.copy(donor,row,Collections.<WidgetModel,WidgetModel>emptyMap(),"HMIPlus_Entry");
            row.set_targetId(-1000);
            row.button=(AbstractButtonModel)NativeSettingsWidgets.find(row,"Button");
            ((TextAreaModel)NativeSettingsWidgets.find(row,"TextLabel")).set_text("HMI+");
            row.setListItemControl(row.control);row.button.getController().addOutEventListener(row.listener);rows.add(row);return row;
        }
        boolean open(int page){
            if(!live||!donor.is_availableInVariant()||!donor.is_visible())return false;
            ListItemModel target=(ListItemModel)donor;
            if(list.get_itemCount()>0){
                int index=list.getAbsIndexByListItemDynamicIndex(target,0);
                if(index<0||list.getItemMaster(index)!=target)return false;
                target=list.getItem(index);
                if(target==null)return false;
            }
            AbstractButtonModel originalButton=(AbstractButtonModel)NativeSettingsWidgets.find(target,"Button");
            if(!originalButton.is_enabled()||!originalButton.is_interactive())return false;
            requested=System.nanoTime();
            requestedPage=page;
            try{((ListItemController)target.getController()).fire_buttonReleased();}
            catch(RuntimeException failure){requested=0;throw failure;}
            return true;
        }
    }
    static final class Entry extends ListItem {
        final State state;final LocalListItemControl control=new LocalListItemControl(1);AbstractButtonModel button;
        final int page;
        Entry(State state,int page){this.state=state;this.page=page;}
        Entry copy(){return state.make(page);}
        @Override public void init(ViewModel view){super.init(view);setListItemControl(control);button.getController().addOutEventListener(listener);}
        @Override public void deInit(){button.getController().removeOutEventListener(listener);super.deInit();}
        final OutEventAdapter listener=new OutEventAdapter(){public void outHMIEventFired(String event){
            if("released".equals(event)&&is_enabled()&&is_visible()&&button.is_enabled()&&button.is_interactive())state.open(page);
        }};
        void dispose(){button.getController().removeOutEventListener(listener);setListItemControl(null);state.rows.remove(this);}
    }
}
