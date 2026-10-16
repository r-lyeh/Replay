// editor/rec.h - the REC button (the status bar's last, right of the console): screenshots and videos of the editor.
// Part of replay.c: included once, from there (after export.h).
//
// Gray while idle; a click opens its menu: what goes in (the editor around the game or the game alone, the mouse
// pointer, the overlay, the sound), the frame rate (6, 12, 24, 30, 60), then Screenshot or Video (Close: Esc).
// - Screenshot: the next frame as it's composed, written as a .png and a .jpg in captures/ (where Replay started),
//   with a camera's shutter (editor/sounds/camera.wav: r-lyeh's Spectral) and the picture on the clipboard.
// - Video: the button blinks red; frames are taken at the rate chosen (a slow frame counts for as many as it
//   took), encoded on a thread of their own: by ffmpeg when it's on the PATH (H.264, the sound muxed in as AAC),
//   else by jo_mpeg in the exe (editor/3rd/jo_mpeg.h: MPEG-1, every frame a key frame: fast, but bigger and blurrier;
//   an .mpg, the sound beside it as a .wav; the menu and the log say so). A click stops it; the file lands in
//   captures/ and its path goes to the clipboard.
// The sound is the game's mix (SDL's postmix on its device), silence where it plays none.

#include "3rd/jo_mpeg.h"                  // (the videos' encoder when there's no ffmpeg: MPEG-1, public domain)
static void rec_menu_open(Viewer *V, float x, float y, float above);   // (forward: bar.h's button, replay.c's click)
#define REC_QMAX 8                                 // frames waiting for the encoder (more: dropped, the next one longer)
static const int REC_FPS[] = { 6, 12, 24, 30, 60 };
static struct {
  bool editor, mouse, overlay, audio; int fps;     // the menu's choices
  bool on;                                         // recording a video
  int want_shot;                                   // a screenshot asked for: taken at the next frame (2: the frame after)
  bool reopen; float mx, my, mabove;               // (a choice ticked: its menu again, where it was)
  char dir[1100], stem[200], out[1200], vtmp[1200], wav[1200], last[1200];
  int w, h;                                        // a video's frame size (cropped: even)
  Uint64 t0, next_ns, period_ns;
  int pending;                                     // (frames owed: a slow frame stands for several)
  // the encoder's thread and its queue
  SDL_Thread *th; SDL_Mutex *mx_q; SDL_Condition *cv;
  unsigned char *q[REC_QMAX]; int qrep[REC_QMAX]; int qh, qn; bool quit; int dropped, frames;
  SDL_AtomicInt done;                              // (the thread finished the file: 1 ok, 2 failed)
  char why[300];
  bool use_ffmpeg; char ffmpeg[1100]; SDL_Process *proc; SDL_IOStream *pin;
  FILE *mpg; int mpg_fps, mpg_rep;                 // (jo_mpeg: its rate, 24 / 30 / 60; each frame written mpg_rep times)
  // the sound: the game's device's mix, as 16-bit PCM into a .wav
  SDL_Mutex *mx_a; SDL_IOStream *wf; Uint64 samples; int ach, arate; bool a_hooked;
} g_rec = { .editor = true, .mouse = true, .overlay = false, .audio = true, .fps = 30 };

static bool rec_active(void) { return g_rec.on; }
static const char *rec_state(void) {               // (host_call rec?: tests)
  static char t[1300];
  SDL_snprintf(t, sizeof t, "%s %s", g_rec.on ? "on" : g_rec.th ? "busy" : "idle", g_rec.last);
  return t;
}

// --- files -----------------------------------------------------------------------------------------------------
static void rec_paths(Viewer *V) {                 // captures/ where Replay started; the game's name as their stem
  SDL_snprintf(g_rec.dir, sizeof g_rec.dir, "%s%scaptures", launch_cwd[0] ? launch_cwd : ".",
               launch_cwd[0] && launch_cwd[strlen(launch_cwd) - 1] != '/' && launch_cwd[strlen(launch_cwd) - 1] != '\\' ? "/" : "");
  SDL_CreateDirectory(g_rec.dir);
  const char *b = V->path && V->path[0] ? V->path : "replay";
  for (const char *c = b; *c; c++) if ((*c == '/' || *c == '\\') && c[1]) b = c + 1;
  SDL_strlcpy(g_rec.stem, b, sizeof g_rec.stem);
  size_t n = strlen(g_rec.stem);
  while (n && (g_rec.stem[n - 1] == '/' || g_rec.stem[n - 1] == '\\')) g_rec.stem[--n] = 0;
  char *dot = SDL_strrchr(g_rec.stem, '.');
  if (dot) *dot = 0;
  if (!g_rec.stem[0]) SDL_strlcpy(g_rec.stem, "replay", sizeof g_rec.stem);
}
static void rec_free_name(const char *ext, char *out, size_t n) {   // captures/<stem>_001.<ext>: the first free
  for (int k = 1; k < 100000; k++) {
    SDL_snprintf(out, n, "%s/%s_%03d.%s", g_rec.dir, g_rec.stem, k, ext);
    char other[1200];                              // (a screenshot's .png and .jpg share a number: either taken)
    SDL_snprintf(other, sizeof other, "%s/%s_%03d.%s", g_rec.dir, g_rec.stem, k, !strcmp(ext, "png") ? "jpg" : "png");
    if (!SDL_GetPathInfo(out, NULL) && (strcmp(ext, "png") || !SDL_GetPathInfo(other, NULL))) return;
  }
}
static bool rec_write(const char *path, const void *data, size_t n) {
  SDL_IOStream *f = SDL_IOFromFile(path, "wb");
  if (!f) return false;
  bool ok = SDL_WriteIO(f, data, n) == n;
  SDL_CloseIO(f);
  return ok;
}

