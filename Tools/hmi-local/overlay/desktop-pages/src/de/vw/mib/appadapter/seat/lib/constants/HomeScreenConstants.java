package de.vw.mib.appadapter.seat.lib.constants;
/** Nine-slot routing for the isolated desktop prototype. */
public interface HomeScreenConstants {
    int EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_0=0,EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_1=1,
        EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_2=2,EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_3=3,
        EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_4=4,EDIT_TILE_PARAM_SCREEN_AREA_INDEX_ENUM_SCREEN_AREA_5=5;
    byte IDENTIFIER=0;
    static String getScreenAreaName(int position){return position>=0&&position<9?"ScreenAreaTile"+position:null;}
    interface Tiles {int MAX_TILES_COUNT=9,DEFAULT_PAGE=0;}
}
