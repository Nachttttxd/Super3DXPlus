/* The Android side of the port (main.m's, for a phone like the Xiaomi Mi 6): MainActivity.java
 * hands over the SurfaceView's surface, touches, the gravity and the lifecycle; the game runs
 * on a thread of its own here with an OpenGL ES 3 context (4x MSAA) on that surface, the
 * loading thread with a context sharing it, and the sound through AAudio. Built with -DWMMT_VK
 * the game's GL goes through vkgl (Vulkan) instead: a swapchain on the surface, the loading
 * thread vkgl's second. */
#ifdef WMMT_VK
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <EGL/egl.h>
#include <EGL/eglext.h>
#ifdef WMMT_LITE
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#else
#include <aaudio/AAudio.h>
#endif
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "netdiag.h"
#include "savedata.h"
#include "bgm.h"
#include "bind.h"
#include "http.h"
#include "gl.h"
#include "hud.h"
#include "sound.h"

/* the attract movies (tools/pipeline.py convert, step movies), indexed as app_movie() returns them */
static const char *const MOVIES[3] = { "intro.mp4", "playdemo.mp4", "tutorial.mp4" };

#define TOUCH_MAX 256
typedef struct { int id, phase; float x, y; } touch_ev;
/* a game pad's input from MainActivity: a button (a BP_* code, down or up) or an axis (AXIS_*: the sticks -1..1, the triggers 0..1) */
#define PAD_MAX 128
typedef struct { int axis; int code; float v; } pad_ev;

static struct {
  JavaVM *vm;
  jobject activity;
  jmethodID show_movie, play_bgm, bgm_next, bgm_level, fail, fail_exit, exit_app, restart_app, rumble, prefer_refresh, back_result, save_copy_out, save_pick;
  int exit_sent;
  char data_dir[512], save_dir[512];
  pthread_mutex_t mx;
  pthread_cond_t cv;
  ANativeWindow *window; /* the surface to draw on (NULL while there is none) */
  int window_changed, paused, started;
  touch_ev touches[TOUCH_MAX];
  int n_touch;
  int press_start, movie_done_ev, memory_warning, back_ev;
  pad_ev pads[PAD_MAX];
  int n_pad;
  int touch_ui, touch_ui_new; /* the on-screen touch controls (MainActivity's choice: on, off, or off while a pad is used) */
  float tilt;
  int tilt_new, wants_tilt;
  /* the game thread's own */
#ifdef WMMT_VK
  int vk_up, have_surface;
  VkSurfaceKHR vk_surface;
#endif
  EGLDisplay dpy;
  EGLConfig config;
  EGLContext ctx, load_ctx;
  EGLSurface surface;
  int fb_w, fb_h;
  int view_w, view_h, view_x, view_y, aspect; /* the picture's place on the screen (ASPECT RATIO: picture_layout) and the choice it was made for */
  GLuint pic_fbo, pic_tex, pic_rb; /* the picture's own buffer while it does not fill the screen */
  int pic_w, pic_h;
  float touch_k, touch_edge;
  int panel_w, panel_h; /* the SurfaceView's own size (MainActivity's surfaceChanged), whatever the buffers' */
  int out_pct;          /* SCREEN RESOLUTION as the window's buffers have it: 100 the panel's own, less a smaller buffer the system scales up (issue 127) */
  float touch_s;        /* the touches' panel pixels to the buffers' */
  int movie; /* shown, -1 none */
  const char *bgm;
#ifdef WMMT_LITE
  SLObjectItf sl, sl_mix, sl_player;
  SLPlayItf sl_play;
  SLAndroidSimpleBufferQueueItf sl_queue;
  int audio;
#else
  AAudioStream *audio;
#endif
} A = { .movie = -1, .touch_ui = 1 };

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + t.tv_nsec * 1e-9;
}

/* ---- sound: sound.c's mix, 44.1 kHz stereo int16, low latency ---- */
#ifdef WMMT_LITE
/* Lite: OpenSL ES (Android 5; AAudio came with 8): two buffers in a queue, each mixed while the other plays */
#define SL_FRAMES 1024
static short sl_buf[2][SL_FRAMES * 2];
static int sl_next;

static void sl_cb(SLAndroidSimpleBufferQueueItf q, void *ctx) {
  (void)ctx;
  short *b = sl_buf[sl_next];
  sl_next ^= 1;
  memset(b, 0, sizeof sl_buf[0]);
  snd_mix(b, SL_FRAMES);
  bgm_mix(b, SL_FRAMES);
  (*q)->Enqueue(q, b, sizeof sl_buf[0]);
}

