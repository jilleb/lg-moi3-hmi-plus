/*
 * Local RSI transport and JSON decoding.
 *
 * Use direct HTTP connections and derive each libcurl timeout from the
 * remaining monotonic deadline. Bound the response during transfer, before
 * passing it to the strict json-c parser. Reject embedded NULs in identifiers
 * so C string comparisons cannot match a prefix of a different resource.
 */
#define _POSIX_C_SOURCE 200809L
#include "rsi.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

long long mono_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) return 0;
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

const char *rsi_string(json_object *v)
{
    if (!json_object_is_type(v, json_type_string)) return NULL;
    const char *s = json_object_get_string(v);
    return strlen(s) == (size_t)json_object_get_string_len(v) ? s : NULL;
}

json_object *rsi_parse(const char *data, size_t len)
{
    if (!len || len > INT_MAX || memchr(data, 0, len)) return NULL;
    struct json_tokener *tok = json_tokener_new_ex(64);
    if (!tok) return NULL;
    json_tokener_set_flags(tok, JSON_TOKENER_STRICT);
    json_object *root = json_tokener_parse_ex(tok, data, (int)len);
    json_tokener_free(tok);
    return root;
}

CURL *rsi_open(const char *host, int port, const char *path)
{
    char url[1280];
    const char *fmt = host[0] != '[' && strchr(host, ':') ? "http://[%s]:%d%s" : "http://%s:%d%s";
    int n = snprintf(url, sizeof(url), fmt, host, port, path);
    if (n < 0 || (size_t)n >= sizeof(url)) return NULL;
    CURL *easy = curl_easy_init();
    if (!easy) return NULL;
    if (curl_easy_setopt(easy, CURLOPT_URL, url) ||
        curl_easy_setopt(easy, CURLOPT_PROXY, "") ||
        curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L) ||
        curl_easy_setopt(easy, CURLOPT_PATH_AS_IS, 1L)) {
        curl_easy_cleanup(easy);
        return NULL;
    }
    return easy;
}

struct response {
    FILE *stream;
    size_t remaining;
};

/* Bound the decoded body even for a chunked response without Content-Length. */
static size_t receive_body(char *data, size_t size, size_t count, void *ctx)
{
    struct response *r = ctx;
    size_t n = size * count;
    if (n > r->remaining) return 0;
    r->remaining -= n;
    return r->stream ? fwrite(data, 1, n, r->stream) : n;
}

int rsi_request(const char *host, int port, const char *method, const char *path,
                const char *body, long long deadline, size_t limit, json_object **result)
{
    if (result) *result = NULL;
    CURL *easy = rsi_open(host, port, path);
    if (!easy) return -1;
    char *data = NULL;
    size_t len = 0;
    struct response r = {NULL, limit};
    struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/json");
    int rc = -1;
    if (!headers) goto done;
    if (body) {
        struct curl_slist *next = curl_slist_append(headers, "Content-Type: application/json");
        if (!next) goto done;
        headers = next;
        if (curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body)) goto done;
    }
    if (result && !(r.stream = open_memstream(&data, &len))) goto done;
    long timeout = (long)(deadline - mono_ms()), status;
    if (timeout <= 0 || curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, timeout) ||
        curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, method) ||
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers) ||
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, receive_body) ||
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &r) || curl_easy_perform(easy) ||
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status) || status < 200 || status >= 300)
        goto done;
    rc = 0;
done:
    curl_easy_cleanup(easy);
    curl_slist_free_all(headers);
    if (r.stream && fclose(r.stream)) rc = -1;
    if (!rc && result && !(*result = rsi_parse(data, len))) rc = -1;
    free(data);
    return rc;
}
