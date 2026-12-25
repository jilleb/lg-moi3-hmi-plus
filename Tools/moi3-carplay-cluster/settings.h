#ifndef CP_SETTINGS_H
#define CP_SETTINGS_H

#include "carplay.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef CP_SETTINGS
#define CP_SETTINGS "/vw/moi3-hmi-trial"
#endif
#define SELECTION CP_SETTINGS "/map-selection.ini"
#define SOURCES CP_SETTINGS "/map-sources.ini"
#define SETTINGS CP_SETTINGS "/carplay.ini"

enum provider { NATIVE, ANDROID_AUTO, CARPLAY };
struct selection { enum provider cluster, tile; };

/* Never follow an HMI-supplied link or wait for a FIFO as root. */
static int read_text(const char *path, char *text, size_t size)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? 1 : -1;
    struct stat st;
    ssize_t n = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < (off_t)size)
        n = read(fd, text, size);
    close(fd);
    if (n < 0 || n != st.st_size || n >= (ssize_t)size || memchr(text, 0, n)) return -1;
    text[n] = 0;
    return 0;
}

/* The HMI and AA guard may read concurrently. Never truncate the live file. */
static int publish(const char *path, const void *data, size_t size)
{
    char tmp[256];
    if (snprintf(tmp, sizeof(tmp), "%s.XXXXXX", path) >= (int)sizeof(tmp)) return -1;
    int fd = mkstemp(tmp);
    if (fd < 0) return -1;
    int ok = write(fd, data, size) == (ssize_t)size && !fchmod(fd, 0644);
    if (close(fd) || !ok || rename(tmp, path)) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static const char *const names[] = {"native_navigation", "android_auto", "carplay"};

static int selection(struct selection *out)
{
    char text[256], cluster[24], tile[24];
    int n = 0, rc = read_text(SELECTION, text, sizeof(text));
    if (rc) return rc;
    if (sscanf(text, "cluster=%23[a-z_]\nnavigation_tile=%23[a-z_] %n", cluster, tile, &n) != 2 || text[n]) return -1;
    int c = 0, t = 0;
    while (c <= CARPLAY && strcmp(cluster, names[c])) ++c;
    while (t <= ANDROID_AUTO && strcmp(tile, names[t])) ++t;
    if (c > CARPLAY || t > ANDROID_AUTO) return -1;
    *out = (struct selection){ (enum provider)c, (enum provider)t };
    return 0;
}

/* The installed AA guard accepts exactly two enum values. Release its cluster
 * independently of the tile. Never publish AA until native handback succeeds. */
static int project(struct selection wanted)
{
    char next[128], current[256];
    int n = snprintf(next, sizeof(next), "cluster=%s\nnavigation_tile=%s\n",
                     names[wanted.cluster == ANDROID_AUTO], names[wanted.tile]);
    if (!read_text(SOURCES, current, sizeof(current)) && !strcmp(next, current)) return 0;
    return publish(SOURCES, next, n);
}

static const char *preference(char value)
{
    return value == 'u' ? "user" : value == '1' ? "yes" : value == '0' ? "no" : NULL;
}

static int display_settings(struct cp_display *d)
{
    char text[256], view[8], side[8], speed, compass, eta;
    int center, preset, top, bottom, left, right, n = 0;
    int rc = read_text(SETTINGS, text, sizeof(text));
    if (rc < 0) return -1;
    if (rc) strcpy(text, "center=1\npreset=1\ninsets=56,80,368,368\nscene=map,top,u,u,u\n");
    if (sscanf(text, "center=%1d\npreset=%1d\ninsets=%4d,%4d,%4d,%4d\nscene=%7[a-z],%7[a-z-],%c,%c,%c %n",
               &center, &preset, &top, &bottom, &left, &right, view, side, &speed, &compass, &eta, &n) != 11 ||
        text[n] || center > 1 || preset > 4 || left < 0 || right < 0 || top < 0 || bottom < 0 ||
        left + right >= 1280 || top + bottom >= 480 || !preference(speed) || !preference(compass) || !preference(eta)) return -1;
    const char *path = !strcmp(view, "full") ? "" : !strcmp(view, "map") ? "/map" :
                       !strcmp(view, "card") ? "/instructioncard" : NULL;
    int automatic = !strcmp(side, "-");
    if (!path || (!automatic && strcmp(side,"left") && strcmp(side,"right") && strcmp(side,"top"))) return -1;
    int area = preset == 4 ? CP_CUSTOM : preset;
    if (center && area < CP_CLASSIC) area += CP_CENTER_FULL;
    struct cp_rect custom = {left, top, 1280 - left - right, 480 - top - bottom};
    *d = (struct cp_display){area, center ? cp_centered(custom) : custom, {0}};
    n = snprintf(d->url, sizeof(d->url), "maps:/car/instrumentcluster%s?showETA=%s%s%s%s&showSpeedLimit=%s&showCompass=%s",
                 path, preference(eta), automatic ? "" : "&maneuverLayout=", automatic ? "" : side,
                 automatic ? "" : "Aligned", preference(speed), preference(compass));
    return n > 0 && n < (int)sizeof(d->url) ? 0 : -1;
}
#endif
