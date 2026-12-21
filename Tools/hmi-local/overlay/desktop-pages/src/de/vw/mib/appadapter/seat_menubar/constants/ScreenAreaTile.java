package de.vw.mib.appadapter.seat_menubar.constants;
public enum ScreenAreaTile {
    AREA_TILE_1,AREA_TILE_2,AREA_TILE_3,AREA_TILE_4,AREA_TILE_5,AREA_TILE_6,AREA_TILE_7,AREA_TILE_8,AREA_TILE_9;
    String name="ScreenAreaTile"+ordinal();
    public String getName(){return name;}
    public static String getName(int position){return position>=0&&position<9?"ScreenAreaTile"+position:"";}
}
