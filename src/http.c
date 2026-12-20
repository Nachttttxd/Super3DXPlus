/* HTTP(S) requests on threads, through the system's own client, loaded at run time (no link-time dependency): WinHTTP on Windows, libcurl on
 * Linux, macOS and the Pi, Java's HttpURLConnection on Android (MainActivity.httpRequest, through the JNI). See http.h. */
#include "http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HTTP_TIMEOUT_MS 8000

typedef struct {
  char *url, *ctype, *auth;
  unsigned char *body;
  size_t body_len;
  /* the answer */
  int state; /* 0 going, 1 answered, -1 failed */
  int status;
  unsigned char *out;
  size_t out_len, out_cap;
  int orphan; /* the slot let go of it: the thread frees it */
  int why, code; /* no answer: why (HTTP_WHY_*) and the client's own error number, for the log */
  int gated;  /* its answer looked at for the server's gate (http_gate) */
} req;
static int build_hdr, gate_kind, gate_need, off_bits; /* (http_set_build; http_gate; http_off) */
static int last_why, logged_why, logged_code; /* (http_last_why; the reason the log has last) */

static void out_add(req *r, const void *p, size_t n) {
  if (r->out_len + n > HTTP_MAX) n = HTTP_MAX - r->out_len;
  if (!n) return;
  if (r->out_len + n + 1 > r->out_cap) {
    size_t cap = r->out_cap ? r->out_cap : 4096;
    while (cap < r->out_len + n + 1) cap *= 2;
    unsigned char *o = realloc(r->out, cap);
    if (!o) return;
    r->out = o, r->out_cap = cap;
  }
  memcpy(r->out + r->out_len, p, n);
  r->out_len += n;
  r->out[r->out_len] = 0;
}

static void req_free(req *r) {
  if (!r) return;
  free(r->url), free(r->ctype), free(r->auth), free(r->body), free(r->out), free(r);
}

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
static CRITICAL_SECTION Lk;
static void lock_init(void) { InitializeCriticalSection(&Lk); }
static int client_load(void);
static void lock_on(void) {
  client_load(); /* (the lock is made there, first) */
  EnterCriticalSection(&Lk);
}
#define LOCK() lock_on()
#define UNLOCK() LeaveCriticalSection(&Lk)

static struct {
  int tried, ok;
  typeof(&WinHttpOpen) Open;
  typeof(&WinHttpCrackUrl) CrackUrl;
  typeof(&WinHttpConnect) Connect;
  typeof(&WinHttpOpenRequest) OpenRequest;
  typeof(&WinHttpSetTimeouts) SetTimeouts;
  typeof(&WinHttpSendRequest) SendRequest;
  typeof(&WinHttpReceiveResponse) ReceiveResponse;
  typeof(&WinHttpQueryHeaders) QueryHeaders;
  typeof(&WinHttpReadData) ReadData;
  typeof(&WinHttpCloseHandle) CloseHandle;
  HINTERNET session;
} W;

