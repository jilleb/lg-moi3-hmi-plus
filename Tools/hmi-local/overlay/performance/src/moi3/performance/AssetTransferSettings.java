package moi3.performance;

import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Properties;
import java.util.UUID;
import java.util.concurrent.TimeUnit;

/** Native USB transfer actions for the boot images and HMI skin resources. */
final class AssetTransferSettings {
    static final int EXPORT_STARTSCREEN=612, IMPORT_STARTSCREEN=613;
    static final int EXPORT_RESOURCES=614, IMPORT_RESOURCES=615, SELECT_SKIN=616;

    private static final class Group {
        final String prefix;
        final int export, page;
        final long timeoutMinutes;
        volatile Properties status=new Properties();
        Properties lastRead=new Properties();
        volatile boolean available;
        Group(String prefix,int export,int page,long timeoutMinutes){
            this.prefix=prefix;this.export=export;this.page=page;this.timeoutMinutes=timeoutMinutes;
        }
    }

    private static final Group STARTSCREEN=new Group("startscreen",EXPORT_STARTSCREEN,ClusterSettingsNavigation.STARTSCREEN,5);
    private static final Group RESOURCES=new Group("skin-images",EXPORT_RESOURCES,ClusterSettingsNavigation.RESOURCES,30);
    private static final Group[] GROUPS={STARTSCREEN,RESOURCES};
    private static volatile Pending pending;
    private static volatile String[] skins=new String[0];
    private static volatile String selectedSkin="";

    private AssetTransferSettings(){}

    private static final class Pending {
        final String id=UUID.randomUUID().toString();
        final Group group;
        final String action;
        final long started=System.nanoTime();
        long lastProgress=started;
        boolean sent;
        Pending(Group group,String action){this.group=group;this.action=action;}
    }

    static int[] kinds(){return new int[]{EXPORT_STARTSCREEN,IMPORT_STARTSCREEN,SELECT_SKIN,EXPORT_RESOURCES,IMPORT_RESOURCES};}
    static boolean owns(int kind){return kind>=EXPORT_STARTSCREEN&&kind<=SELECT_SKIN;}
    static boolean isSelector(int kind){return kind==SELECT_SKIN;}
    private static Group group(int kind){return kind<=IMPORT_STARTSCREEN?STARTSCREEN:RESOURCES;}
    private static String operation(int kind){return kind==group(kind).export?"export":"import";}
    private static String actionName(int kind){
        Group group=group(kind);
        return group.prefix+"-"+operation(kind)+(group==RESOURCES?"-"+selectedSkin:"");
    }
    static int page(int kind){return group(kind).page;}
    static boolean ownsPage(int page){return page==STARTSCREEN.page||page==RESOURCES.page;}
    static String label(int kind){return TileText.text(isSelector(kind)?"resources.selectSkin":"startscreen."+operation(kind));}
    static boolean enabled(int kind){return group(kind).available&&pending==null&&(group(kind)!=RESOURCES||!selectedSkin.isEmpty());}
    static int skinCount(){return Math.max(1,skins.length);}
    static int skinIndex(){return Math.max(0,Arrays.asList(skins).indexOf(selectedSkin));}
    static String skinLabel(int index){String[] available=skins;return index>=0&&index<available.length?available[index]:TileText.text("startscreen.unavailable");}
    static synchronized void selectSkin(int index){if(enabled(SELECT_SKIN)&&index>=0&&index<skins.length)selectedSkin=skins[index];}

    private static synchronized void updateSkins(String value){
        ArrayList<String> available=new ArrayList<String>();
        for(String skin:value.split(","))if(skin.matches("skin[0-9]{1,3}")&&!available.contains(skin))available.add(skin);
        skins=available.toArray(new String[0]);
        if(!available.contains(selectedSkin))selectedSkin=available.contains("skin2")?"skin2":available.isEmpty()?"":available.get(0);
    }