static void audio_open(void) {
  if (slCreateEngine(&A.sl, 0, NULL, 0, NULL, NULL) != SL_RESULT_SUCCESS || (*A.sl)->Realize(A.sl, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) return;
  SLEngineItf eng;
  (*A.sl)->GetInterface(A.sl, SL_IID_ENGINE, &eng);
  if ((*eng)->CreateOutputMix(eng, &A.sl_mix, 0, NULL, NULL) != SL_RESULT_SUCCESS || (*A.sl_mix)->Realize(A.sl_mix, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) return;
  SLDataLocator_AndroidSimpleBufferQueue loc = { SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 2 };
  SLDataFormat_PCM fmt = { SL_DATAFORMAT_PCM, 2, (SLuint32)SND_RATE * 1000, SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
                           SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN };
  SLDataSource src = { &loc, &fmt };
  SLDataLocator_OutputMix out = { SL_DATALOCATOR_OUTPUTMIX, A.sl_mix };
  SLDataSink sink = { &out, NULL };
  const SLInterfaceID ids[1] = { SL_IID_ANDROIDSIMPLEBUFFERQUEUE };
  const SLboolean req[1] = { SL_BOOLEAN_TRUE };
  if ((*eng)->CreateAudioPlayer(eng, &A.sl_player, &src, &sink, 1, ids, req) != SL_RESULT_SUCCESS ||
      (*A.sl_player)->Realize(A.sl_player, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
    fprintf(stderr, "sound: no OpenSL ES player\n");
    return;
  }
  (*A.sl_player)->GetInterface(A.sl_player, SL_IID_PLAY, &A.sl_play);
  (*A.sl_player)->GetInterface(A.sl_player, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &A.sl_queue);
  (*A.sl_queue)->RegisterCallback(A.sl_queue, sl_cb, NULL);
  sl_cb(A.sl_queue, NULL);
  sl_cb(A.sl_queue, NULL);
  (*A.sl_play)->SetPlayState(A.sl_play, SL_PLAYSTATE_PLAYING);
  A.audio = 1;
}

static void audio_pause(int pause) {
  if (A.audio) (*A.sl_play)->SetPlayState(A.sl_play, pause ? SL_PLAYSTATE_PAUSED : SL_PLAYSTATE_PLAYING);
}
#else

static aaudio_data_callback_result_t audio_cb(AAudioStream *s, void *user, void *data, int32_t frames) {
  snd_mix((short *)data, frames);
  bgm_mix((short *)data, frames); /* (the music: bgm.c, decoded whole and looped sample-accurately) */
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void audio_error(AAudioStream *s, void *user, aaudio_result_t err);

static void audio_open(void) {
  AAudioStreamBuilder *b;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setChannelCount(b, 2);
  AAudioStreamBuilder_setSampleRate(b, SND_RATE);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
  AAudioStreamBuilder_setErrorCallback(b, audio_error, NULL);
  if (AAudioStreamBuilder_openStream(b, &A.audio) == AAUDIO_OK) AAudioStream_requestStart(A.audio);
  else A.audio = NULL;
  AAudioStreamBuilder_delete(b);
}

/* the output went away (headphones in or out): a new stream, from a thread of its own as
 * AAudio asks */
static void *audio_reopen(void *arg) {
  if (A.audio) AAudioStream_close(A.audio);
  A.audio = NULL;
  audio_open();
  return NULL;
}

static void audio_error(AAudioStream *s, void *user, aaudio_result_t err) {
  if (err != AAUDIO_ERROR_DISCONNECTED) return;
  pthread_t t;
  if (pthread_create(&t, NULL, audio_reopen, NULL) == 0) pthread_detach(t);
}

static void audio_pause(int pause) {
  if (!A.audio) return;
  if (pause) AAudioStream_requestPause(A.audio);
  else AAudioStream_requestStart(A.audio);
}
#endif

/* ---- calls up to MainActivity (the game thread is attached to the VM) ---- */

static JNIEnv *env_here(void) {
  JNIEnv *env = NULL;
  if ((*A.vm)->GetEnv(A.vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) (*A.vm)->AttachCurrentThread(A.vm, &env, NULL);
  return env;
}

static void call_str(jmethodID m, const char *s) {
  JNIEnv *env = env_here();
  jstring js = s ? (*env)->NewStringUTF(env, s) : NULL;
  (*env)->CallVoidMethod(env, A.activity, m, js);
  if (js) (*env)->DeleteLocalRef(env, js);
}

/* SAVE DATA (app_savedata_hooks): an export copied to Downloads/Super3DX, the file picker for an import (MainActivity.saveCopyOut, savePick) */
static void save_copy_out(const char *path) { call_str(A.save_copy_out, path); }
static void save_pick(const char *exports_dir) { call_str(A.save_pick, exports_dir); }

/* the movie the attract loop wants and the BGM (main.m syncMovie) */
static void sync_movie(void) {
  int want = app_movie();
  if (want != A.movie) {
    A.movie = want;
    call_str(A.show_movie, want >= 0 ? MOVIES[want] : NULL);
  }
  const char *track = app_bgm();
  if (track != A.bgm) {
    A.bgm = track;
    bgm_play(track);
  }
  bgm_next(app_bgm_next()); /* (the 10-in-a-row's next loop, crossfaded in) */
  /* (the story ending's fade out) */
  static float level = 1.0f;
  float l = app_bgm_level();
  if (l != level) {
    level = l;
    bgm_level(l);
  }
}

/* ---- GL ---- */

/* SCREEN RESOLUTION (issue 127): the window's buffers at a share of the panel, the system's compositor scaling them up; what stayed at the
 * panel's size whatever the 3D's own scale (the HUD, the picture's last pass, the swapchain's store) is drawn smaller. 100: the panel's own. */
static void out_geometry(void) {
  if (!A.window) return;
  const int pw = A.panel_w > 0 ? A.panel_w : ANativeWindow_getWidth(A.window), ph = A.panel_h > 0 ? A.panel_h : ANativeWindow_getHeight(A.window);
  if (A.out_pct > 0 && A.out_pct < 100 && pw > 0 && ph > 0) {
    ANativeWindow_setBuffersGeometry(A.window, (pw * A.out_pct / 100) & ~1, (ph * A.out_pct / 100) & ~1, 0);
  } else {
    ANativeWindow_setBuffersGeometry(A.window, 0, 0, 0); /* (the window's own size again) */
  }
}

static void touch_scale(void) {
  A.touch_s = A.panel_w > 0 && A.fb_w > 0 ? (float)A.fb_w / (float)A.panel_w : 1.0f;
  fprintf(stderr, "screen resolution %d%%: buffers %dx%d on a %dx%d panel\n", A.out_pct > 0 ? A.out_pct : 100, A.fb_w, A.fb_h, A.panel_w, A.panel_h);
}

#ifdef WMMT_VK
/* Vulkan (vkgl): the pipelines it made last time from save_dir; the programs it has no SPIR-V
 * for written there too, for the next build */
static int egl_init(void) {
  static const char *const ext[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
  if (vkgl_create(ext, 2) != 0) return -1;
  char path[600];
  snprintf(path, sizeof path, "%s/vk_pipelines.bin", A.save_dir);
  vkgl_pipeline_cache_file(path);
  setenv("VKGL_MISSING_DIR", A.save_dir, 1);
  A.vk_up = 1;
  A.load_ctx = (EGLContext)1; /* (a loading thread: vkgl's second) */
  return 0;
}

static void *loader(void *arg) {
  vkgl_thread_loader();
  app_loader();
  return NULL;
}

/* the surface MainActivity has now (under A.mx): its swapchain, or none */
static void take_window(void) {
  A.window_changed = 0;
  if (A.have_surface) {
    vkgl_release_surface(); /* (the surface with it) */
    A.vk_surface = VK_NULL_HANDLE;
    A.have_surface = 0;
  }
  if (!A.window) return;
  VkAndroidSurfaceCreateInfoKHR ci = { VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR };
  ci.window = A.window;
  out_geometry();
  if (vkCreateAndroidSurfaceKHR(vkgl_instance(), &ci, NULL, &A.vk_surface) != VK_SUCCESS ||
      vkgl_surface(A.vk_surface, ANativeWindow_getWidth(A.window), ANativeWindow_getHeight(A.window)) != 0) {
    fprintf(stderr, "no Vulkan surface\n");
    return;
  }
  A.have_surface = 1;
  vkgl_screen_size(&A.fb_w, &A.fb_h);
  fprintf(stderr, "surface %dx%d (Vulkan)\n", A.fb_w, A.fb_h);
  touch_scale();
}
#define SURFACE_UP A.have_surface
#else
#define SURFACE_UP (A.surface != EGL_NO_SURFACE)

static int egl_init(void) {
  A.dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(A.dpy, NULL, NULL)) return -1;
  /* 8-bit colour, depth 24 + stencil 8 (the cars' shadows), 4x MSAA where there is (an
   * Adreno resolves it on chip, nearly free) */
  int es = 3;
#ifdef WMMT_LITE
  /* Lite: no MSAA (an old GPU's bandwidth), OpenGL ES 3 or else 2 (gl.h is the ES2 header; ES3's calls are only looked up) */
  for (int samples = 0;; es = 2) {
#else
  for (int samples = 4; samples >= 0; samples -= 4) {
#endif
    const EGLint attr[] = { EGL_RENDERABLE_TYPE, es == 3 ? EGL_OPENGL_ES3_BIT_KHR : EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0,
                            EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
                            EGL_SAMPLE_BUFFERS, samples ? 1 : 0, EGL_SAMPLES, samples, EGL_NONE };
    EGLint n = 0;
    if (eglChooseConfig(A.dpy, attr, &A.config, 1, &n) && n == 1) {
      fprintf(stderr, "EGL config: %d samples\n", samples);
      break;
    }
#ifdef WMMT_LITE
    if (es == 2) return -1;
#else
    if (!samples) return -1;
#endif
  }
  const EGLint ca[] = { EGL_CONTEXT_CLIENT_VERSION, es, EGL_NONE };
  A.ctx = eglCreateContext(A.dpy, A.config, EGL_NO_CONTEXT, ca);
  if (A.ctx == EGL_NO_CONTEXT) return -1;
  A.load_ctx = eglCreateContext(A.dpy, A.config, A.ctx, ca);
  return 0;
}

static void *loader(void *arg) {
  const EGLint pa[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
  EGLSurface pb = eglCreatePbufferSurface(A.dpy, A.config, pa);
  if (!eglMakeCurrent(A.dpy, pb, pb, A.load_ctx)) {
    fprintf(stderr, "loading thread: no context\n");
    return NULL;
  }
  app_loader();
  return NULL;
}

/* the surface MainActivity has now (under A.mx): made current, or none */
static void take_window(void) {
  if (A.surface != EGL_NO_SURFACE) {
    eglMakeCurrent(A.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(A.dpy, A.surface);
    A.surface = EGL_NO_SURFACE;
  }
  A.window_changed = 0;
  if (!A.window) return;
  out_geometry();
  A.surface = eglCreateWindowSurface(A.dpy, A.config, A.window, NULL);
  if (A.surface == EGL_NO_SURFACE || !eglMakeCurrent(A.dpy, A.surface, A.surface, A.ctx)) {
    fprintf(stderr, "no window surface: 0x%x\n", eglGetError());
    A.surface = EGL_NO_SURFACE;
    return;
  }
  eglQuerySurface(A.dpy, A.surface, EGL_WIDTH, &A.fb_w);
  eglQuerySurface(A.dpy, A.surface, EGL_HEIGHT, &A.fb_h);
  eglSwapInterval(A.dpy, 1);
  fprintf(stderr, "surface %dx%d\n", A.fb_w, A.fb_h);
  touch_scale();
}
#endif

/* The 60 FPS LOCK: the game's clock is 60 Hz, and a 90 or 120 Hz panel that cannot hold a frame per refresh falls to half of it (45 on a 90 Hz
 * one). ANativeWindow_setFrameRate (Android 11) asks the system to run the screen at 60 Hz for this window, and 0 hands the choice back. Looked
 * up at run time: older systems do not have it, and the lock then does nothing. */
static void frame_lock_apply(void) {
  static int applied = -1;
  static ANativeWindow *win;
  int want = app_frame_pref();
  if (!A.window || (want == applied && win == A.window)) return;
  typedef int32_t (*set_rate_fn)(ANativeWindow *, float, int8_t);
  static set_rate_fn set_rate;
  static int looked;
  if (!looked) {
    looked = 1;
    void *lib = dlopen("libandroid.so", RTLD_NOW);
    set_rate = (set_rate_fn)dlsym(lib ? lib : RTLD_DEFAULT, "ANativeWindow_setFrameRate");
    if (!set_rate) fprintf(stderr, "frame rate: this Android has no ANativeWindow_setFrameRate, the 60 FPS LOCK does nothing\n");
  }
  applied = want, win = A.window;
  if (!set_rate) return;
  int32_t r = set_rate(A.window, (float)want, want == 60 ? 1 /* fixed source */ : 0 /* default */);
  if (want) fprintf(stderr, "frame rate: asked the system for %d Hz (setFrameRate %d)\n", want, r);
  else fprintf(stderr, "frame rate: left to the system (setFrameRate %d)\n", r);
  /* the window's preferred display mode too (Java, MainActivity.preferRefresh): a frame rate request is only a hint, and a phone that holds a game to 60 Hz has answered it with success and kept
   * 60 (issue 36); a display mode asked for by the window outranks it */
  if (A.prefer_refresh) {
    JNIEnv *env = env_here();
    (*env)->CallVoidMethod(env, A.activity, A.prefer_refresh, (jint)want);
  }
}

/* The other half of the lock. A 120 Hz panel is a multiple of 60, so the system may well keep it at 120 whatever the window asks (the Thor does), and
 * then the game would run a frame on every refresh with only every second one holding a step: uneven, and twice the drawing. With the lock on and a
 * display of a whole multiple k of 60 Hz, one frame is drawn per k refreshes instead, each on its own step. The refreshes are counted from the
 * Choreographer's callbacks (their time is the refresh's own, whatever the clock says): the loop waits for the k-th after the last frame began, so
 * the frame it then draws is shown at the refresh after it, for k refreshes. Looked up at run time (Android 7 or later; none: no waiting). */
typedef void (*vsync_cb)(long frame_ns, void *data);
static void *(*choreo_get)(void);
static void (*choreo_post)(void *, vsync_cb, void *);
static void *choreo;
static long vsync_ns;
static int vsync_got;
static void on_vsync(long ns, void *data) {
  (void)data;
  vsync_ns = ns, vsync_got = 1;
}

/* the next refresh's time, waiting for it (0: none came within 60 ms, the surface is gone or the app is in the background) */
static long next_vsync(void) {
  vsync_got = 0;
  choreo_post(choreo, on_vsync, NULL);
  for (int tries = 0; tries < 3 && !vsync_got; ++tries) ALooper_pollOnce(30, NULL, NULL, NULL);
  return vsync_got ? vsync_ns : 0;
}

static int choreo_ready(void) {
  static int state; /* 0 not tried, 1 working, -1 not available */
  if (state == 0) {
    void *lib = dlopen("libandroid.so", RTLD_NOW);
    choreo_get = lib ? (void *(*)(void))dlsym(lib, "AChoreographer_getInstance") : NULL;
    choreo_post = lib ? (void (*)(void *, vsync_cb, void *))dlsym(lib, "AChoreographer_postFrameCallback") : NULL;
    if (choreo_get && choreo_post) {
      ALooper_prepare(0);
      choreo = choreo_get();
    }
    state = choreo ? 1 : -1;
    fprintf(stderr, "frame rate: %s\n", state == 1 ? "counting refreshes through the Choreographer" : "no Choreographer, the lock only asks the system");
  }
  return state == 1;
}

/* Test (MT3DX_LOWLAT=1 in test.env): a frame per refresh at most, each begun at a refresh. Without it a 60 Hz screen (where the lock waits for
 * nothing) holds the game back only when the swapchain has no free image, so the game runs as far ahead of the screen as the system's queue
 * allows, two frames or so, and a press is that much later on screen. Waiting for the refresh keeps the queue empty: a frame late by a refresh
 * is then seen as one, as on the Pi's SDL_VIDEO_DOUBLE_BUFFER. */
/* (test log: when the frame's parts began and ended, now_s: its loop's top, the app's frame, the present; for lowlat_wait's line on a late frame) */
static double FT_TOP, FT_APP0, FT_APP1, FT_LOCK, FT_MOVIE, FT_RUMBLE, FT_P0, FT_P1;

/* Test (MT3DX_HINT=1 in test.env): Android 13's performance hint for the game thread. Each frame's work time goes to the system against a target of
 * a refresh, so the CPU's clocks are raised before a frame runs long, not after (with the low latency wait the CPU idles a third of each frame and
 * may be clocked down for it). Looked up at run time; an older Android: nothing. */
static void perf_hint(double work_s) {
  static int on = -1;
  static void *session;
  static int (*report)(void *, int64_t);
  if (on < 0) {
    on = getenv("MT3DX_HINT") && atoi(getenv("MT3DX_HINT")) > 0;
    if (!on) return;
    void *lib = dlopen("libandroid.so", RTLD_NOW);
    void *(*get_manager)(void) = lib ? (void *(*)(void))dlsym(lib, "APerformanceHint_getManager") : NULL;
    void *(*create)(void *, const int32_t *, size_t, int64_t) = lib ? (void *(*)(void *, const int32_t *, size_t, int64_t))dlsym(lib, "APerformanceHint_createSession") : NULL;
    report = lib ? (int (*)(void *, int64_t))dlsym(lib, "APerformanceHint_reportActualWorkDuration") : NULL;
    void *manager = get_manager ? get_manager() : NULL;
    const int32_t tid = (int32_t)gettid();
    session = manager && create && report ? create(manager, &tid, 1, 1000000000LL / 60) : NULL;
    fprintf(stderr, "frame rate: MT3DX_HINT: %s\n", session ? "the game thread's work times go to the system's performance hint (target 16.7 ms)" : "no performance hint on this Android");
    if (!session) on = 0;
  }
  if (on && work_s > 0) report(session, (int64_t)(work_s * 1e9));
}

static void lowlat_wait(void) {
  static int on = -1;
  if (on < 0) {
    on = getenv("MT3DX_LOWLAT") && atoi(getenv("MT3DX_LOWLAT")) > 0;
    if (on) fprintf(stderr, "frame rate: MT3DX_LOWLAT: each frame waits for the next refresh (no frames queued ahead)\n");
  }
  if (!(on && A.window && choreo_ready())) return;
  /* (test log: a frame begun a refresh or more after the last one's, and why: its work ran past the refresh, or the callback came late) */
  static long prev_vs;
  static double prev_out;
  static int frames, late, overran;
  static long period = 16666667; /* a refresh, ns: the shortest gap seen between two frames' refreshes (60.3 Hz on the Retroid) */
  const double t_in = now_s();
  if (prev_out > 0) perf_hint(t_in - prev_out);
  /* A frame whose work ran past the next refresh: the next frame starts at once, not at the refresh after (one frame queued, as without the wait).
   * Waiting cost a whole refresh for every frame a little over one, and a race that fell behind ran two steps a frame, each over a refresh again:
   * held at 30 fps for good (the Retroid's story races, 1.1.2's perf.log). Once the frames fit a refresh again, each waits for one as before. */
  if (prev_vs && (long)(t_in * 1e9) - prev_vs > period + period / 8) {
    ++overran;
    const long behind = (long)(t_in * 1e9) - prev_vs;
    prev_vs += behind / period * period; /* (the refresh just passed: the frame after this one waits for the next) */
    prev_out = t_in;
    return;
  }
  const long vs = next_vsync();
  const double t_out = now_s();
  if (vs && prev_vs) {
    const double gap = (double)(vs - prev_vs) * 1e-6;
    if (vs - prev_vs > 8000000 && vs - prev_vs < period) period = vs - prev_vs;
    ++frames;
    if (gap > 25.0) {
      ++late;
      fprintf(stderr, "lowlat late: t %.3f racing %d: %.1f ms between the refreshes two frames began at; the frame's work %.1f ms, ended %.1f ms after its refresh; waited %.1f ms; the callback came %.1f ms after its refresh\n",
              t_out, app_racing(), gap, (t_in - prev_out) * 1e3, t_in * 1e3 - (double)prev_vs * 1e-6, (t_out - t_in) * 1e3, t_out * 1e3 - (double)vs * 1e-6);
      fprintf(stderr, "lowlat late:   its parts: wait for input %.1f, input %.1f, app frame %.1f, frame rate %.1f, movie and bgm %.1f, rumble %.1f, then %.1f, present %.1f, then %.1f ms\n",
              (FT_TOP - prev_out) * 1e3, (FT_APP0 - FT_TOP) * 1e3, (FT_APP1 - FT_APP0) * 1e3, (FT_LOCK - FT_APP1) * 1e3, (FT_MOVIE - FT_LOCK) * 1e3, (FT_RUMBLE - FT_MOVIE) * 1e3,
              (FT_P0 - FT_RUMBLE) * 1e3, (FT_P1 - FT_P0) * 1e3, (t_in - FT_P1) * 1e3);
    }
    if (frames >= 3600) {
      fprintf(stderr, "lowlat: %d of %d frames began a refresh late; %d frames ran past a refresh, the next begun at once\n", late, frames, overran);
      frames = late = overran = 0;
    }
  }
  prev_vs = vs, prev_out = t_out;
}

static void frame_lock_wait(void) {
  static double period; /* a refresh, ns (0: not measured since the lock went on or the surface changed) */
  static int k;
  static long begun; /* the refresh the last frame began at */
  static int was_on, off;
  int on = app_frame_lock();
  if (!on || !A.window) {
    period = 0, was_on = 0, k = 0;
    lowlat_wait();
    return;
  }
  if (!choreo_ready()) return;
  if (!was_on) was_on = 1, period = 0; /* (measured again: the panel may have changed its rate for the lock) */
  if (period == 0) { /* the refresh period, from 30 of them (a quarter of a second at 120 Hz) */
    long first = next_vsync(), last = first;
    int n = 0;
    while (first && n < 30) {
      long t = next_vsync();
      if (!t) break;
      last = t, ++n;
    }
    if (!first || n < 10) return;
    period = (double)(last - first) / n;
    double hz = 1e9 / period;
    k = (int)(hz / 60.0 + 0.5);
    if (k < 2 || fabs(hz / (60.0 * k) - 1.0) > 0.05) k = 1; /* (60 Hz, or one that is no multiple: 90 Hz has no even split) */
    if (k > 1) fprintf(stderr, "frame rate: the display runs at %.1f Hz: the lock draws a frame every %d refreshes\n", hz, k);
    else fprintf(stderr, "frame rate: the display runs at %.1f Hz, no whole multiple of 60 above 1: the lock waits for no refresh\n", hz);
    begun = last;
  }
  if (k < 2) {
    lowlat_wait();
    return;
  }
  /* Wait for the refresh nearest the next game step's time, a 60th of a second after the last one's: that is k refreshes after the last frame, and one
   * fewer now and then when the panel is a little under k * 60 Hz (the Thor's 120 Hz is 118.4), which keeps the game at 60 steps a second, as the host's
   * is, in place of 59.2 and a step added every second or so to keep up. A late frame starts the clock again from where it is. */
  begun += 1000000000L / 60;
  long want = begun, at = 0, prev = 0;
  for (int tries = 0; tries < 12; ++tries) {
    at = next_vsync();
    /* (two refreshes in a row tell the display's rate as it is now: the system may have changed it since it was measured) */
    if (at && prev) {
      if (fabs((double)(at - prev) / period - 1.0) <= 0.25) off = 0;
      else if (++off >= 4) { /* (a late callback now and then is only the phone being busy: four in a row is a new rate) */
        period = 0, off = 0;
        break;
      }
    }
    prev = at;
    if (!at || at >= want - (long)(period * 0.5)) break;
  }
  if (at && at > begun + (long)(period * 2.5)) begun = at; /* (late by more than two refreshes) */
}

/* The picture's place on the screen, and the touches' way to the game's 1024x768 layout (768 high in the picture; a phone's 16:9 is wider: main.m).
 * ASPECT RATIO (the display options' row, issue 111): FREE the whole screen, 4:3 or 16:9 the largest of that shape in the middle. */
static void picture_layout(void) {
  A.view_w = A.fb_w, A.view_h = A.fb_h;
#ifdef WMMT_VK
  if (A.aspect == 1 || A.aspect == 2) {
    const long aw = A.aspect == 1 ? 4 : 16, ah = A.aspect == 1 ? 3 : 9;
    long w = A.fb_h * aw / ah, h = A.fb_w * ah / aw;
    if (w < A.fb_w - 1) A.view_w = (int)(w & ~1L);
    else if (h < A.fb_h - 1) A.view_h = (int)(h & ~1L);
  }
#endif
  A.view_x = (A.fb_w - A.view_w) / 2, A.view_y = (A.fb_h - A.view_h) / 2;
  A.touch_k = 768.0f / (float)A.view_h;
  A.touch_edge = ((float)A.view_w * A.touch_k - 1024.0f) * 0.5f;
  if (A.touch_edge < 1.0f) A.touch_edge = 0;
}

/* once a frame: another ASPECT RATIO, or a screen of another size (a folding phone opened) */
static void picture_update(void) {
  static int w, h;
  const int asp = app_aspect();
  if (asp == A.aspect && w == A.fb_w && h == A.fb_h) return;
  if (asp != A.aspect) fprintf(stderr, "aspect ratio: %s\n", asp == 1 ? "4:3" : asp == 2 ? "16:9" : "FREE");
  A.aspect = asp, w = A.fb_w, h = A.fb_h;
  picture_layout();
  /* (the race's touch keys stay at the screen's own sides, out in the bars) */
  app_key_edge(A.view_x > 0 ? ((float)A.fb_w * A.touch_k - 1024.0f) * 0.5f : 0.0f);
  app_resize(A.view_w, A.view_h);
}

#ifdef WMMT_VK
/* the picture drawn into a buffer of its size, when it does not fill the screen */
static void picture_begin(void) {
  if (A.view_w == A.fb_w && A.view_h == A.fb_h) return;
  if (!A.pic_fbo) {
    glGenTextures(1, &A.pic_tex);
    glGenRenderbuffers(1, &A.pic_rb);
    glGenFramebuffers(1, &A.pic_fbo);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, A.pic_fbo);
  if (A.pic_w == A.view_w && A.pic_h == A.view_h) return;
  A.pic_w = A.view_w, A.pic_h = A.view_h;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, A.pic_tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, A.pic_w, A.pic_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindRenderbuffer(GL_RENDERBUFFER, A.pic_rb);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, A.pic_w, A.pic_h);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, A.pic_tex, 0);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, A.pic_rb);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, A.pic_rb);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "aspect ratio: the picture's framebuffer is incomplete\n");
}

/* ... and put on the screen: black, the touch keys across all of it, then the picture over its middle (the keys' part on it is in it already, under
 * its fades and the pause) */
static void picture_end(void) {
  if (A.view_w == A.fb_w && A.view_h == A.fb_h) return;
  static PFNGLDISCARDFRAMEBUFFEREXTPROC discard_fb;
  static PFNGLBLITFRAMEBUFFERNVPROC blit;
  if (!discard_fb) discard_fb = (PFNGLDISCARDFRAMEBUFFEREXTPROC)eglGetProcAddress("glDiscardFramebufferEXT");
  if (!blit) blit = (PFNGLBLITFRAMEBUFFERNVPROC)eglGetProcAddress("glBlitFramebuffer");
  const GLenum at[] = { GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT }, screen[] = { GL_DEPTH_EXT, GL_STENCIL_EXT };
  glBindFramebuffer(GL_FRAMEBUFFER, A.pic_fbo);
  if (discard_fb) discard_fb(GL_FRAMEBUFFER, 2, at);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glBindVertexArrayOES(0);
  glViewport(0, 0, A.fb_w, A.fb_h);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_STENCIL_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDepthMask(GL_TRUE);
  glStencilMask(0xff);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  app_bar_keys();
  if (discard_fb) discard_fb(GL_FRAMEBUFFER, 2, screen);
  glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, A.pic_fbo);
  if (blit) blit(0, 0, A.view_w, A.view_h, A.view_x, A.view_y, A.view_x + A.view_w, A.view_y + A.view_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
#else
static void picture_begin(void) {}
static void picture_end(void) {}
#endif

static int start_game(void) {
  fprintf(stderr, "start_game\n");
  app_save_dir(A.save_dir);
  picture_layout();
#ifndef WMMT_LITE
  app_console();
#endif
  app_frame_lock_row(1);
  app_out_row(1);
#ifdef WMMT_VK
  app_aspect_row(1);
#endif
  /* the keys a little smaller than the iPhone's 1.3, under the meters' plate and the shift gate */
  app_wide(A.touch_edge, A.touch_edge > 0 ? 1.2f : 1.0f);
  if (app_init(A.data_dir, A.fb_w, A.fb_h, 1024, 768) != 0) {
    fprintf(stderr, "%s\n", app_error());
    call_str(A.fail, app_error());
    return -1;
  }
  bgm_init(A.data_dir);
  audio_open();
  pthread_t t;
  if (A.load_ctx != EGL_NO_CONTEXT && pthread_create(&t, NULL, loader, NULL) == 0) pthread_detach(t);
  else fprintf(stderr, "no loading thread: the menu frames load\n");
  return 0;
}

/* ---- the game pad (the Retroid Pocket's own controls, a Bluetooth one): what the SDL player does with SDL's controller events, bind.h's BP_* codes
 * for the buttons and the sticks' and triggers' directions, the analog axes for steering, gas and brake; a held one repeats for the menus ---- */
static double PAD_NEXT[BP_COUNT];
static int PAD_HELD[BP_COUNT];

static void pad_input(int code, int down) {
  if (code < 0 || code >= BP_COUNT || PAD_HELD[code] == down) return;
  PAD_HELD[code] = down;
  if (down) PAD_NEXT[code] = now_s() + 0.4;
  app_input(BIND_PAD, code, down, 0);
}

static void pad_axis_input(int code, float v, float on, float off) { pad_input(code, PAD_HELD[code] ? v > off : v > on); }

static void pad_events(const pad_ev *e, int n) {
  for (int i = 0; i < n; ++i) {
    if (e[i].axis < 0) {
      pad_input(e[i].code, e[i].v > 0.5f);
      continue;
    }
    float v = e[i].v;
    app_axis(e[i].axis, v);
    switch (e[i].axis) {
    case AXIS_LEFTX:
      pad_axis_input(BP_STICK_LEFT, -v, 0.43f, 0.24f);
      pad_axis_input(BP_STICK_RIGHT, v, 0.43f, 0.24f);
      break;
    case AXIS_LEFTY:
      pad_axis_input(BP_STICK_UP, -v, 0.43f, 0.24f);
      pad_axis_input(BP_STICK_DOWN, v, 0.43f, 0.24f);
      break;
    case AXIS_RIGHTX: /* (bindable: shifting on the right stick, issue 161) */
      pad_axis_input(BP_RSTICK_LEFT, -v, 0.43f, 0.24f);
      pad_axis_input(BP_RSTICK_RIGHT, v, 0.43f, 0.24f);
      break;
    case AXIS_RIGHTY:
      pad_axis_input(BP_RSTICK_UP, -v, 0.43f, 0.24f);
      pad_axis_input(BP_RSTICK_DOWN, v, 0.43f, 0.24f);
      break;
    case AXIS_TRIGR: pad_axis_input(BP_RT, v, 0.5f, 0.25f); break;
    case AXIS_TRIGL: pad_axis_input(BP_LT, v, 0.5f, 0.25f); break;
    }
  }
  double t = now_s();
  for (int c = 0; c < BP_COUNT; ++c)
    if (PAD_HELD[c] && t >= PAD_NEXT[c]) {
      app_input(BIND_PAD, c, 1, 1); /* (held: the menus move on, the race ignores it) */
      PAD_NEXT[c] = t + 0.12;
    }
}

/* the pad's rumble (haptic.h through app_rumble, as the SDL player's pad_rumble_frame): sent to MainActivity each frame it changes and again every 80 ms
 * while it is on (each lasts 120 ms there, so a frozen game lets it die); 0 once when it ends */
static void pad_rumble_frame(void) {
  static float sent_lo, sent_hi;
  static double sent_at;
  float lo, hi;
  app_rumble(&lo, &hi);
  double now = now_s();
  int on = lo > 0.0f || hi > 0.0f, was = sent_lo > 0.0f || sent_hi > 0.0f;
  int changed = fabsf(lo - sent_lo) > 0.03f || fabsf(hi - sent_hi) > 0.03f || on != was;
  if (!changed && !(on && now - sent_at >= 0.08)) return;
  JNIEnv *env = env_here();
  (*env)->CallVoidMethod(env, A.activity, A.rumble, (jfloat)lo, (jfloat)hi);
  sent_lo = lo, sent_hi = hi, sent_at = now;
}

static void *game(void *arg) {
  env_here();
  if (egl_init() != 0) {
    call_str(A.fail, "no OpenGL ES 3 on this phone");
    return NULL;
  }
  double last = 0;
  int failed = 0, away = 0;
  for (;;) {
    touch_ev tv[TOUCH_MAX];
    int nt, press, done, warn, back, tilt_new;
    float tilt;
    pthread_mutex_lock(&A.mx);
    while (A.paused || (!A.window && !A.window_changed)) {
      if (A.started && !away && !failed) {
        app_suspend(1); /* the loading thread stops too */
#ifdef WMMT_VK
        vkgl_pipeline_cache_save();
#endif
        audio_pause(1);
        away = 1;
      }
      last = 0;
      pthread_cond_wait(&A.cv, &A.mx);
    }
    if (A.window_changed) take_window();
    nt = A.n_touch;
    memcpy(tv, A.touches, nt * sizeof *tv);
    A.n_touch = 0;
    pad_ev pv[PAD_MAX];
    int np = A.n_pad, touch_ui = A.touch_ui, touch_ui_new = A.touch_ui_new;
    memcpy(pv, A.pads, np * sizeof *pv);
    A.n_pad = 0;
    A.touch_ui_new = 0;
    press = A.press_start, done = A.movie_done_ev, warn = A.memory_warning, back = A.back_ev;
    A.press_start = A.movie_done_ev = A.memory_warning = A.back_ev = 0;
    tilt = A.tilt, tilt_new = A.tilt_new;
    A.tilt_new = 0;
    pthread_mutex_unlock(&A.mx);
    FT_TOP = now_s();
    if (!SURFACE_UP) continue;
    if (!A.started) {
      A.started = 1;
      failed = start_game() != 0;
    }
    if (failed) {
      usleep(100000);
      continue;
    }
    if (away) {
      app_suspend(0);
      audio_pause(0);
      away = 0;
    }
    if (warn) app_memory_warning();
    if (done) {
      A.movie = -1;
      app_movie_done();
    }
    if (press) app_press_start();
    for (; back > 0; --back) { /* the back key: a screen back in the menus, the pause in a race; on the starting page, twice to leave (MainActivity.backResult) */
      int r = app_back_key("BACK");
      if (r) (*env_here())->CallVoidMethod(env_here(), A.activity, A.back_result, (jint)r);
    }
    if (touch_ui_new) hud_set_style(touch_ui ? HUD_STYLE_TOUCH : HUD_STYLE_ARCADE);
    picture_update();
    pad_events(pv, np);
    for (int i = 0; i < nt; ++i)
      app_touch((void *)(intptr_t)(tv[i].id + 1), tv[i].phase, (tv[i].x * A.touch_s - (float)A.view_x) * A.touch_k - A.touch_edge, (tv[i].y * A.touch_s - (float)A.view_y) * A.touch_k);
    { /* SCREEN RESOLUTION changed (or read from the options at the start): the surface again, its buffers at the new size, next frame */
      const int want = app_out_pct();
      if (want != (A.out_pct > 0 ? A.out_pct : 100) && A.window) {
        A.out_pct = want;
        pthread_mutex_lock(&A.mx);
        A.window_changed = 1;
        pthread_mutex_unlock(&A.mx);
      }
    }
    A.wants_tilt = app_wants_tilt();
    if (tilt_new) app_tilt(tilt);
    double now = now_s();
    float dt = last > 0 ? (float)(now - last) : 1.0f / 30.0f;
    last = now;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    picture_begin();
    if (getenv("MT3DX_AUTODRIVE") && app_racing()) { /* tests: the accelerator held in a race, only below MT3DX_AUTODRIVE_KMH */
      app_key(APP_KEY_ACCEL, !getenv("MT3DX_AUTODRIVE_KMH") || app_speed_kmh() < (float)atof(getenv("MT3DX_AUTODRIVE_KMH")));
    }
    FT_APP0 = now_s();
    app_frame(dt);
    picture_end();
    FT_APP1 = now_s();
    frame_lock_apply();
    FT_LOCK = now_s();
    sync_movie();
    FT_MOVIE = now_s();
    pad_rumble_frame();
    FT_RUMBLE = now_s();
    if (app_exit_requested() && !A.exit_sent) { /* the main menu's EXIT: MainActivity closes the app */
      A.exit_sent = 1;
      (*env_here())->CallVoidMethod(env_here(), A.activity, app_exit_for_import() && A.restart_app ? A.restart_app : A.exit_app); /* (SAVE DATA's import: the game starts again) */
    }
    /* depth and stencil need not go out to memory */
    static PFNGLDISCARDFRAMEBUFFEREXTPROC discard_fb;
    if (!discard_fb) discard_fb = (PFNGLDISCARDFRAMEBUFFEREXTPROC)eglGetProcAddress("glDiscardFramebufferEXT");
    const GLenum discard[] = { GL_DEPTH_EXT, GL_STENCIL_EXT };
    if (discard_fb) discard_fb(GL_FRAMEBUFFER, 2, discard);
    double p0 = now_s();
    FT_P0 = p0;
#ifdef WMMT_VK
    /* (the swapchain made again for a new size or rotation) */
    int presented = vkgl_present();
    { /* test: MT3DX_FAKE_LOST=<frame>, as if the GPU was lost there */
      static int fake = -1, frames;
      if (fake < 0) fake = getenv("MT3DX_FAKE_LOST") ? atoi(getenv("MT3DX_FAKE_LOST")) : 0;
      if (vkgl_lost() || (fake > 0 && ++frames >= fake)) {
        app_gpu_lost();
        audio_pause(1);
        call_str(A.fail_exit, "The phone's graphics driver stopped working, so the game has to close.\n\nStart it again: it now keeps a fixed 3D resolution, which should prevent this.");
        return NULL;
      }
    }
    if (presented != 0 && A.window) {
      pthread_mutex_lock(&A.mx);
      A.window_changed = 1;
      pthread_mutex_unlock(&A.mx);
    }
#else
    eglSwapBuffers(A.dpy, A.surface);
#endif
    FT_P1 = now_s();
    app_frame_done((now_s() - p0) * 1000.0);
    frame_lock_wait();
  }
  return NULL;
}

/* ---- JNI ---- */

#define JFN(name) Java_com_wmmt_port_MainActivity_##name

/* The log written off the game's thread (as the desktop player's, main_sdl.c log_async_start): stderr's descriptor is a pipe, and a thread copies
 * what comes through into log.txt. Unbuffered writes to the shared storage stalled the game thread a step on each line, and a versus writes
 * hundreds in a race. A line still goes out at once (the thread writes as it reads), so a crash's last words are kept. */
static int log_fd_out = -1, log_fd_in = -1;
static void *log_pump(void *arg) {
  (void)arg;
  char b[16384];
  for (ssize_t n; (n = read(log_fd_in, b, sizeof b)) > 0;)
    for (ssize_t off = 0; off < n;) {
      ssize_t w = write(log_fd_out, b + off, (size_t)(n - off));
      if (w <= 0) break;
      off += w;
    }
  return NULL;
}
static void log_async_start(void) {
  if (getenv("MT3DX_LOG_SYNC") || log_fd_in >= 0) return;
  int fds[2];
  if (pipe(fds) != 0) return;
  log_fd_out = dup(fileno(stderr));
  if (log_fd_out < 0 || dup2(fds[1], fileno(stderr)) < 0) {
    close(fds[0]), close(fds[1]);
    if (log_fd_out >= 0) close(log_fd_out), log_fd_out = -1;
    return;
  }
  close(fds[1]);
  log_fd_in = fds[0];
  pthread_t t;
  if (pthread_create(&t, NULL, log_pump, NULL) != 0) {
    dup2(log_fd_out, fileno(stderr));
    close(log_fd_in), close(log_fd_out);
    log_fd_in = log_fd_out = -1;
    return;
  }
  pthread_detach(t);
}

JNIEXPORT void JNICALL JFN(nativeStart)(JNIEnv *env, jclass cls, jobject activity, jstring data, jstring save) {
  if (A.activity) return; /* a second onCreate (the activity remade): the game goes on */
  (*env)->GetJavaVM(env, &A.vm);
  A.activity = (*env)->NewGlobalRef(env, activity);
  A.show_movie = (*env)->GetMethodID(env, cls, "showMovie", "(Ljava/lang/String;)V");
  A.play_bgm = (*env)->GetMethodID(env, cls, "playBgm", "(Ljava/lang/String;)V");
  A.bgm_next = (*env)->GetMethodID(env, cls, "bgmNext", "(Ljava/lang/String;)V");
  A.bgm_level = (*env)->GetMethodID(env, cls, "bgmLevel", "(F)V");
  A.fail = (*env)->GetMethodID(env, cls, "fail", "(Ljava/lang/String;)V");
  A.fail_exit = (*env)->GetMethodID(env, cls, "failExit", "(Ljava/lang/String;)V");
  A.exit_app = (*env)->GetMethodID(env, cls, "exitApp", "()V");
  A.restart_app = (*env)->GetMethodID(env, cls, "restartApp", "()V");
  A.rumble = (*env)->GetMethodID(env, cls, "rumble", "(FF)V");
  A.prefer_refresh = (*env)->GetMethodID(env, cls, "preferRefresh", "(I)V");
  A.back_result = (*env)->GetMethodID(env, cls, "backResult", "(I)V");
  A.save_copy_out = (*env)->GetMethodID(env, cls, "saveCopyOut", "(Ljava/lang/String;)V");
  A.save_pick = (*env)->GetMethodID(env, cls, "savePick", "(Ljava/lang/String;)V");
  app_savedata_hooks(save_copy_out, save_pick); /* (SAVE DATA: Downloads and the system's file picker) */
  http_android_vm(A.vm, env, cls); /* (src/http.c: the online services' requests through MainActivity.httpRequest) */
  const char *d = (*env)->GetStringUTFChars(env, data, NULL), *s = (*env)->GetStringUTFChars(env, save, NULL);
  snprintf(A.data_dir, sizeof A.data_dir, "%s", d);
  snprintf(A.save_dir, sizeof A.save_dir, "%s", s);
  (*env)->ReleaseStringUTFChars(env, data, d);
  (*env)->ReleaseStringUTFChars(env, save, s);
  char log[600];
  snprintf(log, sizeof log, "%s/log.txt", A.save_dir);
  log_scrub_file(log); /* (the last run's log: no public address, room code or user name stays in it) */
  freopen(log, "w", stderr);
  setvbuf(stderr, NULL, _IONBF, 0);
  log_async_start();
  fprintf(stderr, "start (android)\n");
  savedata_apply_pending(A.save_dir); /* (an import asked for last time: before anything reads the save) */
  { /* tests: <save>/test.env, KEY=VALUE lines set as environment variables (MT3DX_AUTODRIVE, WMMT_PILOT, ... as docs/TESTING.md) */
    char tp[600], ln[200];
    snprintf(tp, sizeof tp, "%s/test.env", A.save_dir);
    FILE *f = fopen(tp, "r");
    while (f && fgets(ln, sizeof ln, f)) {
      char *e = strchr(ln, '=');
      ln[strcspn(ln, "\r\n")] = 0;
      if (e && ln[0] != '#') *e = 0, setenv(ln, e + 1, 1), fprintf(stderr, "test env %s=%s\n", ln, e + 1);
    }
    if (f) fclose(f);
  }
  pthread_mutex_init(&A.mx, NULL);
  pthread_cond_init(&A.cv, NULL);
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 8 << 20); /* the recompiled physics has deep frames */
  pthread_create(&t, &at, game, NULL);
  pthread_detach(t);
}

JNIEXPORT void JNICALL JFN(nativeSurface)(JNIEnv *env, jclass cls, jobject surface, jint w, jint h) {
  ANativeWindow *win = surface ? ANativeWindow_fromSurface(env, surface) : NULL;
  fprintf(stderr, "nativeSurface %p %dx%d\n", (void *)win, (int)w, (int)h);
  pthread_mutex_lock(&A.mx);
  if (surface && w > 0 && h > 0) A.panel_w = w, A.panel_h = h;
  if (A.window) ANativeWindow_release(A.window);
  A.window = win;
  A.window_changed = 1;
  pthread_cond_broadcast(&A.cv);
  pthread_mutex_unlock(&A.mx);
  /* the old surface must be let go of before surfaceDestroyed returns */
  if (!surface) {
    for (int i = 0; i < 200; ++i) {
      pthread_mutex_lock(&A.mx);
      int pending = A.window_changed && A.started;
      pthread_mutex_unlock(&A.mx);
      if (!pending) break;
      usleep(5000);
    }
  }
}

JNIEXPORT void JNICALL JFN(nativeTouch)(JNIEnv *env, jclass cls, jint id, jint phase, jfloat x, jfloat y) {
  pthread_mutex_lock(&A.mx);
  if (A.n_touch < TOUCH_MAX) A.touches[A.n_touch++] = (touch_ev){ id, phase, x, y };
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT void JNICALL JFN(nativePadButton)(JNIEnv *env, jclass cls, jint code, jboolean down) {
  pthread_mutex_lock(&A.mx);
  if (A.n_pad < PAD_MAX) A.pads[A.n_pad++] = (pad_ev){ -1, code, down ? 1.0f : 0.0f };
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT void JNICALL JFN(nativePadAxis)(JNIEnv *env, jclass cls, jint axis, jfloat v) {
  pthread_mutex_lock(&A.mx);
  if (A.n_pad < PAD_MAX) A.pads[A.n_pad++] = (pad_ev){ axis, 0, v };
  pthread_mutex_unlock(&A.mx);
}

/* the on-screen touch controls on or off (the race's keys and bars; the touch OPTION rows with them) */
JNIEXPORT void JNICALL JFN(nativeTouchUi)(JNIEnv *env, jclass cls, jboolean on) {
  pthread_mutex_lock(&A.mx);
  A.touch_ui = on ? 1 : 0;
  A.touch_ui_new = 1;
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT void JNICALL JFN(nativePause)(JNIEnv *env, jclass cls, jboolean p) {
  pthread_mutex_lock(&A.mx);
  A.paused = p;
  pthread_cond_broadcast(&A.cv);
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT void JNICALL JFN(nativeTilt)(JNIEnv *env, jclass cls, jfloat r) {
  pthread_mutex_lock(&A.mx);
  A.tilt = r;
  A.tilt_new = 1;
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT jboolean JNICALL JFN(nativeWantsTilt)(JNIEnv *env, jclass cls) { return A.wants_tilt ? JNI_TRUE : JNI_FALSE; }

JNIEXPORT void JNICALL JFN(nativeMovieDone)(JNIEnv *env, jclass cls) {
  pthread_mutex_lock(&A.mx);
  A.movie_done_ev = 1;
  pthread_mutex_unlock(&A.mx);
}

JNIEXPORT void JNICALL JFN(nativePressStart)(JNIEnv *env, jclass cls) {
  pthread_mutex_lock(&A.mx);
  A.press_start = 1;
  pthread_mutex_unlock(&A.mx);
}

/* the system back key (the phone's, or a pad's that sends it), for the game's thread: app_back_key (issue 101: one back press left the game) */
JNIEXPORT void JNICALL JFN(nativeBack)(JNIEnv *env, jclass cls) {
  (void)env, (void)cls;
  pthread_mutex_lock(&A.mx);
  A.back_ev++;
  pthread_mutex_unlock(&A.mx);
}

/* the file picker's file, copied into the exports folder by MainActivity: its name ("" none picked, "?" not copied) */
JNIEXPORT void JNICALL JFN(nativeSavePicked)(JNIEnv *env, jclass cls, jstring name) {
  (void)cls;
  const char *s = name ? (*env)->GetStringUTFChars(env, name, NULL) : NULL;
  app_savedata_picked(s ? s : "");
  if (s) (*env)->ReleaseStringUTFChars(env, name, s);
}

JNIEXPORT void JNICALL JFN(nativeMemoryWarning)(JNIEnv *env, jclass cls) {
  pthread_mutex_lock(&A.mx);
  A.memory_warning = 1;
  pthread_mutex_unlock(&A.mx);
}
