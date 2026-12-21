package moi3.performance;

import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.Properties;
import java.util.UUID;
import java.util.concurrent.TimeUnit;

/** Native sound-file choices use the managed worker's readback and request mailbox. */
final class LifecycleSoundSettings {
    static final int WELCOME=610,GOODBYE=611;
    private static volatile Properties status=new Properties();
    private static volatile Pending pending;
    private static volatile String localError="",localKind="";
    private LifecycleSoundSettings(){}

    private static final class Pending {
        final String id=UUID.randomUUID().toString();
        final String kind,action;
        final long started=System.nanoTime();
        boolean sent;
        Pending(String kind,String action){this.kind=kind;this.action=action;}
    }
    static boolean owns(int kind){return kind==WELCOME||kind==GOODBYE;}
    private static String name(int kind){return kind==WELCOME?"welcome":"goodbye";}
    static String label(int kind){return TileText.text("sound.file."+name(kind));}
    static String option(int index){return TileText.text(index==1?"sound.file.import":index==2?"sound.file.restore":"sound.file.keep");}
    static String value(int kind){
        String name=name(kind);
        Pending request=pending;
        if(request!=null&&name.equals(request.kind))return TileText.text("sound.file.working");
        if(name.equals(localKind)&&!localError.isEmpty())return TileText.text("sound.file.error."+localError);
        Properties record=status;
        String error=record.getProperty("error", "");
        if(name.equals(record.getProperty("kind"))&&!error.isEmpty())return TileText.text("sound.file.error."+error);
        return TileText.text("sound.file.state."+record.getProperty(name,"unavailable"));
    }
    static boolean enabled(int kind){return pending==null&&!"unavailable".equals(status.getProperty(name(kind),"unavailable"));}
    static synchronized void select(int kind,int index){
        if(!owns(kind)||index<1||index>2||!enabled(kind))return;
        String name=name(kind);
        localError="";localKind="";
        pending=new Pending(name,"sound-"+(index==1?"import":"restore")+"-"+name);
    }
    private static synchronized void fail(Pending request,String error){
        if(pending!=request)return;
        localKind=request.kind;localError=error;pending=null;
    }
    static void poll(){
        Pending request=pending;
        try{
            Path dir=ToolboxSettings.directory(),file=dir.resolve("lifecycle-sounds.properties"),requests=dir.resolve("requests");
            if(Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS)&&Files.size(file)<=2048){
                Properties next=new Properties();
                try(InputStream in=Files.newInputStream(file)){next.load(in);}
                status=next;
                if(request!=null&&request.sent&&request.id.equals(next.getProperty("request_id"))){
                    synchronized(LifecycleSoundSettings.class){if(pending==request)pending=null;}
                    return;
                }
            }else status=new Properties();
            if(request==null||pending!=request)return;
            if(!request.sent){
                if(!Files.isDirectory(requests,LinkOption.NOFOLLOW_LINKS)){fail(request,"unavailable");return;}
                ToolboxSettings.send(requests,request.id,request.action);request.sent=true;
            }else if(System.nanoTime()-request.started>TimeUnit.SECONDS.toNanos(45)){
                Files.deleteIfExists(requests.resolve(request.id+".request"));fail(request,"timeout");
            }
        }catch(Exception failure){if(request!=null)fail(request,"failed");}
    }
}
