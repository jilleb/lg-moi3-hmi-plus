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
/* Fixed areas can be selected live. Classic is already narrower than 440 px. */
enum {
    CP_FULL, CP_SPLIT, CP_SPORT, CP_CLASSIC,
    CP_CENTER_FULL, CP_CENTER_SPLIT, CP_CENTER_SPORT, CP_CUSTOM
};

struct cp_rect { int left, top, width, height; };

/* Atomically published by the supervisor for the next phone negotiation.
 * Absence closes the secondary display gate. No raw settings reach CarPlay. */
struct cp_display {
    int area;
    struct cp_rect custom;
    char url[160];
};

static inline struct cp_rect cp_centered(struct cp_rect r)
{
    if (r.width > 440) {
        r.left = (1280 - 440) / 2;
        r.width = 440;
    }
    return r;
}

static inline struct cp_rect cp_safe_area(const struct cp_display *d, int index)
{
    static const struct cp_rect presets[] = {
        {112, 72, 1056, 312}, {368, 56, 544, 344},
        {240, 104, 800, 232}, {496, 72, 288, 280}
    };
    if (index == CP_CUSTOM) return d->custom;
    if (index >= CP_CENTER_FULL) return cp_centered(presets[index - CP_CENTER_FULL]);
    return presets[index];
}
#endif
