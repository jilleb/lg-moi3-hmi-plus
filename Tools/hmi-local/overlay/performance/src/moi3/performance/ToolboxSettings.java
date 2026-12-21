package moi3.performance;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.TimeUnit;
import java.util.function.Supplier;

import static moi3.performance.TileText.text;
import static moi3.performance.TileText.format;

/** Native HMI+ rows. All filesystem work runs off the framework event thread. */
final class ToolboxSettings {
    private static final int BASE=400,STATUS=402;
    private static final String SSH_ACTION="start-ssh";
    private static final String[] ACTIONS={"","","","preview","install","diagnostics","rollback","uninstall","reboot"};
    private static volatile Properties status=new Properties();
    private static Properties lastRead=new Properties();
    private static volatile Supplier<String> local=()->text("updates.insert");
    private static volatile Request pending;
    private static volatile boolean sshAvailable;
    private static boolean started;
    private static int armed=-1;
    private static long armedAt;
    private static final class Request {
        final String action;
        final String id = UUID.randomUUID().toString();
        Properties lastStatus;
        long changedAt = System.nanoTime();
        boolean sent;

        Request(String action) {
            this.action = action;
            lastStatus = status;
        }
    }
    private ToolboxSettings(){}
    static boolean owns(int kind){return kind>=BASE&&kind<BASE+ACTIONS.length;}
    static boolean information(int kind){return kind>=BASE&&kind<=STATUS;}
    static String informationText(int kind){
        return kind==STATUS?format("updates.status",value(kind)):label(kind)+": "+value(kind);
    }
    static int[] kinds(){start();return new int[]{400,401,402,403,404,405,406,407,408};}
    static String label(int kind){return text("updates.label."+(kind-BASE));}
    static String value(int kind){
        start();int at=kind-BASE;
        if(at==0)return status.getProperty("installed",text("updates.seeStatus"));
        if(at==1)return status.getProperty("release",label(BASE+3));
        if(at==2)return local.get();
        if(armed==kind&&System.currentTimeMillis()-armedAt<10000)return text("updates.parked");
        if(at==7)return text("updates.remove");
        if(at==8)return text("updates.reboot");
        return at==4?text("updates.reboot"):at==6?text("updates.keep"):"";
    }
    static boolean enabled(int kind){
        String state=status.getProperty("state","");
        if(kind==408&&(!"required".equals(status.getProperty("reboot"))||"rebooting".equals(state)))return false;
        if(kind==404&&!"ready".equals(state))return false;
        return kind>=BASE+3&&pending==null&&!busy(state)&&!"rebooting".equals(state);
    }
    static boolean progressVisible(){
        Request request=pending;
        String state=status.getProperty("state", "");
        return (request!=null&&!SSH_ACTION.equals(request.action))||busy(state)||"rebooting".equals(state);
    }
    static String progressText(){return value(STATUS);}
    static void cancelConfirmationWhenLeaving(int page){
        if(page!=ClusterSettingsNavigation.TOOLBOX)armed=-1;
    }
    private static boolean busy(String state){
        return "checking".equals(state)||"staging".equals(state)||"installing".equals(state);
    }
    static synchronized void action(int kind){
        if(!owns(kind)||!enabled(kind))return;
        int at=kind-BASE;
        if(at==4||at>=6){long now=System.currentTimeMillis();if(armed!=kind||now-armedAt>=10000){armed=kind;armedAt=now;return;}}
        armed=-1;
        local=()->withProgress(format("updates.requesting", label(kind)),at==4?"0":"");
        pending=new Request(ACTIONS[at]);
    }
    static synchronized void startSsh(){
        if(sshAvailable&&pending==null&&!progressVisible())pending=new Request(SSH_ACTION);
    }
    private static String helperMessage(Properties record){
        String id=record.getProperty("message_id","");
        String key="updates.helper."+id;
        String message;
        switch(id){
            case "working":
                Request request=pending;
                int at=request==null?-1:Arrays.asList(ACTIONS).indexOf(request.action);
                message=at<0?text(key):format("updates.requesting",label(BASE+at));
                break;
            case "preview":
                message=format(key, moduleList(record.getProperty("added","none")),moduleList(record.getProperty("replaced","none")));
                break;
            case "developer":
                message=format(key,record.getProperty("developer",""));
                break;
            default:
                message=text(key);
                if(key.equals(message))return record.getProperty("message","");
        }
        String firmware=record.getProperty("firmware");
        if(firmware!=null){
            String prefix=firmware+" ("+text("updates.helper."+record.getProperty("support","supported"))+"). ";
            if(record.getProperty("cluster","").startsWith("skipped:"))prefix+=text("updates.helper.skipMaps")+" ";
            if(record.getProperty("audio","").startsWith("skipped:"))prefix+=text("updates.helper.skipAudio")+" ";
            message=prefix+message;
        }
        if("unavailable".equals(record.getProperty("desktop_cleanup")))message+=" "+text("updates.helper.desktopCleanupUnavailable");
        return withProgress(message,record.getProperty("progress",""));
    }
    private static String withProgress(String message,String progress){
        return progress.matches("[0-9]{1,2}|100")?format("updates.progress",progress,message):message;
    }
    private static String moduleList(String value){
        return "none".equals(value)?text("updates.helper.none"):value;
    }
    static Path directory(){
        String explicit=System.getProperty("hmiplus.control.directory","");
        return Paths.get(!explicit.isEmpty()?explicit:Boolean.getBoolean("moi3.oncar")?"/run/hmiplus":System.getProperty("moi3.local.root","")+"/tmp/hmiplus");
    }
    static void send(Path requests,String id,String action) throws IOException{
        Path temporary=requests.resolve(id+".tmp");
        try{
            byte[] bytes=(action+"\n"+id+"\n").getBytes(StandardCharsets.US_ASCII);
            try(FileOutputStream out=new FileOutputStream(temporary.toFile())){out.write(bytes);out.getFD().sync();}
            Files.move(temporary,requests.resolve(id+".request"),StandardCopyOption.ATOMIC_MOVE);
        }finally{Files.deleteIfExists(temporary);}
    }
    private static void readStatus(Path file,Request request) throws IOException{
        if(!Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS)||Files.size(file)>8192)return;
        Properties next=new Properties();
        try(InputStream in=Files.newInputStream(file)){next.load(in);}
        acceptStatus(next,request);
    }
    private static synchronized void acceptStatus(Properties next,Request request){
        if(pending!=request||next.equals(lastRead))return;
        String id=next.getProperty("request_id");
        if(request!=null&&!SSH_ACTION.equals(request.action)){
            // Legacy helpers don't echo request IDs. Accept their next changed record after sending.
            if(!request.sent||(id==null?next.equals(request.lastStatus):!request.id.equals(id)))return;
            request.lastStatus=next;
            request.changedAt=System.nanoTime();
        }
        lastRead=next;
        status=next;
        if(next.containsKey("message"))local=()->helperMessage(next);
        String state=next.getProperty("state", "");
        if(request!=null&&!busy(state)&&!SSH_ACTION.equals(request.action))pending=null;
    }
    private static void poll(){
        Request request=pending;
        try{
            Path dir=directory();
            readStatus(dir.resolve("status.properties"),request);
            sshAvailable=Files.isRegularFile(dir.resolve("ssh.properties"),LinkOption.NOFOLLOW_LINKS);
            if(request==null||pending!=request)return;
            Path requests=dir.resolve("requests");
            if(!request.sent){
                if(!Files.isDirectory(requests,LinkOption.NOFOLLOW_LINKS)){
                    fail(request,()->text("updates.helperUnavailable"));
                    return;
                }
                send(requests,request.id,request.action);
                request.sent=true;
                if(SSH_ACTION.equals(request.action))pending=null;
            }else if(System.nanoTime()-request.changedAt>TimeUnit.MINUTES.toNanos(10)){
                Files.deleteIfExists(requests.resolve(request.id+".request"));
                fail(request,()->text("updates.timeout"));
            }
        }catch(Exception failure){
            if(request!=null&&pending==request)fail(request,()->format("updates.requestError",failure.getMessage()));
        }
    }
    private static void fail(Request request,Supplier<String> message){
        if(SSH_ACTION.equals(request.action))System.err.println("[HMI+ SSH request] "+message.get());
        else{
            Properties result=new Properties();result.putAll(status);result.setProperty("state","error");
            status=result;
            local=message;
        }
        pending=null;
    }
    private static synchronized void start(){
        if(started)return;started=true;
        Thread worker=new Thread(new Runnable(){
            @Override public void run(){
                for(;;){
                    poll();
                    LifecycleSoundSettings.poll();
                    AssetTransferSettings.poll();
                    try{Thread.sleep(500);}catch(InterruptedException done){return;}
                }
            }
        },"HMI+ update status");worker.setDaemon(true);worker.start();
    }
}