// --- the shutter's sound: its own stream on the default device (the game's may be paused) --------------------------
static void rec_shutter(void) {
  static SDL_AudioStream *s;
  static Uint8 *pcm; static Uint32 bytes; static SDL_AudioSpec spec; static bool tried;
  if (!tried) {
    tried = true;
    char p[1200];
    const char *roots[2] = { launch_cwd, launch_exe };
    for (int i = 0; i < 2 && !pcm; i++) {
      if (!roots[i][0]) continue;
      SDL_strlcpy(p, roots[i], sizeof p);
      if (i == 1) { char *sl = SDL_strrchr(p, '/'), *bs = SDL_strrchr(p, '\\'); char *e = sl > bs ? sl : bs; if (e) e[1] = 0; }
      size_t n = strlen(p);
      SDL_snprintf(p + n, sizeof p - n, "%seditor/sounds/camera.wav", n && p[n - 1] != '/' && p[n - 1] != '\\' ? "/" : "");
      if (!SDL_LoadWAV(p, &spec, &pcm, &bytes)) pcm = NULL;
    }
  }
  if (!pcm) return;
  if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
  if (!s) s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if (!s) return;
  SDL_ClearAudioStream(s);
  SDL_PutAudioStreamData(s, pcm, (int)bytes);
  SDL_ResumeAudioStreamDevice(s);
}

// --- the clipboard: a picture (png, bmp) or a path ------------------------------------------------------------------
static struct { void *png; size_t npng; void *bmp; size_t nbmp; } g_clip;
static const void *SDLCALL rec_clip_data(void *ud, const char *mime, size_t *size) {
  (void)ud;
  if (mime && !strcmp(mime, "image/png")) { *size = g_clip.npng; return g_clip.png; }
  if (mime && !strcmp(mime, "image/bmp")) { *size = g_clip.nbmp; return g_clip.bmp; }
  *size = 0;
  return NULL;
}
static void rec_clip_picture(const unsigned char *rgba, int w, int h, const void *png, size_t npng) {
  SDL_free(g_clip.png); SDL_free(g_clip.bmp);
  memset(&g_clip, 0, sizeof g_clip);
  g_clip.png = SDL_malloc(npng);
  if (g_clip.png) { memcpy(g_clip.png, png, npng); g_clip.npng = npng; }
  SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, (void *)rgba, w * 4);
  SDL_IOStream *m = SDL_IOFromDynamicMem();
  if (s && m && SDL_SaveBMP_IO(s, m, false)) {     // (a BMP too: what Windows' clipboard takes as a picture)
    Sint64 n = SDL_TellIO(m);
    void *mem = SDL_GetPointerProperty(SDL_GetIOProperties(m), SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, NULL);
    if (mem && n > 0 && (g_clip.bmp = SDL_malloc((size_t)n))) { memcpy(g_clip.bmp, mem, (size_t)n); g_clip.nbmp = (size_t)n; }
  }
  if (m) SDL_CloseIO(m);
  if (s) SDL_DestroySurface(s);
  const char *mimes[2] = { "image/png", "image/bmp" };
  SDL_SetClipboardData(rec_clip_data, NULL, NULL, mimes, g_clip.nbmp ? 2 : 1);
}

