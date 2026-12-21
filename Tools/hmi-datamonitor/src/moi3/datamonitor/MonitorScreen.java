package moi3.datamonitor;

import de.vw.mib.event.*;
import de.vw.mib.graphics.*;
import de.vw.mib.graphics.drawable.DrawableException;
import de.vw.mib.graphics.drawable.shape.RectangleDrawable;
import de.vw.mib.graphics.font.FontAttribs;
import de.vw.mib.widgets.*;
import de.vw.mib.widgets.controller.AbstractWidgetController;
import de.vw.mib.widgets.models.*;
import de.vw.mib.widgets.params.*;
import de.vw.mib.widgets.ui.*;
import java.util.*;

/** Native diagnostic overlay; no skin/resource or supplier class overrides. */
final class MonitorScreen extends Container {
    private final TextArea heading,detail,footer,valueHeading;private final TextArea[][] rows=new TextArea[10][8];
    private final int width,height;
    private int selected;private final Runnable close;private final Catalog catalog;private final MonitorBrowser browser;
    private SignalBook current;private boolean keyboard;private String typed="";
    private final List<WidgetModel> normal=new ArrayList<WidgetModel>(),keys=new ArrayList<WidgetModel>();
    private final TextArea[] controls=new TextArea[6];private TextArea query;
    private static final String LETTERS="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._-";
    private static final int[] X={24,580,705,815,965,1045,1125,1270},W={550,119,104,144,74,74,139,272};
    MonitorScreen(int width,int height,Runnable close,Catalog catalog,MonitorBrowser browser) {
        this.width=width;this.height=height;
        this.close=close;this.catalog=catalog;this.browser=browser;ContainerParams params=new ContainerParams();params.width=width;params.height=height;params.layoutable=false;
        init(params,"DataMonitor_Screen",0);setUI(new UI());setController(new Controls());
        List<WidgetModel> children=new ArrayList<WidgetModel>();
        heading=place("Heading","Data monitor",24,12,1280,52,30);children.add(heading);
        children.add(place("Close","[ Close ]",1395,14,150,50,27));
        String[] columns={"SIGNAL","RAW VALUE","UNIT","STATE","AGE","COUNT","MIN / MAX","SOURCE"};
        for(int i=0;i<8;i++){TextArea column=place("Column"+i,columns[i],X[i],80,W[i],38,19);children.add(column);normal.add(column);}
        valueHeading=(TextArea)normal.get(1);
        for(int row=0;row<10;row++)for(int col=0;col<8;col++) {
            rows[row][col]=place("Row"+row+"_"+col,"--",X[col],125+row*41,W[col],39,col==7||col==3?18:22);children.add(rows[row][col]);normal.add(rows[row][col]);
        }
        detail=place("Detail","Select a row for raw validity flags",24,558,1500,50,20);children.add(detail);
        normal.add(detail);
        footer=place("Footer","",24,675,1500,23,16);children.add(footer);normal.add(footer);
        int[] positions={24,190,380,650,1050,1220},widths={155,170,260,390,160,310};
        for(int i=0;i<6;i++){controls[i]=place("Control"+i,"",positions[i],620,widths[i],50,22);children.add(controls[i]);normal.add(controls[i]);}
        query=place("Query","",24,80,1500,55,26);children.add(query);keys.add(query);
        for(int i=0;i<LETTERS.length();i++){TextArea key=place("Key"+i,"[ "+LETTERS.charAt(i)+" ]",24+(i%10)*150,150+(i/10)*80,140,65,28);children.add(key);keys.add(key);}
        String[] actions={"[ Backspace ]","[ Clear ]","[ Apply ]","[ Cancel ]"};
        for(int i=0;i<4;i++){TextArea key=place("SearchAction"+i,actions[i],24+i*380,510,360,70,28);children.add(key);keys.add(key);}
        for(WidgetModel key:keys)key.set_visible(false);
        setChildren(children.toArray(new WidgetModel[children.size()]));
    }
    private TextArea place(String name,String value,int x,int y,int w,int h,int size) {
        int font=Math.max(13,Math.min(size,Math.min(size*width/1560,size*height/700)));
        return text(name,value,x*width/1560,y*height/700,w*width/1560,h*height/700,font);
    }
    static TextArea text(String name,String value,int x,int y,int width,int height,int size) {
        TextAreaParams p=new TextAreaParams();p.x=x;p.y=y;p.width=width;p.height=height;p.layoutable=false;
        p.text=value;p.font=new FontAttribs("SeatBcn-Web-Regular.ttf",size,0);p.colorForeground=Color.WHITE;p.colorBackground=new Color(0);p.baselineOffset=0;
        TextArea widget=new TextArea();widget.init(p,"DataMonitor_"+name,0);widget.setUI(new TextAreaUI());return widget;
    }
    void update(SignalBook book,String origin) {
        current=book;long now=VehicleSources.now();List<SignalBook.Signal> data=book.core();
        selected=Math.min(selected,Math.max(0,Math.min(9,browser.total(book)-browser.offset(book)-1)));
        heading.set_text("Data monitor | "+origin+" | read-only");
        valueHeading.set_text("MCU".equals(browser.scope())?"VALUE":"RAW VALUE");
        String selectedInfo="No matching declarations";
        for(int r=0;r<rows.length;r++) {
            Catalog.Entry entry="Core".equals(browser.scope())?null:browser.entry(r,book);
            SignalBook.Signal s="Core".equals(browser.scope())?data.get(r):entry==null?null:book.signal(entry.id);
            String state=s!=null?s.state(now):entry==null?"":catalog.wiring(entry);
            String[] values=s!=null?new String[]{s.name,s.raw,s.unit,state,s.age(now),String.valueOf(s.count),s.range(),s.source}:
                entry==null?new String[]{"","","","","","","",""}:new String[]{entry.name,"--","?",state,"--","0","--",entry.layer+"."+entry.domain};
            values[1]=shorten(values[1],14);
            for(int c=0;c<8;c++)rows[r][c].set_text(values[c]);
            rows[r][3].set_colorForeground("VALID".equals(state)?Color.GREEN:"INVALID".equals(state)?Color.ORANGE:Color.YELLOW);
            if(r==selected) {
                if(entry!=null && s!=null && entry.replayField())
                    selectedInfo=entry.name+" | "+s.source+" | "+s.flags;
                else if(entry!=null)
                    selectedInfo=entry.name+" | "+entry.owner+" | "+entry.type+"\n"+entry.location+" | "+(s==null?"Declaration only; "+state:s.flags);
                else if(s!=null)
                    selectedInfo=s.name+" | "+s.type+" | "+s.flags;
            }
        }
        detail.set_text(selectedInfo);
        String[] labels={"[ Prev ]","[ Next ]","[ "+browser.scope()+" ]","[ Group: "+shorten(browser.group(),25)+" ]","[ Find ]","Visible rows only"};
        for(int i=0;i<6;i++)controls[i].set_text(labels[i]);
        footer.set_text("Page "+(browser.page()+1)+"/"+browser.pages(book)+" | "+browser.total(book)+" matches / "+catalog.entries.size()+" declarations | query="+browser.query()+" | DSI sampled <=1Hz; declarations are not unique sensors");
        for(WidgetModel widget:normal)widget.set_visible(!keyboard);for(WidgetModel widget:keys)widget.set_visible(keyboard);
        query.set_text("Find: "+typed+"_");
    }
    boolean rowsVisible(){return is_visible()&&!keyboard&&getAbsAlpha()>0;}
    private static String shorten(String value,int max){return value.length()>max?value.substring(0,max-3)+"...":value;}
    private final class Controls extends AbstractWidgetController {
        public boolean consumeHMIEvent(HMIEvent event,String name){return false;}
        public boolean consumeTouchEvent(TouchEvent event) {
            if(event.getType()==TouchEvent.CLICK) {
                int x=(event.getX()-getAbsX())*1560/width,y=(event.getY()-getAbsY())*700/height;
                if(x>1380&&y<80)close.run();
                else if(keyboard) {
                    if(y>=150&&y<470&&x>=24&&x<1524){int key=((y-150)/80)*10+(x-24)/150;if(key<LETTERS.length()&&typed.length()<80)typed+=LETTERS.charAt(key);}
                    else if(y>=510&&y<580){int action=(x-24)/380;if(action==0&&!typed.isEmpty())typed=typed.substring(0,typed.length()-1);
                        if(action==1)typed="";if(action==2){browser.search(typed);keyboard=false;}if(action==3)keyboard=false;}
                }
                else if(y>=125&&y<535)selected=Math.min(9,(y-125)/41);
                else if(y>=620&&y<675&&current!=null){
                    if(x<180)browser.move(-1,current);else if(x<370)browser.move(1,current);else if(x<640)browser.cycleScope();
                    else if(x<1040)browser.nextGroup();else if(x<1210){typed=browser.query().toUpperCase(Locale.ROOT);keyboard=true;}}
            }
            return true; // The open debug overlay owns touches; do not activate covered factory controls.
        }
    }
    static class UI extends ContainerUI {
        private RectangleDrawable background;
        public void deInit(){if(background!=null){background.dispose();background=null;}super.deInit();}
        public void paint(Graphics3D graphics,ViewModel view,WidgetModel widget,Rectangle clip,Rectangle bounds,boolean debug,float alpha,int effect) {
            try {
                if(background==null)background=graphics.getDrawableManager().createRectangleDrawable();
                background.set(0,0,widget.get_width(),widget.get_height());background.setColor(new Color4f(.025f,.035f,.055f));
                background.setAlpha(alpha);background.draw();
            }catch(DrawableException error){logDrawableError(error);}
            super.paint(graphics,view,widget,clip,bounds,debug,alpha,effect);
        }
    }
}