static int client_load(void) {
  if (W.tried) return W.ok;
  W.tried = 1;
  lock_init();
  HMODULE h = LoadLibraryA("winhttp.dll");
  if (!h) return 0;
#define GET(f) (W.f = (void *)GetProcAddress(h, "WinHttp" #f))
  int all = GET(Open) && GET(CrackUrl) && GET(Connect) && GET(OpenRequest) && GET(SetTimeouts) && GET(SendRequest) && GET(ReceiveResponse) && GET(QueryHeaders) &&
            GET(ReadData) && GET(CloseHandle);
#undef GET
  if (!all) return 0;
  W.session = W.Open(L"Super3DX", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  W.ok = W.session != NULL;
  return W.ok;
}

/* WinHTTP's error numbers (winhttp.h ERROR_WINHTTP_*) as a reason */
static void win_why(req *r, DWORD e) {
  r->code = (int)e;
  r->why = e == 12007 ? HTTP_WHY_NAME                                                     /* NAME_NOT_RESOLVED */
           : e == 12029 ? HTTP_WHY_CONNECT                                                /* CANNOT_CONNECT */
           : e == 12002 ? HTTP_WHY_TIMEOUT                                                /* TIMEOUT */
           : e == 12175 || e == 12157 || e == 12045 || e == 12037 || e == 12038 || e == 12044 || e == 12169 ? HTTP_WHY_SECURE /* SECURE_FAILURE, SECURE_CHANNEL_ERROR, the certificate's */
           : e == 12030 || e == 12152 ? HTTP_WHY_DROPPED                                  /* CONNECTION_ERROR, INVALID_SERVER_RESPONSE */
                                      : HTTP_WHY_OTHER;
}

static void run(req *r) {
  wchar_t url[1024], host[256], path[1024];
  MultiByteToWideChar(CP_UTF8, 0, r->url, -1, url, 1024);
  URL_COMPONENTS u;
  memset(&u, 0, sizeof u);
  u.dwStructSize = sizeof u;
  u.lpszHostName = host, u.dwHostNameLength = 256;
  u.lpszUrlPath = path, u.dwUrlPathLength = 1024;
  u.dwSchemeLength = (DWORD)-1, u.dwExtraInfoLength = (DWORD)-1;
  r->state = -1;
  r->why = HTTP_WHY_OTHER;
  if (!W.CrackUrl(url, 0, 0, &u)) return;
  if (u.lpszExtraInfo && u.dwExtraInfoLength) wcsncat(path, u.lpszExtraInfo, u.dwExtraInfoLength); /* (the query) */
  HINTERNET c = W.Connect(W.session, host, u.nPort, 0);
  if (!c) {
    win_why(r, GetLastError());
    return;
  }
  HINTERNET q = W.OpenRequest(c, r->body ? L"POST" : L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                              u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (q) {
    W.SetTimeouts(q, HTTP_TIMEOUT_MS, HTTP_TIMEOUT_MS, HTTP_TIMEOUT_MS, HTTP_TIMEOUT_MS);
    wchar_t hdr[300] = L"";
    if (r->body && r->ctype) {
      wchar_t ct[100];
      MultiByteToWideChar(CP_UTF8, 0, r->ctype, -1, ct, 100);
      swprintf(hdr, 300, L"Content-Type: %ls\r\n", ct);
    }
    if (r->auth) {
      wchar_t au[120];
      MultiByteToWideChar(CP_UTF8, 0, r->auth, -1, au, 120);
      const size_t at = wcslen(hdr);
      swprintf(hdr + at, 300 - at, L"Authorization: %ls\r\n", au);
    }
    if (build_hdr > 0) {
      const size_t at = wcslen(hdr);
      swprintf(hdr + at, 300 - at, L"X-S3DX-Build: %d\r\n", build_hdr);
    }
    if (W.SendRequest(q, hdr[0] ? hdr : WINHTTP_NO_ADDITIONAL_HEADERS, hdr[0] ? (DWORD)-1L : 0, r->body ? r->body : WINHTTP_NO_REQUEST_DATA, (DWORD)r->body_len,
                      (DWORD)r->body_len, 0) &&
        W.ReceiveResponse(q, NULL)) {
      DWORD st = 0, sz = sizeof st;
      W.QueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &sz, WINHTTP_NO_HEADER_INDEX);
      char buf[8192];
      DWORD got = 0;
      int fine = 1;
      while ((fine = W.ReadData(q, buf, sizeof buf, &got)) && got) out_add(r, buf, got);
      if (fine) r->status = (int)st, r->state = 1, r->why = HTTP_WHY_NONE;
      else win_why(r, GetLastError());
    } else {
      win_why(r, GetLastError());
    }
    W.CloseHandle(q);
  }
  W.CloseHandle(c);
}

static DWORD WINAPI thread_fn(void *p);
static int thread_start(req *r) {
  HANDLE t = CreateThread(NULL, 0, thread_fn, r, 0, NULL);
  if (!t) return -1;
  CloseHandle(t);
  return 0;
}
#define THREAD_FN static DWORD WINAPI thread_fn(void *p)
#define THREAD_END return 0

#elif defined(__ANDROID__)
#include <jni.h>
#include <pthread.h>
static pthread_mutex_t Lk = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&Lk)
#define UNLOCK() pthread_mutex_unlock(&Lk)
/* MainActivity's static httpRequest: the VM and the class (a global reference) from nativeStart, as a thread of ours finds no app class by name */
static struct { JavaVM *vm; jclass cls; jmethodID fn; } J;
void http_android_vm(void *vm, void *env, void *cls) {
  JNIEnv *e = env;
  J.vm = vm;
  J.cls = (*e)->NewGlobalRef(e, (jclass)cls);
  J.fn = (*e)->GetStaticMethodID(e, J.cls, "httpRequest", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I[BII[I)[B");
  if (!J.fn) (*e)->ExceptionClear(e), J.cls = NULL;
}
static int client_load(void) { return J.vm && J.cls && J.fn; }
static void run(req *r) {
  r->state = -1;
  r->why = HTTP_WHY_OTHER;
  JNIEnv *e = NULL;
  if (!client_load() || (*J.vm)->AttachCurrentThread(J.vm, &e, NULL) != JNI_OK || !e) return;
  if ((*e)->PushLocalFrame(e, 8) == 0) {
    jstring url = (*e)->NewStringUTF(e, r->url), ct = r->ctype ? (*e)->NewStringUTF(e, r->ctype) : NULL, au = r->auth ? (*e)->NewStringUTF(e, r->auth) : NULL;
    jbyteArray body = NULL;
    if (r->body && (body = (*e)->NewByteArray(e, (jsize)r->body_len)) != NULL) (*e)->SetByteArrayRegion(e, body, 0, (jsize)r->body_len, (const jbyte *)r->body);
    jintArray st = (*e)->NewIntArray(e, 1);
    jbyteArray out = st && url ? (*e)->CallStaticObjectMethod(e, J.cls, J.fn, url, ct, au, (jint)build_hdr, body, (jint)HTTP_TIMEOUT_MS, (jint)HTTP_MAX, st) : NULL;
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e), out = NULL;
    if (out) {
      jint s = 0;
      (*e)->GetIntArrayRegion(e, st, 0, 1, &s);
      const jsize n = (*e)->GetArrayLength(e, out);
      jbyte *b = n > 0 ? (*e)->GetByteArrayElements(e, out, NULL) : NULL;
      if (b) out_add(r, b, (size_t)n), (*e)->ReleaseByteArrayElements(e, out, b, JNI_ABORT);
      r->status = (int)s, r->state = 1, r->why = HTTP_WHY_NONE;
    } else if (st) { /* (MainActivity.httpRequest: minus the reason, by the exception it caught) */
      jint s = 0;
      (*e)->GetIntArrayRegion(e, st, 0, 1, &s);
      r->code = (int)s;
      r->why = s < 0 && -s <= HTTP_WHY_OTHER ? (int)-s : HTTP_WHY_OTHER;
    }
    (*e)->PopLocalFrame(e, NULL);
  }
  (*J.vm)->DetachCurrentThread(J.vm);
}
static void *thread_fn(void *p);
static int thread_start(req *r) {
  pthread_t t;
  if (pthread_create(&t, NULL, thread_fn, r) != 0) return -1;
  pthread_detach(t);
  return 0;
}
#define THREAD_FN static void *thread_fn(void *p)
#define THREAD_END return NULL

#else
#include <dlfcn.h>
#include <pthread.h>
static pthread_mutex_t Lk = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&Lk)
#define UNLOCK() pthread_mutex_unlock(&Lk)
/* libcurl's, by number (curl.h): no headers needed */
enum { C_WRITEDATA = 10001, C_URL = 10002, C_POSTFIELDS = 10015, C_USERAGENT = 10018, C_HTTPHEADER = 10023, C_WRITEFUNCTION = 20011, C_POSTFIELDSIZE = 60,
       C_NOSIGNAL = 99, C_TIMEOUT_MS = 155, C_CONNECTTIMEOUT_MS = 156, C_RESPONSE_CODE = 0x200002, C_GLOBAL_ALL = 3 };
static struct {
  int tried, ok;
  int (*global_init)(long);
  void *(*init)(void);
  int (*setopt)(void *, int, ...);
  int (*perform)(void *);
  int (*getinfo)(void *, int, ...);
  void (*cleanup)(void *);
  void *(*slist_append)(void *, const char *);
  void (*slist_free_all)(void *);
} C;

static int client_load(void) {
  if (C.tried) return C.ok;
  C.tried = 1;
  static const char *const NAMES[] = { "libcurl.so.4", "libcurl.so", "libcurl-gnutls.so.4", "libcurl.4.dylib", "/usr/lib/libcurl.4.dylib", "libcurl.dylib" };
  void *h = NULL;
  for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0] && !h; ++i) h = dlopen(NAMES[i], RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    fprintf(stderr, "online: no libcurl, online services off\n");
    return 0;
  }
