// editor/jobs.h - work off the main thread: a few worker threads and a queue of jobs (2026-12).
// Part of replay.c: included once, in order, from there (one compilation unit).
//
// A job is two calls: `run` on a worker (the slow part: it touches only what the job owns, never the Lua state, the
// GPU or the editor's caches), then `done` back on the main thread, from jobs_poll() once a frame (where it may
// install its result: a texture made, a cache filled). `cancelled` is set when nobody wants the result any more:
// a long `run` can look at it and stop early; `done` still comes (to free what the job owns), told it was.
//   Job *j = jobs_add(run, done, ctx, "impostor tree:2");   // (the name: for the profiler, the status line)
//   ...   jobs_cancel(j);                                       // (optional: its owner went first)
// Order: jobs start in the order they were added (a FIFO), on as many workers as the machine has cores less one
// (2 at least, 8 at most); results arrive in the order they finish. REPLAY_JOBS=0 runs each job at once, inside
// jobs_add (no threads: as before, a test's same frames). jobs_wait() finishes every job (a test's, before it
// reads a picture; and quitting). host_jobs() -> how many are queued or running (Lua: tests, a game's status).
#pragma once

typedef struct Job_ Job;
typedef void (*JobRun)(Job *j, void *ctx);          // (on a worker)
typedef void (*JobDone)(Job *j, void *ctx, bool cancelled);   // (on the main thread)
struct Job_ {
  JobRun run; JobDone done; void *ctx;
  char name[64];
  SDL_AtomicInt cancelled;                         // (1: its result isn't wanted)
  Job *next;                                       // (in the queue, then in the finished list)
};

static struct {
  SDL_Mutex *mu; SDL_Condition *cv;
  SDL_Thread *th[8]; int nth;
  Job *head, *tail;                                // (waiting)
  Job *fin;                                        // (run: their `done` waits for jobs_poll)
  int running, pending;                            // (running: on a worker now; pending: added, not yet done: main thread's count)
  bool quit, inline_only, inited, hold;           // (hold: no job starts: a test's, to see what's drawn meanwhile)
} J;

static void jobs_init(void);
static bool jobs_async(void) { jobs_init(); return !J.inline_only; }   // (false: REPLAY_JOBS=0, headless, a --lua script: done at once)
static void jobs_set_inline(bool on) { jobs_init(); if (on) J.inline_only = true; }   // (no frame loop polls: before any job)
static bool jobs_cancelled(const Job *j) { return SDL_GetAtomicInt((SDL_AtomicInt *)&j->cancelled) != 0; }
static void jobs_cancel(Job *j) { if (j) SDL_SetAtomicInt(&j->cancelled, 1); }

static int SDLCALL jobs_worker(void *unused) {
  (void)unused;
  SDL_LockMutex(J.mu);
  for (;;) {
    while ((!J.head || J.hold) && !J.quit) SDL_WaitCondition(J.cv, J.mu);
    if (J.quit && (!J.head || J.hold)) break;
    Job *j = J.head;
    J.head = j->next;
    if (!J.head) J.tail = NULL;
    J.running++;
    SDL_UnlockMutex(J.mu);
    if (!jobs_cancelled(j)) j->run(j, j->ctx);
    SDL_LockMutex(J.mu);
    J.running--;
    j->next = J.fin; J.fin = j;
    SDL_BroadcastCondition(J.cv);                  // (jobs_wait listens too)
  }
  SDL_UnlockMutex(J.mu);
  return 0;
}

static void jobs_init(void) {
  if (J.inited) return;
  J.inited = true;
  const char *e = SDL_getenv("REPLAY_JOBS");
  J.inline_only = e && e[0] == '0';
  if (J.inline_only) return;
  J.mu = SDL_CreateMutex(); J.cv = SDL_CreateCondition();
  e = SDL_getenv("REPLAY_JOBS_HOLD");              // (tests: held from the start, till host_jobs("release"))
  J.hold = e && e[0] == '1';
  if (!J.mu || !J.cv) { J.inline_only = true; return; }
  int n = SDL_GetNumLogicalCPUCores() - 1;
  n = n < 2 ? 2 : n > 8 ? 8 : n;
  for (int i = 0; i < n; i++) {
    char nm[16]; SDL_snprintf(nm, sizeof nm, "job%d", i);
    J.th[J.nth] = SDL_CreateThread(jobs_worker, nm, NULL);
    if (J.th[J.nth]) J.nth++;
  }
  if (!J.nth) J.inline_only = true;
}