    static String value(int kind){
        Group group=group(kind);
        if(isSelector(kind))return selectedSkin.isEmpty()?TileText.text("startscreen.unavailable"):selectedSkin;
        Pending request=pending;
        String action=actionName(kind);
        if(request!=null&&action.equals(request.action)){
            Properties progress=group.status;
            String working=TileText.text("startscreen.working");
            if(request.id.equals(progress.getProperty("request_id"))&&"working".equals(progress.getProperty("result"))){
                try{
                    int done=Integer.parseInt(progress.getProperty("done","0"));
                    int total=Integer.parseInt(progress.getProperty("total","0"));
                    if(total>0&&done>=0&&done<=total)return working+" "+done+"/"+total;
                }catch(NumberFormatException ignored){}
            }
            return working;
        }
        if(!group.available)return TileText.text("startscreen.unavailable");
        Properties record=group.status;
        if(action.equals(record.getProperty("action"))){
            String result=record.getProperty("result","failed");
            String prefix=group==RESOURCES&&(result.equals("invalid")||result.equals("space"))?"resources":"startscreen";
            return TileText.text(prefix+".result."+result);
        }
        if(group==RESOURCES&&kind==group.export&&!selectedSkin.isEmpty())return "HMI+/Resources/"+selectedSkin;
        return TileText.text((group==RESOURCES?"resources":group.prefix)+(kind==group.export?".path":".editExisting"));
    }

    static synchronized void action(int kind){
        if(owns(kind)&&!isSelector(kind)&&enabled(kind)){
            Group group=group(kind);
            pending=new Pending(group,actionName(kind));
        }
    }

    private static synchronized void fail(Pending request,String error){
        if(pending!=request)return;
        Properties record=new Properties();
        record.setProperty("action",request.action);
        record.setProperty("result",error);
        request.group.status=record;
        pending=null;
    }

    static void poll(){for(Group group:GROUPS)poll(group);}

    private static boolean workerAlive(Properties status){
        String pid=status.getProperty("worker_pid","");
        return pid.matches("[1-9][0-9]{0,8}")&&Files.isDirectory(java.nio.file.Paths.get("/proc",pid),LinkOption.NOFOLLOW_LINKS);
    }

    private static void poll(Group group){
        Pending request=pending;
        if(request!=null&&request.group!=group)request=null;
        try{
            Path dir=ToolboxSettings.directory(),file=dir.resolve(group.prefix+".properties"),requests=dir.resolve("requests");
            group.available=Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS)&&Files.size(file)<=2048;
            if(group.available){
                Properties next=new Properties();
                try(InputStream in=Files.newInputStream(file)){next.load(in);}
                if(group==RESOURCES)updateSkins(next.getProperty("skins",""));
                if(request!=null&&request.sent&&request.id.equals(next.getProperty("request_id"))){
                    boolean working="working".equals(next.getProperty("result"));
                    synchronized(AssetTransferSettings.class){
                        if(pending==request){
                            group.status=next;
                            if(working&&(!next.equals(group.lastRead)))request.lastProgress=System.nanoTime();
                            if(!working)pending=null;
                        }
                    }
                    group.lastRead=next;
                    if(working&&System.nanoTime()-request.lastProgress>TimeUnit.MINUTES.toNanos(1)&&!workerAlive(next)){
                        fail(request,"timeout");
                    }
                    return;
                }
                if(request==null&&!next.equals(group.lastRead)&&!next.getProperty("action","").isEmpty())group.status=next;
                group.lastRead=next;
            }
            if(request==null||pending!=request)return;
            if(!request.sent){
                if(!group.available||!Files.isDirectory(requests,LinkOption.NOFOLLOW_LINKS)){fail(request,"unavailable");return;}
                ToolboxSettings.send(requests,request.id,request.action);
                request.sent=true;
            }else if(System.nanoTime()-request.started>TimeUnit.MINUTES.toNanos(group.timeoutMinutes)){
                Files.deleteIfExists(requests.resolve(request.id+".request"));
                fail(request,"timeout");
            }
        }catch(Exception failure){if(request!=null)fail(request,"failed");}
    }
}