#define GET(f, n) (*(void **)&C.f = dlsym(h, n))
  int all = GET(global_init, "curl_global_init") && GET(init, "curl_easy_init") && GET(setopt, "curl_easy_setopt") && GET(perform, "curl_easy_perform") &&
            GET(getinfo, "curl_easy_getinfo") && GET(cleanup, "curl_easy_cleanup") && GET(slist_append, "curl_slist_append") && GET(slist_free_all, "curl_slist_free_all");
#undef GET
  C.ok = all && C.global_init(C_GLOBAL_ALL) == 0;
  return C.ok;
}

static size_t on_data(char *p, size_t s, size_t n, void *u) {
  out_add(u, p, s * n);
  return s * n;
}

static void run(req *r) {
  r->state = -1;
  r->why = HTTP_WHY_OTHER;
  void *e = C.init();
  if (!e) return;
  void *hdr = NULL;
  C.setopt(e, C_URL, r->url);
  C.setopt(e, C_NOSIGNAL, 1L);
  C.setopt(e, C_TIMEOUT_MS, (long)HTTP_TIMEOUT_MS);
  C.setopt(e, C_CONNECTTIMEOUT_MS, (long)HTTP_TIMEOUT_MS);
  C.setopt(e, C_USERAGENT, "Super3DX");
  C.setopt(e, C_WRITEFUNCTION, on_data);
  C.setopt(e, C_WRITEDATA, r);
  if (r->body) {
    C.setopt(e, C_POSTFIELDS, r->body);
    C.setopt(e, C_POSTFIELDSIZE, (long)r->body_len);
    if (r->ctype) {
      char h[120];
      snprintf(h, sizeof h, "Content-Type: %s", r->ctype);
      hdr = C.slist_append(hdr, h);
    }
  }
  if (r->auth) {
    char h[140];
    snprintf(h, sizeof h, "Authorization: %s", r->auth);
    hdr = C.slist_append(hdr, h);
  }
  if (build_hdr > 0) {
    char h[40];
    snprintf(h, sizeof h, "X-S3DX-Build: %d", build_hdr);
    hdr = C.slist_append(hdr, h);
  }
  if (hdr) C.setopt(e, C_HTTPHEADER, hdr);
  const int rc = C.perform(e);
  if (rc == 0) {
    long st = 0;
    C.getinfo(e, C_RESPONSE_CODE, &st);
    r->status = (int)st, r->state = 1, r->why = HTTP_WHY_NONE;
  } else { /* (CURLcode: 6 the name, 7 the connection, 28 timed out, 35 51 58 59 60 66 77 83 90 91 the secure connection's, 52 55 56 dropped) */
    r->code = rc;
    r->why = rc == 6 ? HTTP_WHY_NAME : rc == 7 ? HTTP_WHY_CONNECT : rc == 28 ? HTTP_WHY_TIMEOUT
             : rc == 35 || rc == 51 || rc == 58 || rc == 59 || rc == 60 || rc == 66 || rc == 77 || rc == 83 || rc == 90 || rc == 91 ? HTTP_WHY_SECURE
             : rc == 52 || rc == 55 || rc == 56 ? HTTP_WHY_DROPPED : HTTP_WHY_OTHER;
  }
  if (hdr) C.slist_free_all(hdr);
  C.cleanup(e);
}

