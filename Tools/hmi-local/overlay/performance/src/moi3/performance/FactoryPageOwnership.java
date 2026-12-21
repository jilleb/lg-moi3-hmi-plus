package moi3.performance;

import de.vw.mib.asl.clientapi.homescreen2.seat.*;

/** A delayed stock page event must not replace another tile's selected creation identity. */
public final class FactoryPageOwnership {
 private FactoryPageOwnership(){}
 public static boolean canSave(HomescreenSeatApi api,int position,long writer){
  if(DesktopCleanup.active()||api==null||!api.attributes().isHomescreenSeatValid())return false;
  TileContainerSeat.List list=api.attributes().getHomescreenSeat();if(list==null)return false;
  for(TileContainerSeat tile:list.toArray())if(tile.getPosition()==position)return tile.getCioIntentId()==writer;
  return false;
 }
}
