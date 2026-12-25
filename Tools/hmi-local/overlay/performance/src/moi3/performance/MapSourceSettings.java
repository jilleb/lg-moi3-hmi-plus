// Copyright (c) 2026 jilleb, https://github.com/jilleb/lg-moi3-hmi-plus
package moi3.performance;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/**
 * Independent destination preferences; never added to the phone's frozen schema.
 * The cluster may select Apple CarPlay only when the supervisor advertises support. While
 * supported, the desired selection lives in map-selection.ini so map-sources.ini stays
 * compatible with the Android Auto guard.
 */
final class MapSourceSettings {
    static final int CLUSTER=117,TILE=118;
    static final int NATIVE=0,ANDROID_AUTO=1,CARPLAY=2;
    private static final String[] SOURCES={"native_navigation","android_auto","carplay"};
    private static final String[] LABELS={"maps.native","maps.androidAuto","maps.carplay"};
    private static int cluster=ANDROID_AUTO,tile=NATIVE;
    private static boolean supported;
    private static byte[] loadedFile,dormantSelection;
    private static boolean loaded;
    private static long revision;
    private MapSourceSettings(){}
    static boolean owns(int kind){return kind==CLUSTER||kind==TILE;}
    static Path path(){
        String explicit=System.getProperty("moi3.map.sources.file","");
        if(!explicit.isEmpty())return Paths.get(explicit);
        String settings=System.getProperty("moi3.cluster.settings.file","");
        if(!settings.isEmpty())return Paths.get(settings).resolveSibling("map-sources.ini");
        return Paths.get(Boolean.getBoolean("moi3.oncar")?"/vw/moi3-hmi-trial/map-sources.ini":System.getProperty("moi3.local.root","")+"/tmp/map-sources.ini");
    }
    private static boolean explicitPath(){return !System.getProperty("moi3.map.sources.file","").isEmpty();}
    /** An explicit test path keeps the previous direct read/write behaviour. */
    static Path selectionPath(){return explicitPath()?path():path().resolveSibling("map-selection.ini");}
    /** Simulator builds support CarPlay by default; on the head unit the supervisor marker decides. */
    private static Path readyMarker(){
        String override=System.getProperty("moi3.carplay.ready.file","");
        return Paths.get(override.isEmpty()?"/run/hmiplus-carplay/ready":override);
    }
    static boolean detectSupport(){
        return !Boolean.getBoolean("moi3.oncar")||Files.isRegularFile(readyMarker(),LinkOption.NOFOLLOW_LINKS);
    }
    private static byte[] dormant()throws IOException{
        if(supported||explicitPath())return null;
        Path file=selectionPath();
        return Files.exists(file,LinkOption.NOFOLLOW_LINKS)?read(file):null;
    }
    static synchronized boolean carplayAvailable(){load();return supported;}
    static String label(int kind){return TileText.text(kind==CLUSTER?"maps.clusterSource":"maps.tileSource");}
    static synchronized int count(){return count(CLUSTER);}
    static synchronized int count(int kind){
        load();
        if(kind==CLUSTER)return supported?3:2;
        return kind==TILE?2:0;
    }
    static synchronized String option(int index){return option(CLUSTER,index);}
    static synchronized String option(int kind,int index){
        load();
        if(kind==TILE&&(index==0||index==1))return TileText.text(LABELS[index]);
        if(kind==CLUSTER&&index>=0&&index<(supported?3:2))return TileText.text(LABELS[index]);
        throw new IllegalArgumentException("Invalid map source option");
    }
    static synchronized int selected(int kind){load();return kind==CLUSTER?cluster:kind==TILE?tile:0;}
    static synchronized long revision(){load();return revision;}
    static synchronized void reload(){loaded=false;load();revision++;}
    private static byte[] read(Path file)throws IOException{
        if(Files.isSymbolicLink(file)||!Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS))throw new IOException("Invalid source settings file");
        try(InputStream in=Files.newInputStream(file)){
            ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] b=new byte[128];int n;
            while((n=in.read(b))!=-1){if(out.size()+n>512)throw new IOException("Source settings too large");out.write(b,0,n);}
            return out.toByteArray();
        }
    }
    static int[] parse(byte[] bytes){return parse(bytes,true);}
    static int[] parse(byte[] bytes,boolean carplayAllowed){
        if(bytes.length>512)throw new IllegalArgumentException("Source settings too large");
        int[] next={ANDROID_AUTO,NATIVE};Set<String> seen=new HashSet<String>();
        for(byte b:bytes)if(b==0||b<0)throw new IllegalArgumentException("Invalid source bytes");
        for(String raw:new String(bytes,StandardCharsets.US_ASCII).split("\n",-1)){
            String line=raw.split("[#;]",2)[0].trim();if(line.isEmpty())continue;
            String[] kv=line.split("=",-1);if(kv.length!=2)throw new IllegalArgumentException("Invalid source line");
            String key=kv[0].trim(),value=kv[1].trim();int at=key.equals("cluster")?0:key.equals("navigation_tile")?1:-1;
            if(at<0||!seen.add(key))throw new IllegalArgumentException("Invalid map source");
            int source=-1;
            for(int i=0;i<SOURCES.length;i++)if(SOURCES[i].equals(value))source=i;
            if(at==0){
                if(source<0||source==CARPLAY&&!carplayAllowed)throw new IllegalArgumentException("Invalid map source");
                next[0]=source;
            }else{
                if(value.equals("native_navigation"))next[1]=NATIVE;
                else if(value.equals("android_auto"))next[1]=ANDROID_AUTO;
                else throw new IllegalArgumentException("Invalid map source");
            }
        }
        if(seen.size()!=2)throw new IllegalArgumentException("Both map sources required");return next;
    }
    private static void load(){
        if(loaded)return;loaded=true;loadedFile=dormantSelection=null;supported=detectSupport();
        Path original=path(),selection=selectionPath(),target=supported?selection:original;
        try{
            dormantSelection=dormant();
            if(Files.exists(target,LinkOption.NOFOLLOW_LINKS)){
                byte[] b=read(target);int[] next=parse(b,supported);cluster=next[0];tile=next[1];loadedFile=b;
            }else if(supported&&!target.equals(original)&&Files.exists(original,LinkOption.NOFOLLOW_LINKS)){
                byte[] b=read(original);int[] next=parse(b,false);cluster=next[0];tile=next[1];
            }else{cluster=ANDROID_AUTO;tile=NATIVE;}
        }
        catch(IOException|IllegalArgumentException failure){System.err.println("[MAP SOURCES] Keeping previous sources: "+failure);}
    }
    static synchronized boolean select(int kind,int index)throws IOException{
        load();if(!owns(kind))return false;
        boolean now=detectSupport();
        if(now!=supported)throw new IOException("reopen settings; CarPlay availability changed");
        int limit=kind==CLUSTER?(supported?3:2):2;
        if(index<0||index>=limit)return false;
        int nextCluster=kind==CLUSTER?index:cluster,nextTile=kind==TILE?index:tile;
        if(!supported&&nextCluster==CARPLAY)throw new IOException("reopen settings; CarPlay unavailable");
        // A native selection can explicitly cancel a dormant CarPlay choice,
        // even when the legacy file already shows the native projection.
        if(nextCluster==cluster&&nextTile==tile&&dormantSelection==null)return false;
        Path destination=supported?selectionPath():path();byte[] current=Files.exists(destination,LinkOption.NOFOLLOW_LINKS)?read(destination):null;
        if(!Arrays.equals(current,loadedFile)||!Arrays.equals(dormant(),dormantSelection))throw new IOException("reopen settings; sources changed");
        if(!supported&&Files.exists(Paths.get(readyMarker().toAbsolutePath().getParent()+".parked"),LinkOption.NOFOLLOW_LINKS))
            throw new IOException("reopen settings; native map recovery pending");
        byte[] bytes=("cluster="+SOURCES[nextCluster]+"\nnavigation_tile="+(nextTile==ANDROID_AUTO?"android_auto":"native_navigation")+"\n").getBytes(StandardCharsets.US_ASCII);
        // Never leave an older CarPlay request to win on worker restart.
        // Machines without a supervisor keep their original single-file contract.
        if(dormantSelection!=null){
            if(Arrays.equals(current,bytes)&&Arrays.equals(dormantSelection,bytes))return false;
            save(selectionPath(),bytes);
            dormantSelection=bytes;
        }
        save(destination,bytes);
        cluster=nextCluster;tile=nextTile;loadedFile=bytes;revision++;return true;
    }
    private static void save(Path destination,byte[] bytes)throws IOException{
        Files.createDirectories(destination.toAbsolutePath().getParent());Path temp=Files.createTempFile(destination.toAbsolutePath().getParent(),".map-selection-",".ini");
        try{try(FileOutputStream out=new FileOutputStream(temp.toFile())){out.write(bytes);out.getFD().sync();}
            Files.move(temp,destination,StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);
        }finally{Files.deleteIfExists(temp);}
    }
}