static void *thread_fn(void *p);
static int thread_start(req *r) {
  pthread_t t;
  if (pthread_create(&t, NULL, thread_fn, r) != 0) return -1;
  pthread_detach(t);
  return 0;
}
#define THREAD_FN static void *thread_fn(void *p)
#define THREAD_END return NULL
#endif

THREAD_FN {
  req *r = p, done = { 0 };
  done.url = r->url, done.body = r->body, done.ctype = r->ctype, done.auth = r->auth, done.body_len = r->body_len;
  run(&done); /* (on a copy: the slot only sees the answer when it is whole) */
  LOCK();
  r->status = done.status, r->out = done.out, r->out_len = done.out_len, r->out_cap = done.out_cap;
  r->state = done.state, r->why = done.why, r->code = done.code;
  last_why = done.state < 0 ? done.why : HTTP_WHY_NONE;
  const int say = done.state < 0 && (done.why != logged_why || done.code != logged_code);
  if (say) logged_why = done.why, logged_code = done.code;
  else if (done.state > 0) logged_why = logged_code = 0;
  const int orphan = r->orphan;
  UNLOCK();
  if (say) { /* (the host only: no path, no query) */
    const char *h = strstr(done.url ? done.url : "", "://");
    h = h ? h + 3 : "?";
    fprintf(stderr, "online: no answer from %.*s: %s (error %d)\n", (int)strcspn(h, "/:?"), h, http_why_text(done.why), done.code);
  }
  if (orphan) req_free(r);
  THREAD_END;
}

