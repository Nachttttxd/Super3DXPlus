/* HTTP(S) requests for the online services (the ranking and ghost server, the lobby list): each on a thread of its own, one per slot, never blocking
 * the game. The system's own client is loaded when first needed: WinHTTP on Windows, libcurl elsewhere, Java's HttpURLConnection on Android. */
#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>

#define HTTP_SLOTS 16 /* (0-7: the server list's checks, app.c) */
#define HTTP_MAX (4 << 20) /* the most of an answer kept */

/* a system client is there (loaded on the first call) */
int http_available(void);
#ifdef __ANDROID__
/* Android: the VM, a JNIEnv of this thread and MainActivity's class (nativeStart's), for its httpRequest */
void http_android_vm(void *vm, void *env, void *cls);
#endif
/* a request in `slot` (one going there is dropped): body NULL a GET, else a POST of `len` bytes of `ctype`; 0 started */
int http_start(int slot, const char *url, const char *ctype, const void *body, size_t len);
/* the same with an Authorization header's value (the online services' card token: "Card <hex>") */
int http_start_auth(int slot, const char *url, const char *auth, const char *ctype, const void *body, size_t len);
/* the slot's request: 0 still going, 1 answered (*status the HTTP status, *body and *len its body, good until the slot's next start), -1 no answer
 * (no connection, timed out, no client), 2 nothing asked */
int http_poll(int slot, int *status, const char **body, size_t *len);
/* why the slot's request got no answer (http_poll -1; issue 147): HTTP_WHY_*, and a few words for it, for the log and the screens */
enum { HTTP_WHY_NONE, HTTP_WHY_NAME, HTTP_WHY_CONNECT, HTTP_WHY_TIMEOUT, HTTP_WHY_SECURE, HTTP_WHY_DROPPED, HTTP_WHY_OTHER };
int http_why(int slot);
const char *http_why_text(int why); /* (at most 20 characters) */
/* the reason the last request that got no answer had (HTTP_WHY_NONE once one is answered again), for the screens that only know "no answer";
 * each new reason is also written to the log once, with the client's own error number */
int http_last_why(void);
/* the game's build (the versus protocol, app.c VS_BUILD), sent with every request as X-S3DX-Build: the server turns away the ones it is too old for */
void http_set_build(int build);
/* a server's answer since the last call that said it is off (its panic switch: HTTP_GATE_DISABLED) or this game too old for it (HTTP_GATE_OUTDATED,
 * *need the oldest build it takes); 0 none */
enum { HTTP_GATE_NONE, HTTP_GATE_OUTDATED, HTTP_GATE_DISABLED };
int http_gate(int *need);
/* the services a server's answers since the last call said are switched off on it (503 {"error":"off","service":...}): HTTP_OFF_* bits */
enum { HTTP_OFF_VS = 1, HTTP_OFF_GB = 2, HTTP_OFF_TA = 4 };
int http_off(void);
/* the slot's request forgotten (its thread finishes on its own) */
void http_drop(int slot);

#endif