// --- the pointer, drawn into a picture (the system's own isn't in what the renderer draws) ---------------------------
static void rec_draw_pointer(unsigned char *px, int w, int h, int pitch, int x0, int y0, float k) {
  static const char *ARROW[] = {                   // (a classic arrow: X outline, . fill)
    "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X", "X.......X", "X........X", "X.....XXXXX",
    "X..X..X", "X.X X..X", "XX  X..X", "X    X..X", "     X..X", "      XX" };
  int s = k >= 1.5f ? 2 : 1;
  for (int r = 0; r < (int)SDL_arraysize(ARROW); r++)
    for (int c = 0; ARROW[r][c]; c++) {
      char ch = ARROW[r][c];
      if (ch == ' ') continue;
      unsigned char v = ch == 'X' ? 0 : 255;
      for (int dy = 0; dy < s; dy++) for (int dx = 0; dx < s; dx++) {
        int x = x0 + c * s + dx, y = y0 + r * s + dy;
        if (x < 0 || y < 0 || x >= w || y >= h) continue;
        unsigned char *p = px + (size_t)y * pitch + (size_t)x * 4;
        p[0] = p[1] = p[2] = v; p[3] = 255;
      }
    }
}

// --- the encoder's thread -----------------------------------------------------------------------------------------
static bool rec_write_all(SDL_IOStream *io, const Uint8 *p, size_t n) {   // (a pipe takes what it can: the rest again)
  while (n > 0) {
    size_t k = SDL_WriteIO(io, p, n);
    if (k == 0) {
      if (SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) return false;
      SDL_Delay(1);
      continue;
    }
    p += k; n -= k;
  }
  return true;
}
static int SDLCALL rec_thread(void *ud) {
  (void)ud;
  size_t fb = (size_t)g_rec.w * g_rec.h * 4;
  bool ok = true;
  for (;;) {
    SDL_LockMutex(g_rec.mx_q);
    while (!g_rec.qn && !g_rec.quit) SDL_WaitCondition(g_rec.cv, g_rec.mx_q);
    if (!g_rec.qn && g_rec.quit) { SDL_UnlockMutex(g_rec.mx_q); break; }
    unsigned char *f = g_rec.q[g_rec.qh];
    int rep = g_rec.qrep[g_rec.qh];
    g_rec.qh = (g_rec.qh + 1) % REC_QMAX; g_rec.qn--;
    SDL_UnlockMutex(g_rec.mx_q);
    for (int r = 0; r < rep && ok; r++) {
      if (g_rec.use_ffmpeg) ok = g_rec.pin && rec_write_all(g_rec.pin, f, fb);
      else { for (int k = 0; k < g_rec.mpg_rep; k++) jo_write_mpeg(g_rec.mpg, f, g_rec.w, g_rec.h, g_rec.mpg_fps); ok = !ferror(g_rec.mpg); }
      if (ok) g_rec.frames++;
    }
    SDL_free(f);
  }
  int result = ok ? 1 : 2;
  if (g_rec.use_ffmpeg) {                          // (its input closed: it finishes the file; then the sound muxed in)
    if (g_rec.pin) SDL_CloseIO(g_rec.pin);
    g_rec.pin = NULL;
    int code = -1;
    SDL_WaitProcess(g_rec.proc, true, &code);
    SDL_DestroyProcess(g_rec.proc);
    g_rec.proc = NULL;
    if (code != 0) { result = 2; SDL_snprintf(g_rec.why, sizeof g_rec.why, "ffmpeg failed (exit %d)", code); }
    else if (g_rec.wav[0]) {
      const char *args[] = { g_rec.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", g_rec.vtmp, "-i", g_rec.wav,
                             "-c:v", "copy", "-c:a", "aac", "-b:a", "160k", "-shortest", "-movflags", "+faststart", g_rec.out, NULL };
      SDL_PropertiesID pr = SDL_CreateProperties();
      SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
      SDL_SetNumberProperty(pr, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
      SDL_SetNumberProperty(pr, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
      SDL_Process *p = SDL_CreateProcessWithProperties(pr);
      SDL_DestroyProperties(pr);
      int c2 = -1;
      if (p) { SDL_WaitProcess(p, true, &c2); SDL_DestroyProcess(p); }
      if (c2 == 0) { SDL_RemovePath(g_rec.vtmp); SDL_RemovePath(g_rec.wav); g_rec.wav[0] = 0; }
      else {                                       // (the mux failed: the video alone, the sound beside it)
        SDL_RenamePath(g_rec.vtmp, g_rec.out);
        SDL_snprintf(g_rec.why, sizeof g_rec.why, "the sound couldn't be muxed in: it's beside it, %s", g_rec.wav);
      }
    }
  } else {
    if (fclose(g_rec.mpg) != 0) result = 2;
    g_rec.mpg = NULL;
  }
  SDL_SetAtomicInt(&g_rec.done, result);
  return 0;
}

// --- the sound: the game's device's mix (the audio thread) ---------------------------------------------------------
static void SDLCALL rec_postmix(void *ud, const SDL_AudioSpec *spec, float *buf, int buflen) {
  (void)ud;
  SDL_LockMutex(g_rec.mx_a);
  if (g_rec.wf && spec->channels > 0) {
    int n = buflen / (int)sizeof(float);
    Sint16 tmp[4096];
    for (int i = 0; i < n;) {                      // (to 16 bits, as many channels as we write: 2)
      int m = 0;
      for (; i < n && m + 2 <= (int)SDL_arraysize(tmp); i += spec->channels) {
        float l = buf[i], r = spec->channels > 1 ? buf[i + 1] : l;
        l = l > 1 ? 1 : l < -1 ? -1 : l; r = r > 1 ? 1 : r < -1 ? -1 : r;
        tmp[m++] = (Sint16)(l * 32767); tmp[m++] = (Sint16)(r * 32767);
      }
      SDL_WriteIO(g_rec.wf, tmp, (size_t)m * 2);
      g_rec.samples += (Uint64)m / 2;
    }
  }
  SDL_UnlockMutex(g_rec.mx_a);
}
static void rec_wav_header(SDL_IOStream *f, Uint32 frames, int rate) {
  Uint32 data = frames * 4;
  Uint8 h[44] = { 'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0, 0,0,0,0, 0,0,0,0, 4,0, 16,0,
                  'd','a','t','a', 0,0,0,0 };
  Uint32 riff = 36 + data, br = (Uint32)rate * 4;
  memcpy(h + 4, &riff, 4); memcpy(h + 24, &rate, 4); memcpy(h + 28, &br, 4); memcpy(h + 40, &data, 4);   // (little endian hosts)
  SDL_SeekIO(f, 0, SDL_IO_SEEK_SET);
  SDL_WriteIO(f, h, 44);
}
static void rec_audio_start(void) {
  g_rec.wav[0] = 0;
  if (!g_rec.audio || !snd_open()) return;         // (no device: no sound)
  SDL_AudioSpec sp; int frames = 0;
  if (!SDL_GetAudioDeviceFormat(snd_dev, &sp, &frames)) return;
  SDL_snprintf(g_rec.wav, sizeof g_rec.wav, "%s/%s.rec.wav", g_rec.dir, g_rec.stem);
  if (!g_rec.mx_a) g_rec.mx_a = SDL_CreateMutex();
  SDL_LockMutex(g_rec.mx_a);
  g_rec.wf = SDL_IOFromFile(g_rec.wav, "w+b");
  g_rec.samples = 0; g_rec.arate = sp.freq; g_rec.ach = 2;
  if (g_rec.wf) rec_wav_header(g_rec.wf, 0, sp.freq);
  SDL_UnlockMutex(g_rec.mx_a);
  if (!g_rec.wf) { g_rec.wav[0] = 0; return; }
  g_rec.a_hooked = SDL_SetAudioPostmixCallback(snd_dev, rec_postmix, NULL);
}
static void rec_audio_pad(void) {                  // (the device paused or silent: silence, so the sound keeps the pace)
  if (!g_rec.wf) return;
  Uint64 want = (SDL_GetTicksNS() - g_rec.t0) * (Uint64)g_rec.arate / 1000000000ull;
  SDL_LockMutex(g_rec.mx_a);
  if (g_rec.samples + (Uint64)g_rec.arate / 5 < want) {   // (behind by more than 0.2 s: the device isn't running)
    static const Sint16 zero[1024] = { 0 };
    Uint64 miss = want - g_rec.samples;
    while (miss > 0) {
      Uint64 k = miss > 512 ? 512 : miss;
      SDL_WriteIO(g_rec.wf, zero, (size_t)k * 4);
      miss -= k; g_rec.samples += k;
    }
  }
  SDL_UnlockMutex(g_rec.mx_a);
}
static void rec_audio_stop(void) {
  if (g_rec.a_hooked) SDL_SetAudioPostmixCallback(snd_dev, NULL, NULL);
  g_rec.a_hooked = false;
  if (!g_rec.wf) return;
  rec_audio_pad();
  SDL_LockMutex(g_rec.mx_a);
  rec_wav_header(g_rec.wf, (Uint32)g_rec.samples, g_rec.arate);
  SDL_CloseIO(g_rec.wf);
  g_rec.wf = NULL;
  SDL_UnlockMutex(g_rec.mx_a);
}

// --- an .mpg's file (jo_mpeg writes to a FILE: a UTF-8 path opened as Windows wants it) ------------------------------
static FILE *rec_fopen(const char *path) {
#ifdef _WIN32
  wchar_t *w = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
  FILE *f = w ? _wfopen(w, L"wb") : NULL;
  SDL_free(w);
  return f;
#else
  return fopen(path, "wb");
#endif
}

// --- ffmpeg on the PATH --------------------------------------------------------------------------------------------
// ffmpeg: beside replay's exe first, then where Replay started, then on the PATH (its entries may be quoted)
static bool rec_is_file(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE; }
static bool rec_find_ffmpeg(char *out, size_t n) {
#ifdef _WIN32
  const char sep = ';', *exe = "ffmpeg.exe";
#else
  const char sep = ':', *exe = "ffmpeg";
#endif
  char p[1200];
  const char *dirs[2] = { launch_exe, launch_cwd };
  for (int i = 0; i < 2; i++) {                    // (the exe's folder; the folder we started in)
    if (!dirs[i][0]) continue;
    SDL_strlcpy(p, dirs[i], sizeof p);
    if (i == 0) { char *sl = SDL_strrchr(p, '/'), *bs = SDL_strrchr(p, '\\'); char *e = sl > bs ? sl : bs; if (e) e[1] = 0; else p[0] = 0; }
    size_t l = strlen(p);
    SDL_snprintf(p + l, sizeof p - l, "%s%s", l && p[l - 1] != '/' && p[l - 1] != '\\' ? "/" : "", exe);
    if (p[0] && rec_is_file(p)) { SDL_strlcpy(out, p, n); return true; }
  }
  const char *path = SDL_getenv("PATH");
  while (path && *path) {
    const char *e = strchr(path, sep);
    size_t len = e ? (size_t)(e - path) : strlen(path);
    const char *d = path;
    if (len >= 2 && d[0] == '"' && d[len - 1] == '"') { d++; len -= 2; }   // ("C:\Program Files\ffmpeg\bin")
    while (len > 0 && (d[len - 1] == '/' || d[len - 1] == '\\')) len--;
    if (len > 0 && len < 1000) {
      SDL_snprintf(p, sizeof p, "%.*s/%s", (int)len, d, exe);
      if (rec_is_file(p)) { SDL_strlcpy(out, p, n); return true; }
    }
    if (!e) break;
    path = e + 1;
  }
  return false;
}

// --- start, stop ---------------------------------------------------------------------------------------------------
static void rec_stop(Viewer *V) {
  if (!g_rec.on) return;
  g_rec.on = false;
  rec_audio_stop();
  SDL_LockMutex(g_rec.mx_q);
  g_rec.quit = true;
  SDL_SignalCondition(g_rec.cv);
  SDL_UnlockMutex(g_rec.mx_q);
  ov_log(OV_INFO, "REC: finishing %s...", g_rec.out);
  (void)V;
}
static bool rec_start(Viewer *V, int w, int h) {
  rec_paths(V);
  g_rec.use_ffmpeg = rec_find_ffmpeg(g_rec.ffmpeg, sizeof g_rec.ffmpeg) && !SDL_getenv("REPLAY_REC_NO_FFMPEG");
  g_rec.w = w / 2 * 2; g_rec.h = h / 2 * 2;        // (yuv420p: even)
  if (g_rec.w < 16 || g_rec.h < 16) { ov_log(OV_ERROR, "REC: the picture is too small to record"); return false; }
  rec_free_name(g_rec.use_ffmpeg ? "mp4" : "mpg", g_rec.out, sizeof g_rec.out);
  g_rec.why[0] = 0; g_rec.frames = g_rec.dropped = 0; g_rec.qh = g_rec.qn = 0; g_rec.quit = false;
  SDL_SetAtomicInt(&g_rec.done, 0);
  g_rec.t0 = SDL_GetTicksNS();
  g_rec.period_ns = 1000000000ull / (Uint64)g_rec.fps;
  g_rec.next_ns = g_rec.t0;
  rec_audio_start();
  if (g_rec.use_ffmpeg) {
    SDL_snprintf(g_rec.vtmp, sizeof g_rec.vtmp, "%s/%s.rec.mp4", g_rec.dir, g_rec.stem);
    char size[32], rate[16];
    SDL_snprintf(size, sizeof size, "%dx%d", g_rec.w, g_rec.h);
    SDL_snprintf(rate, sizeof rate, "%d", g_rec.fps);
    const char *args[] = { g_rec.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba",
                           "-s", size, "-framerate", rate, "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "18",
                           "-pix_fmt", "yuv420p", "-movflags", "+faststart", g_rec.wav[0] ? g_rec.vtmp : g_rec.out, NULL };
    SDL_PropertiesID pr = SDL_CreateProperties();
    SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetNumberProperty(pr, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(pr, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(pr, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_getenv("REPLAY_REC_DEBUG") ? SDL_PROCESS_STDIO_INHERITED : SDL_PROCESS_STDIO_NULL);
    g_rec.proc = SDL_CreateProcessWithProperties(pr);
    SDL_DestroyProperties(pr);
    g_rec.pin = g_rec.proc ? SDL_GetProcessInput(g_rec.proc) : NULL;
    if (!g_rec.pin) {                              // (ffmpeg didn't start: the one in the exe)
      if (g_rec.proc) { SDL_KillProcess(g_rec.proc, true); SDL_DestroyProcess(g_rec.proc); g_rec.proc = NULL; }
      g_rec.use_ffmpeg = false;
      rec_free_name("mpg", g_rec.out, sizeof g_rec.out);
    }
  }
  if (!g_rec.use_ffmpeg) {
    ov_log(OV_WARN, "REC: no ffmpeg found (beside replay's exe, where it started, or on the PATH): recording an .mpg with the"
           " built-in encoder (MPEG-1: bigger files, softer picture), the sound beside it as a .wav. Put ffmpeg%s beside"
           " replay%s for an .mp4 (H.264) with the sound in it", 
#ifdef _WIN32
           ".exe", ".exe"
#else
           "", ""
#endif
           );
    g_rec.mpg_fps = g_rec.fps >= 60 ? 60 : g_rec.fps >= 30 ? 30 : 24;   // (MPEG-1's rates: 6 and 12 written as 24, repeated)
    g_rec.mpg_rep = g_rec.fps < 24 ? 24 / g_rec.fps : 1;
    g_rec.mpg = rec_fopen(g_rec.out);
    if (!g_rec.mpg) { rec_audio_stop(); ov_log(OV_ERROR, "REC: can't write %s", g_rec.out); return false; }
  }
  if (!g_rec.mx_q) { g_rec.mx_q = SDL_CreateMutex(); g_rec.cv = SDL_CreateCondition(); }
  g_rec.th = SDL_CreateThread(rec_thread, "rec", NULL);
  g_rec.on = true;
  g_rec.pending = 0;
  ov_log(OV_INFO, "REC: recording %s (%dx%d, %d fps, %s%s): click REC to stop", g_rec.out, g_rec.w, g_rec.h, g_rec.fps,
         g_rec.use_ffmpeg ? "ffmpeg, H.264" : "built in, MPEG-1", g_rec.wav[0] ? ", sound" : "");
  return true;
}
// (each frame) the thread done: the file's path on the clipboard, said
static void rec_poll(void) {
  int d = SDL_GetAtomicInt(&g_rec.done);
  if (!d) return;
  SDL_SetAtomicInt(&g_rec.done, 0);
  SDL_WaitThread(g_rec.th, NULL);
  g_rec.th = NULL;
  if (d == 1 || (g_rec.out[0] && SDL_GetPathInfo(g_rec.out, NULL))) {
    SDL_SetClipboardText(g_rec.out);
    SDL_strlcpy(g_rec.last, g_rec.out, sizeof g_rec.last);
    ov_log(OV_INFO, "REC: saved %s (%d frames%s%s%s; its path is on the clipboard)", g_rec.out, g_rec.frames,
           g_rec.dropped ? ", some slow ones held longer" : "", g_rec.why[0] ? "; " : "", g_rec.why);
    if (!g_rec.use_ffmpeg && g_rec.wav[0]) {        // (no ffmpeg: the sound beside it, named as it)
      char w2[1200];
      SDL_snprintf(w2, sizeof w2, "%.*s.wav", (int)(strlen(g_rec.out) - 4), g_rec.out);
      SDL_RenamePath(g_rec.wav, w2);
      ov_log(OV_INFO, "REC: its sound: %s", w2);
    }
  } else ov_log(OV_ERROR, "REC: the video failed%s%s", g_rec.why[0] ? ": " : "", g_rec.why);
}

// --- frames: taken from what's drawn (the window, or the game's layer) -----------------------------------------------
// the picture now: the render target's rect (in pixels), copied as RGBA, the pointer drawn in (its position: mx, my
// in the target's pixels) -> SDL_malloc'd, *w, *h
static unsigned char *rec_grab(SDL_Renderer *ren, SDL_Rect *r, float pmx, float pmy, float k, int *w, int *h) {
  SDL_Surface *s = SDL_RenderReadPixels(ren, r && r->w > 0 ? r : NULL);
  if (!s) return NULL;
  SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(s);
  if (!c) return NULL;
  *w = c->w; *h = c->h;
  unsigned char *px = (unsigned char *)SDL_malloc((size_t)c->w * c->h * 4);
  if (px) {
    for (int y = 0; y < c->h; y++) {
      memcpy(px + (size_t)y * c->w * 4, (Uint8 *)c->pixels + (size_t)y * c->pitch, (size_t)c->w * 4);
      for (int x = 0; x < c->w; x++) px[((size_t)y * c->w + x) * 4 + 3] = 255;   // (opaque: what was seen)
    }
    if (g_rec.mouse && pmx >= 0 && pmy >= 0) rec_draw_pointer(px, c->w, c->h, c->w * 4, (int)pmx, (int)pmy, k);
  }
  SDL_DestroySurface(c);
  return px;
}
static void rec_shot_save(unsigned char *px, int w, int h) {
  char png[1200], jpg[1200];
  rec_free_name("png", png, sizeof png);
  SDL_snprintf(jpg, sizeof jpg, "%.*s.jpg", (int)(strlen(png) - 4), png);
  size_t np = 0, nj = 0;
  unsigned char *P = editor_img_encode("png", w, h, px, 0, &np), *J = editor_img_encode("jpg", w, h, px, 92, &nj);
  bool ok = P && J && rec_write(png, P, np) && rec_write(jpg, J, nj);
  if (ok) {
    rec_shutter();
    rec_clip_picture(px, w, h, P, np);
    ov_log(OV_INFO, "REC: screenshot %s (and .jpg; the picture is on the clipboard)", png);
    SDL_strlcpy(g_rec.last, png, sizeof g_rec.last);
  } else ov_log(OV_ERROR, "REC: can't write %s", png);
  free(P); free(J);
}
static void rec_push(unsigned char *px, int w, int h, int rep) {   // a frame to the encoder (cropped / padded to its size)
  size_t fb = (size_t)g_rec.w * g_rec.h * 4;
  unsigned char *f = (w == g_rec.w && h == g_rec.h) ? px : (unsigned char *)SDL_calloc(1, fb);
  if (!f) { SDL_free(px); return; }
  if (f != px) {                                   // (the window resized meanwhile: its top-left, the rest black)
    int cw = SDL_min(w, g_rec.w), ch = SDL_min(h, g_rec.h);
    for (int y = 0; y < ch; y++) memcpy(f + (size_t)y * g_rec.w * 4, px + (size_t)y * w * 4, (size_t)cw * 4);
    for (size_t i = 3; i < fb; i += 4) f[i] = 255;
    SDL_free(px);
  }
  SDL_LockMutex(g_rec.mx_q);
  if (g_rec.qn >= REC_QMAX) {                      // (the encoder behind: this one dropped, the last queued held longer)
    g_rec.qrep[(g_rec.qh + g_rec.qn - 1) % REC_QMAX] += rep;
    g_rec.dropped++;
    SDL_UnlockMutex(g_rec.mx_q);
    SDL_free(f);
    return;
  }
  int at = (g_rec.qh + g_rec.qn) % REC_QMAX;
  g_rec.q[at] = f; g_rec.qrep[at] = rep; g_rec.qn++;
  SDL_SignalCondition(g_rec.cv);
  SDL_UnlockMutex(g_rec.mx_q);
}
// called twice a frame: where = 0 with the game's layer the target (the game alone), 1 with the window the target,
// everything drawn (the editor; the game with its overlay). gv: the game's rect in the window; mx, my: the mouse
static void rec_frame(Viewer *V, int where, SDL_FRect gv, float mx, float my, bool editor_shown, float retina) {
  if (!g_rec.on && !g_rec.want_shot) return;
  if (g_rec.want_shot > 1) { if (where == 1) g_rec.want_shot--; return; }   // (the menu closed: the frame after it)
  bool from_layer = !g_rec.editor && !(g_rec.overlay && !editor_shown);
  if ((where == 0) != from_layer) return;
  bool frame_due = g_rec.on && SDL_GetTicksNS() >= g_rec.next_ns;
  if (!g_rec.want_shot && !frame_due) return;
  SDL_Rect r = { 0, 0, 0, 0 };
  float pmx = -1, pmy = -1;
  if (where == 1) {
    if (!g_rec.editor) r = (SDL_Rect){ (int)(gv.x * retina), (int)(gv.y * retina), (int)(gv.w * retina), (int)(gv.h * retina) };
    pmx = mx * retina - r.x; pmy = my * retina - r.y;
  } else {                                         // (the layer: the game's own pixels; the mouse mapped onto it)
    int lw = 0, lh = 0;
    SDL_GetCurrentRenderOutputSize(V->ren, &lw, &lh);
    SDL_Texture *t = SDL_GetRenderTarget(V->ren);
    if (t) { float tw, th; SDL_GetTextureSize(t, &tw, &th); lw = (int)tw; lh = (int)th; }
    if (gv.w > 0 && gv.h > 0) { pmx = (mx - gv.x) / gv.w * lw; pmy = (my - gv.y) / gv.h * lh; }
  }
  int w = 0, h = 0;
  unsigned char *px = rec_grab(V->ren, &r, pmx, pmy, retina, &w, &h);
  if (!px) return;
  if (g_rec.want_shot) {
    g_rec.want_shot = 0;
    rec_shot_save(px, w, h);
    if (!frame_due) { SDL_free(px); return; }
  }
  if (frame_due) {
    Uint64 now = SDL_GetTicksNS();
    int rep = 1;
    while (g_rec.next_ns + g_rec.period_ns <= now && rep < g_rec.fps) { g_rec.next_ns += g_rec.period_ns; rep++; }   // (a slow frame: held)
    g_rec.next_ns += g_rec.period_ns;
    if (g_rec.next_ns < now) g_rec.next_ns = now;
    if (!g_rec.th) { SDL_free(px); return; }
    rec_audio_pad();
    rec_push(px, w, h, rep);
  } else SDL_free(px);
}
static bool rec_hide_overlay(void) { return (g_rec.on || g_rec.want_shot) && !g_rec.overlay; }

// --- the menu ------------------------------------------------------------------------------------------------------
static void rec_menu_open(Viewer *V, float x, float y, float above) {
  (void)V;
  g_rec.mx = x; g_rec.my = y; g_rec.mabove = above;
  mt_begin();
  mt_add(0, 'i', "Record editor", "else the game alone", g_rec.editor ? "c" : "");
  mt_add(0, 'i', "Record mouse", "", g_rec.mouse ? "c" : "");
  mt_add(0, 'i', "Record overlay", "fps, stats", g_rec.overlay ? "c" : "");
  mt_add(0, 'i', "Record audio", "", g_rec.audio ? "c" : "");
  char v[16];
  SDL_snprintf(v, sizeof v, "%d", g_rec.fps);
  mt_add(0, 'i', "FPS", v, "");
  for (int i = 0; i < (int)SDL_arraysize(REC_FPS); i++) {
    char t[16];
    SDL_snprintf(t, sizeof t, "%d fps", REC_FPS[i]);
    mt_add(1, 'i', t, "", g_rec.fps == REC_FPS[i] ? "c" : "");
  }
  mt_sep(0);
  mt_add(0, 'i', "Screenshot", ".png + .jpg", "");
  char ff[1100];
  bool has_ff = rec_find_ffmpeg(ff, sizeof ff) && !SDL_getenv("REPLAY_REC_NO_FFMPEG");
  mt_add(0, 'i', "Video", has_ff ? ".mp4 (ffmpeg)" : ".mpg (no ffmpeg)", "");
  mt_add(0, 'i', "Close", "Esc", "");
  if (!has_ff) {                                   // (said where it's chosen: the built-in encoder is the slow one)
    mt_sep(0);
#ifdef _WIN32
    mt_add(0, 'i', "No ffmpeg.exe: videos are MPEG-1 (big, soft), sound apart", "", "d");
    mt_add(0, 'i', "Put ffmpeg.exe beside replay.exe for .mp4 with sound", "", "d");
#else
    mt_add(0, 'i', "No ffmpeg: videos are MPEG-1 (big, soft), sound apart", "", "d");
    mt_add(0, 'i', "Put ffmpeg beside replay for .mp4 with sound", "", "d");
#endif
  }
  editor_menu("rec", x, y, above, g_mt, false);
}
static void rec_menu_pick(Viewer *V, const char *path) {
  int a = path_at(path, 0), b = path_at(path, 1);
  bool again = true;
  switch (a) {
  case 1: g_rec.editor = !g_rec.editor; break;
  case 2: g_rec.mouse = !g_rec.mouse; break;
  case 3: g_rec.overlay = !g_rec.overlay; break;
  case 4: g_rec.audio = !g_rec.audio; break;
  case 5: if (b >= 1 && b <= (int)SDL_arraysize(REC_FPS)) g_rec.fps = REC_FPS[b - 1]; break;
  case 6: rec_paths(V); g_rec.want_shot = 2; again = false; break;   // (the frame after the menu's gone)
  case 7: g_rec.want_shot = 0; g_rec.reopen = false; again = false; g_rec.on = false; g_rec.pending = 1; break;   // (started next frame: rec_tick)
  default: again = false; break;
  }
  g_rec.reopen = again;
}
// (each frame) its menu again after a choice; a video asked for: started, at the size it'll grab
static void rec_tick(Viewer *V, int w, int h, SDL_FRect gv, float retina, bool editor_shown, SDL_Texture *layer) {
  rec_poll();
  if (g_rec.reopen) { g_rec.reopen = false; rec_menu_open(V, g_rec.mx, g_rec.my, g_rec.mabove); }
  if (g_rec.pending && !g_rec.on) {
    g_rec.pending = 0;
    if (g_rec.th) { ov_log(OV_WARN, "REC: the last video is still being written: try again in a moment"); return; }
    int fw, fh;
    bool from_layer = !g_rec.editor && !(g_rec.overlay && !editor_shown);
    if (g_rec.editor) { fw = (int)(w * retina); fh = (int)(h * retina); }
    else if (!from_layer) { fw = (int)(gv.w * retina); fh = (int)(gv.h * retina); }
    else { float tw = 0, th = 0; if (layer) SDL_GetTextureSize(layer, &tw, &th); fw = (int)tw; fh = (int)th; }
    rec_start(V, fw, fh);
  }
}