static req *Slot[HTTP_SLOTS];

int http_available(void) { return client_load(); }

void http_drop(int slot) {
  if (slot < 0 || slot >= HTTP_SLOTS || !Slot[slot]) return;
  req *r = Slot[slot];
  Slot[slot] = NULL;
  LOCK();
  const int going = r->state == 0;
  if (going) r->orphan = 1;
  UNLOCK();
  if (!going) req_free(r);
}

void http_set_build(int build) { build_hdr = build; }

int http_off(void) {
  const int k = off_bits;
  off_bits = 0;
  return k;
}

int http_gate(int *need) {
  const int k = gate_kind;
  if (need) *need = gate_need;
  gate_kind = 0;
  return k;
}

int http_start(int slot, const char *url, const char *ctype, const void *body, size_t len) { return http_start_auth(slot, url, NULL, ctype, body, len); }

int http_start_auth(int slot, const char *url, const char *auth, const char *ctype, const void *body, size_t len) {
  if (slot < 0 || slot >= HTTP_SLOTS) return -1;
  http_drop(slot);
  req *r = calloc(1, sizeof *r);
  if (!r) return -1;
  r->url = strdup(url);
  r->ctype = ctype ? strdup(ctype) : NULL;
  r->auth = auth ? strdup(auth) : NULL;
  if (body) {
    r->body = malloc(len + 1);
    if (r->body) memcpy(r->body, body, len), r->body[len] = 0;
    r->body_len = len;
  }
  Slot[slot] = r;
  if (!client_load()) {
    r->state = -1;
    return 0;
  }
  if (thread_start(r) != 0) r->state = -1;
  return 0;
}

const char *http_why_text(int why) {
  switch (why) {
  case HTTP_WHY_NAME: return "NAME NOT FOUND (DNS)";
  case HTTP_WHY_CONNECT: return "CONNECTION BLOCKED";
  case HTTP_WHY_TIMEOUT: return "TIMED OUT";
  case HTTP_WHY_SECURE: return "SECURE LINK FAILED";
  case HTTP_WHY_DROPPED: return "CONNECTION CUT";
  case HTTP_WHY_OTHER: return "NO CONNECTION";
  default: return "";
  }
}

int http_last_why(void) {
  LOCK();
  const int w = last_why;
  UNLOCK();
  return w;
}

int http_why(int slot) {
  if (slot < 0 || slot >= HTTP_SLOTS || !Slot[slot]) return HTTP_WHY_NONE;
  LOCK();
  const int w = Slot[slot]->state < 0 ? Slot[slot]->why : HTTP_WHY_NONE;
  UNLOCK();
  return w;
}

int http_poll(int slot, int *status, const char **body, size_t *len) {
  if (slot < 0 || slot >= HTTP_SLOTS || !Slot[slot]) return 2;
  req *r = Slot[slot];
  LOCK();
  const int st = r->state;
  UNLOCK();
  if (st == 0) return 0;
  if (st < 0) return -1;
  if (!r->gated) { /* (the server's gate: its panic switch, 503 "disabled"; a game too old for it, 426 "outdated") */
    r->gated = 1;
    const char *b = r->out ? (const char *)r->out : "";
    if ((r->status == 503 && strstr(b, "\"disabled\"")) || (r->status == 426 && strstr(b, "\"outdated\""))) {
      gate_kind = r->status == 503 ? HTTP_GATE_DISABLED : HTTP_GATE_OUTDATED;
      const char *nb = strstr(b, "\"min_build\":");
      gate_need = nb ? atoi(nb + 12) : 0;
    } else if (r->status == 503 && strstr(b, "\"off\"")) { /* (one service switched off: its name after "service", spaces or not) */
      const char *s = strstr(b, "\"service\"");
      if (s && (s = strchr(s + 9, ':')) != NULL) {
        while (*++s == ' ' || *s == '"') {}
        off_bits |= !strncmp(s, "versus", 6) ? HTTP_OFF_VS : !strncmp(s, "ghosts", 6) ? HTTP_OFF_GB : !strncmp(s, "ta\"", 3) ? HTTP_OFF_TA : 0;
      }
    }
  }
  if (status) *status = r->status;
  if (body) *body = r->out ? (const char *)r->out : "";
  if (len) *len = r->out_len;
  return 1;
}
