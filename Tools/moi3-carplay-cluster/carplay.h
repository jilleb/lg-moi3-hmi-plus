#ifndef HMI_CARPLAY_H
#define HMI_CARPLAY_H

/* Receiver -> sender: little-endian magic, u32 length, u64 sequence, then
 * one Annex-B access unit. K in the reverse direction requests an IDR. */
#define MIB3_HELP_MAGIC 0x4d334331u
#define MIB3_HELP_HDRLEN 16u
#define MIB3_HELP_SOCK_DEFAULT CP_RUN "/video.sock"
#define MIB3_HELP_MAXLEN (8u << 20)
#define MIB3_HELP_KEYFRAME 'K'
#define ZOOM_SOCKET "/dev/shm/mib3zoom.sock"

#ifndef CP_RUN
#define CP_RUN "/run/hmiplus-carplay"
#endif
#define CP_DISPLAY CP_RUN "/display"
#define CP_CENTER 4
#define CP_CUSTOM 5

/* Atomically published by the supervisor for the next phone negotiation.
 * Absence closes the secondary display gate. No raw settings reach CarPlay. */
struct cp_display {
    int area, left, top, width, height;
    char url[160];
};
#endif
