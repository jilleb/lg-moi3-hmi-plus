package moi3.datamonitor;
import de.vw.mib.cio.CioIntentVisualizationImpl;
import de.vw.mib.cio.framework.*;
import de.vw.mib.graphics.image.Image;
import java.util.Arrays;
import java.util.function.Supplier;
/** Own artwork for every native button state; colors continue to follow the factory skin. */
public final class CarScreenVisualization implements CioVisualizationService {
 private final String app;private volatile long id;private volatile Spec spec;
 private static final class Spec {final CioVisualizationService source;final long template;final Image[] icons;final Supplier<String> text;
  Spec(CioVisualizationService source,long template,Image icon,Supplier<String> text){this.source=source;this.template=template;this.icons=new Image[18];Arrays.fill(icons,icon);this.text=text;}
 }
 public CarScreenVisualization(String app){this.app=app;}
 public void load(CioIdService ids){id=ids.getCioVisualizationId(app,"Moi3CarScreenMenu","Icon");}
 public void loadDone(){}
 public long configure(CioVisualizationService source,long template,Image icon,Supplier<String> text){spec=new Spec(source,template,icon,text);return id;}
 public CioIntentVisualization getVisualization(long requested){Spec current=spec;if(id==0||requested!=id||current==null)return CioIntentVisualizationImpl.NOT_AVAILABLE;
  CioIntentVisualization base=current.source.getVisualization(current.template);if(base==null)return CioIntentVisualizationImpl.NOT_AVAILABLE;
  return new CioIntentVisualizationImpl(base.getContextColors(),current.icons,base.getIconColors(),base.getIconGlowColors(),current.text.get(),base.getTextColors(),base.getTextGlowColors());
 }
}