static Job *jobs_add(JobRun run, JobDone done, void *ctx, const char *name) {
  jobs_init();
  Job *j = (Job *)SDL_calloc(1, sizeof(Job));
  if (!j) return NULL;
  j->run = run; j->done = done; j->ctx = ctx;
  SDL_strlcpy(j->name, name ? name : "job", sizeof j->name);
  if (J.inline_only) {                             // (REPLAY_JOBS=0, or no threads: now)
    run(j, ctx);
    done(j, ctx, false);
    SDL_free(j);
    return NULL;                                   // (finished already: nothing to cancel)
  }
  SDL_LockMutex(J.mu);
  if (J.tail) J.tail->next = j; else J.head = j;
  J.tail = j;
  J.pending++;
  SDL_SignalCondition(J.cv);
  SDL_UnlockMutex(J.mu);
  return j;
}

// the finished ones' `done`, on the main thread (once a frame; jobs_wait too). -> how many
static int jobs_poll(void) {
  if (!J.mu) return 0;
  SDL_LockMutex(J.mu);
  Job *f = J.fin;
  J.fin = NULL;
  SDL_UnlockMutex(J.mu);
  int n = 0;
  Job *rev = NULL;                                 // (oldest finished first)
  while (f) { Job *nx = f->next; f->next = rev; rev = f; f = nx; }
  while (rev) {
    Job *nx = rev->next;
    rev->done(rev, rev->ctx, jobs_cancelled(rev));
    SDL_free(rev);
    rev = nx; n++;
  }
  SDL_LockMutex(J.mu);
  J.pending -= n;
  SDL_UnlockMutex(J.mu);
  return n;
}

static int jobs_pending(void) {
  if (!J.mu) return 0;
  SDL_LockMutex(J.mu);
  int n = J.pending;
  SDL_UnlockMutex(J.mu);
  return n;
}

// every job finished and its `done` called (a test before it reads a picture; quitting: cancelled first)
static void jobs_hold(bool on) {
  if (!J.mu) return;
  SDL_LockMutex(J.mu);
  J.hold = on;
  SDL_BroadcastCondition(J.cv);
  SDL_UnlockMutex(J.mu);
}
static void jobs_wait(void) {
  if (!J.mu) return;
  if (J.hold) jobs_hold(false);                    // (waiting for them: they're let go)
  for (;;) {
    jobs_poll();
    SDL_LockMutex(J.mu);
    bool idle = J.pending == 0;
    if (!idle && !J.fin) SDL_WaitConditionTimeout(J.cv, J.mu, 50);
    SDL_UnlockMutex(J.mu);
    if (idle) return;
  }
}

static void jobs_shutdown(void) {                  // (quitting: the waiting ones cancelled, the running ones finished)
  if (!J.mu) return;
  SDL_LockMutex(J.mu);
  for (Job *j = J.head; j; j = j->next) jobs_cancel(j);
  SDL_UnlockMutex(J.mu);
  jobs_wait();
  SDL_LockMutex(J.mu);
  J.quit = true; J.hold = false;
  SDL_BroadcastCondition(J.cv);
  SDL_UnlockMutex(J.mu);
  for (int i = 0; i < J.nth; i++) SDL_WaitThread(J.th[i], NULL);
  J.nth = 0;
  SDL_DestroyCondition(J.cv); SDL_DestroyMutex(J.mu);
  J.cv = NULL; J.mu = NULL;
}

// host_jobs([wait]) -> how many jobs are queued or running (wait = true: finishes them first: 0; "hold" / "release":
// none starts till released: tests, to see what's drawn meanwhile; REPLAY_JOBS_HOLD=1 holds them from the start)
static int l_host_jobs(lua_State *L) {
  const char *s = lua_type(L, 1) == LUA_TSTRING ? lua_tostring(L, 1) : NULL;
  if (s && !SDL_strcmp(s, "hold")) jobs_hold(true);
  else if (s && !SDL_strcmp(s, "release")) jobs_hold(false);
  else if (lua_toboolean(L, 1)) jobs_wait();
  lua_pushinteger(L, jobs_pending());
  return 1;
}
