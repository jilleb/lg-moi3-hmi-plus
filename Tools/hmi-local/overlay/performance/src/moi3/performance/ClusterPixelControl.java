package moi3.performance;

import de.vw.mib.widgets.*;
import de.vw.mib.widgets.models.*;
import de.vw.mib.widgets.params.*;
import de.vw.mib.widgets.event.OutEventAdapter;
import de.vw.mib.graphics.Color;
import de.vw.mib.graphics.image.Image;
import java.util.*;

/** Native settings slider with plus/minus alternatives. Only release commits to disk. */
final class ClusterPixelControl {
    final ListItem row;final int kind;final Slider slider;final AbstractButtonModel minus,plus;
    final TextAreaModel caption,value;final Runnable changed;
    private final boolean shift;
    boolean syncing;int pending=-1;
    static boolean owns(int kind){return kind>=102&&kind<=107||kind==109||kind==110||ShiftRpmSettings.owns(kind)||CarplaySettings.ownsInset(kind);}
    ClusterPixelControl(ListItem row,int kind,WidgetModel option,ViewModel view,Runnable changed){
        this.row=row;this.kind=kind;this.changed=changed;shift=ShiftRpmSettings.owns(kind);
        WidgetModel old=NativeSettingsWidgets.find(row,"DropDownButton");
        int height=Math.max(90,row.get_height());row.set_height(height);
        TextAreaModel sourceLabel=(TextAreaModel)NativeSettingsWidgets.find(row,"TextLabel");
        TextAreaModel sourceValue=(TextAreaModel)NativeSettingsWidgets.find(row,"CurrentBrightness");
        caption=(TextAreaModel)NativeSettingsWidgets.copy(sourceLabel,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelCaption");
        caption.set_layoutable(false);caption.set_x(18);caption.set_y(0);caption.set_width(540);caption.set_height(height);
        value=(TextAreaModel)NativeSettingsWidgets.copy(sourceLabel,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelValue");
        value.set_layoutable(false);value.set_x(570);value.set_y(0);value.set_width(175);value.set_height(height);
        WidgetModel donor=NativeSettingsWidgets.find(option,"Button");
        minus=(AbstractButtonModel)NativeSettingsWidgets.copy(donor,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelMinus");
        plus=(AbstractButtonModel)NativeSettingsWidgets.copy(donor,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelPlus");
        minus.set_layoutable(false);plus.set_layoutable(false);minus.set_x(750);plus.set_x(1320);minus.set_width(90);plus.set_width(90);minus.set_y(0);plus.set_y(0);
        minus.set_height(height);plus.set_height(height);removeTexts(minus);removeTexts(plus);
        TextAreaModel textDonor=(TextAreaModel)NativeSettingsWidgets.find(option,"Label");
        TextAreaModel mt=(TextAreaModel)NativeSettingsWidgets.copy(textDonor,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelMinusLabel");
        TextAreaModel pt=(TextAreaModel)NativeSettingsWidgets.copy(textDonor,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelPlusLabel");
        mt.set_text("\u2212");pt.set_text("+");mt.set_x(770);pt.set_x(1340);mt.set_width(50);pt.set_width(50);mt.set_y(0);pt.set_y(0);mt.set_height(height);pt.set_height(height);
        minus.getController().addOutEventListener(minusListener);plus.getController().addOutEventListener(plusListener);
        StaticImageModel source=(StaticImageModel)NativeSettingsWidgets.find(view,"BackgroundImage");
        Image solid=source==null?new Image():source.get_image();
        StaticImage track=image("PixelTrack",solid,Color.GRAY,0,(height-16)/2,460,4);
        StaticImage fill=image("PixelFill",solid,Color.ORANGE,0,(height-16)/2,1,4);
        StaticImage knob=image("PixelKnob",solid,Color.WHITE,0,(height-16-48)/2,18,48);
        SliderModel style=factorySlider();
        if(style!=null){
            StaticImageModel nativeThumb=style.get_imageSliderRef() instanceof StaticImageModel?(StaticImageModel)style.get_imageSliderRef():null;
            if(nativeThumb!=null){knob=(StaticImage)NativeSettingsWidgets.copy(nativeThumb,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelKnob");knob.set_layoutable(false);knob.set_x(0);knob.set_y((height-16)/2);}
            WidgetModel nativeTrack=NativeSettingsWidgets.find(style,"SliderBackground");
            if(nativeTrack instanceof StaticImageModel){track=(StaticImage)NativeSettingsWidgets.copy(nativeTrack,null,Collections.<WidgetModel,WidgetModel>emptyMap(),"PixelTrack");track.set_layoutable(false);track.set_x(0);track.set_y((height-16)/2);track.set_width(460);}
        }
        SliderParams params=new SliderParams();params.x=860;params.y=8;params.width=460;params.height=Math.max(70,row.get_height()-16);
        params.layoutable=false;params.interactive=true;params.valueMin=0;params.valueMax=count()-1;
        params.value=selected();params.step=1;params.paddingMin=9;params.paddingMax=9;
        params.orientation=0;params.valueChangeMode=0;params.valueChangeOnlyOnRelease=false;params.valueChangeInstantly=true;params.touchForwardingMode=2;
        params.imageSliderRef=knob;params.imageSliderValuePointX=9;params.imageSliderValuePointY=24;
        params.imageProgressRef=fill;params.imagesSlider=images(solid);params.colorsSlider=colors(Color.WHITE);
        params.imagesProgress=images(solid);params.colorsProgress=colors(Color.ORANGE);
        if(style!=null){
            params.imagesSlider=style.get_imagesSlider();params.colorsSlider=style.get_colorsSlider();
            params.imagesProgress=style.get_imagesProgress();params.colorsProgress=style.get_colorsProgress();
            params.imageSliderValuePointX=style.get_imageSliderValuePointX();params.imageSliderValuePointY=style.get_imageSliderValuePointY();
            params.paddingMin=Math.max(9,params.imageSliderValuePointX);params.paddingMax=params.paddingMin;
        }
        slider=new Slider();slider.init(params,"PixelSlider",0);slider.setChildren(new WidgetModel[]{track,fill,knob});slider.setUI(style==null?new RailUI():new de.vw.mib.widgets.ui.SliderUI());
        slider.setController(new de.vw.mib.widgets.controller.DefaultSliderController());slider.getController().addOutEventListener(sliderListener);
        ArrayList<WidgetModel> children=new ArrayList<WidgetModel>(Arrays.asList(row.getChildren()));
        children.remove(old);children.remove(sourceLabel);children.remove(sourceValue);
        Collections.addAll(children,caption,value,minus,plus,mt,pt,slider);row.setChildren(children.toArray(new WidgetModel[children.size()]));row.set_selectedButtonRefs(new AbstractButtonModel[0]);
    }
    static SliderModel factorySlider(){
        try{
            org.osgi.framework.BundleContext context=com.lge.mib3oi.dsi.base.ServiceManager.bundleContext;if(context==null)return null;
            org.osgi.framework.ServiceReference ref=context.getServiceReference("de.vw.mib.desktop.DesktopManager");if(ref==null)return null;
            Object desktop=context.getService(ref);java.lang.reflect.Method method=desktop.getClass().getMethod("getCurrentViews");method.setAccessible(true);
            Object[] views=(Object[])method.invoke(desktop);if(views==null)return null;
            for(Object view:views)if(view instanceof WidgetModel&&"SYSTEM_CONTROLCENTER_MAIN".equals(((WidgetModel)view).get_name())){SliderModel found=findSlider((WidgetModel)view);if(found!=null)return found;}
        }catch(ReflectiveOperationException unavailable){System.err.println("[CLUSTER SETTINGS] Native slider style unavailable: "+unavailable);}
        return null;
    }
    private static SliderModel findSlider(WidgetModel root){
        if(root instanceof SliderModel&&((SliderModel)root).get_orientation()==0&&((SliderModel)root).get_imagesSlider()!=null)return (SliderModel)root;
        if(root instanceof ContainerModel)for(WidgetModel child:((ContainerModel)root).getChildren()){SliderModel found=findSlider(child);if(found!=null)return found;}
        return null;
    }
    /** Paint a texture-independent rail; input, bounds, snapping and release events remain native. */
    public static final class RailUI extends de.vw.mib.widgets.ui.AbstractWidgetUI {
        private de.vw.mib.graphics.drawable.shape.RectangleDrawable rectangle;
        public void paint(de.vw.mib.graphics.Graphics3D g,ViewModel view,WidgetModel widget,de.vw.mib.graphics.Rectangle clip,de.vw.mib.graphics.Rectangle bounds,boolean debug,float alpha,int effect){
            SliderModel model=(SliderModel)widget;int width=model.get_width(),height=model.get_height();
            int position=Math.max(9,Math.min(width-9,model.getScalePosition()));
            try{
                draw(g,9,height/2-2,Math.max(1,width-18),4,de.vw.mib.graphics.Color4f.GRAY,alpha);
                draw(g,9,height/2-2,Math.max(1,position-9),4,new de.vw.mib.graphics.Color4f(1f,.36f,.1f),alpha);
                draw(g,position-8,height/2-20,16,40,de.vw.mib.graphics.Color4f.WHITE,alpha);
            }catch(de.vw.mib.graphics.drawable.DrawableException failure){logDrawableError(failure);}
        }
        private void draw(de.vw.mib.graphics.Graphics3D g,int x,int y,int w,int h,de.vw.mib.graphics.Color4f color,float alpha)throws de.vw.mib.graphics.drawable.DrawableException{
            if(rectangle==null){rectangle=g.getDrawableManager().createRectangleDrawable();rectangle.setName("Cluster map slider");}
            rectangle.set(x,y,w,h);rectangle.setColor(color);rectangle.setAlpha(alpha);rectangle.draw();
        }
        public void deInit(){disposeDrawable(rectangle);rectangle=null;super.deInit();}
    }
    private static Image[] images(Image image){Image[] result=new Image[18];Arrays.fill(result,image);return result;}
    private static Color[] colors(Color color){Color[] result=new Color[18];Arrays.fill(result,color);return result;}
    private static void removeTexts(WidgetModel widget){if(widget instanceof ContainerModel){
        ContainerModel parent=(ContainerModel)widget;ArrayList<WidgetModel> children=new ArrayList<WidgetModel>();
        for(WidgetModel child:parent.getChildren())if(!(child instanceof TextAreaModel)){removeTexts(child);children.add(child);}parent.setChildren(children.toArray(new WidgetModel[children.size()]));
    }}
    static StaticImage image(String name,Image image,Color color,int x,int y,int width,int height){
        StaticImageParams p=new StaticImageParams();p.image=image;p.color=color;p.colorEnabled=true;p.x=x;p.y=y;p.width=width;p.height=height;p.layoutable=false;
        StaticImage result=new StaticImage();result.init(p,name,0);result.setUI(new de.vw.mib.widgets.ui.StaticImageUI());return result;
    }
    private boolean carplay(){return CarplaySettings.ownsInset(kind);}
    private boolean enabled(){return shift||(carplay()?CarplaySettings.enabled(kind):ClusterMapSettings.enabled(kind));}
    private int count(){return shift?ShiftRpmSettings.count():carplay()?CarplaySettings.count(kind):ClusterMapSettings.count(kind);}
    private int selected(){return shift?ShiftRpmSettings.selected(kind):carplay()?CarplaySettings.selected(kind):ClusterMapSettings.selected(kind);}
    private int adjacent(int direction){return shift?ShiftRpmSettings.adjacent(kind,direction):selected()+direction;}
    private String label(){return shift?ShiftRpmSettings.label(kind):carplay()?CarplaySettings.shortLabel(kind):ClusterMapSettings.shortLabel(kind);}
    private String option(int index){return shift?ShiftRpmSettings.option(kind,index):carplay()?CarplaySettings.option(kind,index):ClusterMapSettings.option(kind,index);}

    void commit(int index){
        if(syncing||!enabled())return;
        pending=-1;
        if(shift)ShiftRpmSettings.select(kind,index);else if(carplay())CarplaySettings.select(kind,index);else ClusterMapSettings.select(kind,index);
        sync();changed.run();
    }
    void sync(){
        boolean enabled=enabled();
        slider.set_enabled(enabled);slider.set_interactive(enabled);caption.set_enabled(enabled);value.set_enabled(enabled);
        if(!enabled)pending=-1;
        if(pending>=0)return;
        syncing=true;
        try{
            int selected=selected(),lower=adjacent(-1),higher=adjacent(1);
            caption.set_text(label());slider.set_value(selected);value.set_text(option(selected));
            minus.set_enabled(enabled&&lower>=0&&lower!=selected);
            plus.set_enabled(enabled&&higher<count()&&higher!=selected);
        }finally{syncing=false;}
    }
    final OutEventAdapter minusListener=new OutEventAdapter(){public void outHMIEventFired(String e){if("released".equals(e)&&minus.is_enabled())commit(adjacent(-1));}};
    final OutEventAdapter plusListener=new OutEventAdapter(){public void outHMIEventFired(String e){if("released".equals(e)&&plus.is_enabled())commit(adjacent(1));}};
    final OutEventAdapter sliderListener=new OutEventAdapter(){
        public void outIntegerEventFired(String event,int index){
            if("valueChanged".equals(event)&&!syncing&&enabled()&&index>=0&&index<count()){
                pending=index;value.set_text(option(index));
            }
        }
        public void outHMIEventFired(String event){
            if("released".equals(event)&&pending>=0)commit(pending);
            else if("cancelled".equals(event)){pending=-1;sync();}
        }
    };
    void dispose(){slider.getController().removeOutEventListener(sliderListener);minus.getController().removeOutEventListener(minusListener);plus.getController().removeOutEventListener(plusListener);}
}
