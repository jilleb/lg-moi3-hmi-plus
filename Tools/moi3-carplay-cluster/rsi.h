#ifndef HMI_CARPLAY_RSI_H
#define HMI_CARPLAY_RSI_H

#include <curl/curl.h>
#include <json-c/json.h>

long long mono_ms(void);
/* Both the request client and the streaming log use direct, proxy-free HTTP. */
CURL *rsi_open(const char *host, int port, const char *path);
/* Return an owned JSON root for reads. For mutations pass NULL for result. */
int rsi_request(const char *host, int port, const char *method, const char *path,
                const char *body, long long deadline, size_t limit, json_object **result);
json_object *rsi_parse(const char *data, size_t len);

/* Borrowed values. Never coerce numbers, booleans or objects to identifiers. */
static inline json_object *member(json_object *obj, const char *key)
{
    json_object *v;
    return json_object_object_get_ex(obj, key, &v) ? v : NULL;
}
const char *rsi_string(json_object *v);
static inline const char *string_field(json_object *obj, const char *key)
{
    return rsi_string(member(obj, key));
}
#endif
