// replay.c - a very silly SDL3 viewer for the Lua tree world.
//
// It embeds Lua (LuaJIT or Lua 5.1-5.4), loads a world and draws whatever
// it can recognise. It knows nothing about the game: it only understands a
// handful of *render components* by convention. Everything else is shown
// by name in the tree panel.
//
//   transform  = { x=0, y=0, r=0, s=1 }   local transform (r in radians,
//                                     sx/sy override s), relative to parent
//   pos    = { x=, y= }               fallback transform when no transform
//   color  = { r, g, b, a }           0..255, also inherited by children
//   lines  = { x1,y1, x2,y2, ..., loop=true }         polyline
//   tris   = { x1,y1, x2,y2, x3,y3, ... }             filled triangles
//   rect   = { w=, h=, fill=true }                    centered
//   circle = { r=, fill=true, n=24 }
//   text   = "hello"  or  { "hello" }
//   sprite = { "..##..", ".#..#.", palette = { ["#"] = {r,g,b,a} }, px = 2 }
//   image  = "/assets/ship.png"  or  { "/assets/ship.png", w=, h=, color=, smooth=false,
//                                       src = { x, y, w, h } (a part of it) }
//            or { "/assets/ui.atlas.lua", frame = "ship" }  (a frame of an atlas: plugins/atlaspacker)
//                                     a picture from the game's assets/ folder,
//                                     centred, w x h (default: its pixels)
//   tilemap = { "/assets/level.tmap", layer = "ground" | n, size=, color= }
//                                     a tile map (plugins/tilemap) from its top
//                                     left at the node: a layer (or all), live
//                                     (reloaded when its file changes)
//   ref    = "/assets/ship"           draw that node (and its subtree) here
//   bounds = { w=, h= }  or { x=, y=, w=, h= }  or { r= }  (+ aabb = true)
//                                     picking shape in node space: an
//                                     oriented box (rotates with transform), a
//                                     screen-aligned box (aabb) or a circle.
//                                     Picked before anything else.
//   hidden = true                     skip this subtree (assets live here)
//   screen = { w=, h= }               (the root's; /config's window = { w=, h=,
//                                     title= } first) the game area's size when
//                                     the window opens (--game WxH wins)
//
// Usage:  edit [games/pong.lua | snapshot.lua | folder | asset] [--shot out.bmp] [--frames N]
//   No file: the project launcher (games/*, editor/picker.h). A renamed copy
//   (pong.exe) opens <exe name>/, <exe name>.lua or .hurdy next to it or in
//   games/ instead (with pong.png as its icon). Test hooks: --pick "m x,y@f
//   l x,y@f", --pick-shot f.bmp
//   A .lua / .hurdy / .tl file or a folder: a game, it runs. Any other file: an
//   asset, opened by the plugin whose files.lua lists its extension (the
//   game it's in loads, stopped; else no world); none: exit code -1.
//   No .c files next to the exe (a shipped package): runs --standalone
//   unless --editor is given. The window title is the world's name.
//   e.g.  play games\scene1.lua   (a script that builds the world)
//         play games\scene2\     (the same demo as a folder of data files)
//         play games\pong.lua     (pong in one file; games\pong\ is the folder version)
//         play games\snake\      (systems in hurdy: s/*/system.hurdy)
//         play games\asteroids\  (2 players, textures from its assets/)
//   Modules (ecs, disk, fs, net) are found in runtime/.
//   A .lua file that returns a world is run as a script (its systems tick);
//   so is a .hurdy file (compiled to Lua first: games\snake.hurdy), and a
//   .tl one (Teal: typed Lua, checked and compiled first: games\blocks.tl).
//   A save() blob ("return { version = 1, ...") is loaded as a snapshot.
//   A folder is a world on disk (see disk.lua: node = folder, component =
//   <name>.lua); edits to its files show up live.
//   Files are reloaded automatically when they change on disk.
//
// The viewer also registers `hostfs` (list/isdir/mkdir/remove, via SDL3)
// so fs.lua doesn't need to shell out.
//
// The lite text editor (editor/editor.c) runs behind the game area. Two views for now:
// running (playing or paused) shows the game, stopped shows the editor (see
// view_rules). A short ESC while running stops (back to the editor); in the
// editor ESC does nothing. A long ESC (>= 0.5 s) goes to the game as a
// regular ESC (w.on_key(w, "escape", down)). A game with an options menu
// (runtime/options.lua) swaps them: a short ESC is the game's (its menu on /
// off), a long one stops. ESC never quits (use the
// window's close button or lite's Ctrl+Q) and never reaches lite.
// The 2nd toolbar button, the eye: the game's opacity over the editor, one
// value: 0% = the editor only, 100% = the game only, between = mixed (the
// editor with the game over it). Play takes it to 100%, Pause to the eye's
// value (75%), Stop to 0%; a click shows the game at the eye's value / hides
// it, the wheel moves it 5% (and keeps it as the eye's value). Mixed while
// playing: the mouse is the editor's, the keys the game's, till a click in
// the editor or the tab (Play and the eye give them back); Ctrl+keys always
// go to the editor.
// Inspect: left-click a node in the tree panel, or right-click anything in
// the game (any mode): right-click = the instance under the mouse,
// Alt+right-click = the class/asset part it is drawn from. Its source opens
// in the editor (folder world: the node's
// component files; script/snapshot: the line that creates it). Saving
// reloads the world.
// Layout: tree tab on the left (216 px), game area to its right (640x480),
// status bar below both (full width, 28 px): the window client is
// 840x508. Resizing grows the game area. The game area never sees the bar.
// Status bar: play/pause, rewind to 0 s, speed x1..x4 (wheel: x0.01..x4.00), and a timeline of
// snapshots taken every 0.5 s of game time. Click/drag the timeline to seek
// (pauses; states between snapshots are blended); play resumes from there.
// Console (right part of the bar): click it, type Lua, Enter runs it on
// the live world: `w` = world, `sel` = selected node,
// ls('/scene') lists children, print() output shows in the field. Up/Down =
// history, Ctrl+V/C/U/L = paste/copy/clear line/clear output, ESC leaves.
// Overlay (dev UI only, see overlay.h): debugdraw from Lua (dd.line, dd.arrow,
// dd.rect, dd.circle, dd.text...), stats top-right, warnings/errors top-left
// (fading), pressed keys/buttons/gamepad + frame number bottom-right.
// While playing, every key also goes to the world: w.on_key(w, name, down)
// with SDL key names in lowercase ("f1", "`", "a", "left", "escape"...).
// Play / Stop work like a play-in-editor: the viewer starts stopped, showing
// the authored world; edits then (property panel, console) can be saved to
// disk with the save button (world folders and save() blobs; not scripts).
// Play runs a session from that world; edits while playing are live only,
// Stop drops them and restores the authored world (keeping file changes,
// e.g. a system edited meanwhile).
// The viewer has no keyboard shortcuts besides ESC and F1 (help: docs/HELP.md
// in the markdown viewer; the game never gets F1): everything else is a
// mouse action (bar buttons: play/pause, stop, rewind, speed | save, export |
// gizmos, picking debug, reset camera, game fade; drag = pan, wheel = zoom).
// Options: --game 640x480, --tab 216 (else tab_width in .preferences.lua:
//          drag the tab's right edge), --fps N (0 = unlimited; default =
//          the monitor's refresh rate), --no-editor, --shot out.bmp --frames N,
//          --events "r640,400@10 l20,40@30" (scripted clicks for tests),
//          --stop (start stopped instead of playing),
//          --log / --no-log (lite's Log tab at start; beats log_window in
//          .preferences.lua next to the exe; default: hidden),
//          --standalone (just the game: no tab, timeline, editor, overlay,
//          gizmos or dev keys; every key goes to the game, ESC included),
//          --headless [--ticks N] (no window: the world played N ticks of
//          1/60 s, default 600; --key "space@30" / "w@10-90" (held), --type
//          "assert(...)@600" (Lua on the world at that tick); prints a summary;
//          exit code 0 ok, 1 an error: for scripts and CI),
//          --host [port] / --join addr[:port] (play online: host the game,
//          default port 7777, or join one; runtime/players.lua; with
//          --headless too, then at the real pace),
//          --type "lua code@frame" (console line, for tests; repeatable; a
//          drop-down open: it filters it, no Enter),
//          --key "F1@frame" (key press, for tests; repeatable; "ctrl+z@30"),
//          --lite "lua@frame" (run Lua inside lite, for tests; repeatable),
//          --export-dir DIR (Export goes there: no dialog, no message box;
//          for tests: see editor/export.h)
// Starts playing, in the game view (--stop: stopped, in the mixed view).
// The timeline doubles as an fps "equalizer": a thin line at the target fps
// (the --fps limit or monitor Hz) that thickens where fps dropped. Hover it
// for time + fps; click/drag to jump.
//
// Build (Windows): make.bat  ->  cl editor/editor.c replay.c -I editor/3rd -I . SDL3.lib
// Build (Linux/macOS/MinGW): make  ->  cc replay.c editor/editor.c -I editor/3rd -I . -o play -lSDL3 -lm (see Makefile)

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>                       // (fonts: TrueType text, SDL3_ttf; editor/3rd/SDL3_ttf)
#include <SDL3/SDL_main.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "editor/editor.h"

#if 0
//#include "lua.h"
//#include "lauxlib.h"
//#include "lualib.h"
#else
#define LUA_IMPL
#include <minilua.h>
// C² (editor/c2_lua.c: r-lyeh's JIT C compiler, editor/3rd/c2): require "c2" in the game's Lua: kernels, buffers
void c2lua_register(lua_State *L, const char *root);
extern void (*c2lua_report)(const char *path, unsigned version, const char *errors);
const float *c2lua_floats(lua_State *L, int idx, int *n);   // (a float buffer's data and .n, else NULL: render.h)

#if defined(_WIN32) && defined(_MSC_VER)
// A window program, not a console one: double-clicking replay.exe (or a
// packaged game, its renamed copy) opens no terminal. Started from one
// (cmd, a .bat), main() attaches to it, so printf and errors still show there.
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup")
#pragma comment(linker, "/STACK:8388608")         // (8 MB, as C²'s own build: its scripts' calls run on this one)
__declspec(dllimport) int __stdcall AttachConsole(unsigned long pid);
__declspec(dllimport) void *__stdcall GetStdHandle(unsigned long which);
__declspec(dllimport) unsigned long __stdcall GetFileType(void *h);
#ifndef _WINDOWS_                                 // (windows.h is usually here already: minilua's loadlib includes it; its
__declspec(dllimport) void *__stdcall GetConsoleWindow(void);    //  GetConsoleWindow returns an HWND, not a void *: no clash)
__declspec(dllimport) int __stdcall AllocConsole(void);          // (replay --lua: lua_script_main)
__declspec(dllimport) int __stdcall SetStdHandle(unsigned long which, void *h);
__declspec(dllimport) int __stdcall ShowWindow(void *hwnd, int cmd);
#endif
#pragma comment(lib, "user32")
static int std_redirected(unsigned long which) {   // (to a file or a pipe: `> log`, a test runner's popen: kept)
  void *h = GetStdHandle(which);
  unsigned long t = (h && h != (void *)-1) ? GetFileType(h) : 0;
  return t == 1 || t == 3;                         // (FILE_TYPE_DISK, FILE_TYPE_PIPE)
}
#endif
#include "editor/overlay.h"                          // dev overlay + debugdraw (dd.*)
#endif

#if LUA_VERSION_NUM >= 502
#define objlen lua_rawlen
#else
#define objlen lua_objlen
#endif

#include "editor/boot.h"
#include "editor/types.h"
#include "editor/probe.h"                            // the editor's probe: lines run, values (node graph)
#include "editor/picking.h"
#include "editor/gpu.h"                              // the window's renderer on SDL_gpu (3D's device)
#include "editor/jobs.h"                             // work off the main thread: worker threads, a queue (impostor bakes...)
#include "editor/columns.h"                          // typed components kept in C: rows, Lua proxies (transform3d)
#include "editor/luajobs.h"                          // a game's own jobs: Lua on a state of its own, on a worker (w:job)
#include "editor/render.h"
#include "editor/tgizmo.h"
#include "editor/players.h"                          // the Players button: peers over a simulated network
#include "editor/hostfs.h"
#include "editor/sound.h"                           // the game's sounds (host_sound: runtime/sound.lua)
#include "editor/world.h"
#include "editor/ui.h"
#include "editor/settings.h"                         // .preferences.lua (the main menu saves it)
#include "editor/tab.h"
#include "editor/bar.h"
#include "editor/fatal.h"                            // the error overlay: a failed system, a tick, the game's panic (modal)
#include "editor/menus.h"                            // the popup menus: lite draws them (main, Network, lobby, drop-downs, the tree's)
#include "editor/side.h"                             // the left tab: lite draws it (the tree, the properties), the viewer's data
// a folder world's root file: its shallowest .lua (alphabetical among equals),
// as a path relative to the folder; false if there is none. Dot entries skipped.
typedef struct { const char *base; char rel[1024]; int depth; char best[1024]; int best_depth; } RootFind;
static SDL_EnumerationResult root_find_cb(void *ud, const char *dir, const char *name) {
  RootFind *f = (RootFind *)ud;
  (void)dir;
  if (name[0] == '.') return SDL_ENUM_CONTINUE;
  char rel[1024], full[2048];
  SDL_snprintf(rel, sizeof rel, "%s%s%s", f->rel, f->rel[0] ? "/" : "", name);
  SDL_snprintf(full, sizeof full, "%s/%s", f->base, rel);
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(full, &info)) return SDL_ENUM_CONTINUE;
  if (info.type == SDL_PATHTYPE_FILE) {
    size_t n = strlen(name);
    if (n > 4 && !SDL_strcasecmp(name + n - 4, ".lua") &&
        (f->depth < f->best_depth || (f->depth == f->best_depth && strcmp(rel, f->best) < 0))) {
      SDL_strlcpy(f->best, rel, sizeof f->best);
      f->best_depth = f->depth;
    }
  } else if (info.type == SDL_PATHTYPE_DIRECTORY && f->depth < 6 && f->depth + 1 <= f->best_depth) {
    char saved[1024];
    SDL_strlcpy(saved, f->rel, sizeof saved);
    SDL_strlcpy(f->rel, rel, sizeof f->rel);
    f->depth++;
    SDL_EnumerateDirectory(full, root_find_cb, f);
    f->depth--;
    SDL_strlcpy(f->rel, saved, sizeof f->rel);
  }
  return SDL_ENUM_CONTINUE;
}
// the window's place at start (a person's run): the one lite's workspace saved (<project>/.workspace.lua: window =
// "x y w h maximized display"; maximized: that display's work area), if a display still shows enough of it; else
// 75% of the main display's work area, centred. Decided before it's shown: it never jumps or resizes once up
static void window_place(const char *project, SDL_Rect *r) {
  SDL_Rect wa;
  if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &wa)) return;
  r->w = wa.w * 3 / 4; r->h = wa.h * 3 / 4;
  r->x = wa.x + (wa.w - r->w) / 2; r->y = wa.y + (wa.h - r->h) / 2;
  char p[1200];
  SDL_snprintf(p, sizeof p, "%s/.workspace.lua", project);
  size_t n = 0;
  char *t = (char *)SDL_LoadFile(p, &n);
  if (!t) return;
  const char *at = strstr(t, "[\"window\"]=\"");
  int x, y, w, h, mx;
  if (at && SDL_sscanf(at + 12, "%d %d %d %d %d", &x, &y, &w, &h, &mx) == 5 && w >= 200 && h >= 150) {
    SDL_Rect s = { x, y, w, h }, in;
    int nd = 0;
    SDL_DisplayID *ds = SDL_GetDisplays(&nd);
    for (int i = 0; i < nd; i++) {
      SDL_Rect b;
      if (SDL_GetDisplayUsableBounds(ds[i], &b) && SDL_GetRectIntersection(&s, &b, &in) && in.w >= 64 && in.h >= 64) {
        *r = mx ? b : s;                           // (maximized: that display's work area, a window that big)
        int top = 40;                              // (inside that work area, its title bar on it: room for it above)
        if (r->w > b.w) r->w = b.w;
        if (r->h > b.h - top) r->h = b.h - top;
        if (r->x < b.x) r->x = b.x;
        if (r->x + r->w > b.x + b.w) r->x = b.x + b.w - r->w;
        if (r->y < b.y + top) r->y = b.y + top;
        if (r->y + r->h > b.y + b.h) r->y = b.y + b.h - r->h;
        break;
      }
    }
    SDL_free(ds);
  }
  SDL_free(t);
}
static bool find_root_lua(const char *dir, char *out, size_t outsz) {
  RootFind f = { 0 };
  f.base = dir;
  f.best_depth = 1 << 30;
  SDL_EnumerateDirectory(dir, root_find_cb, &f);
  if (!f.best[0]) return false;
  SDL_strlcpy(out, f.best, outsz);
  return true;
}

static char g_icon_path[1024];                     // <exe name>.png next to the exe: every window's icon
static void apply_window_icon(SDL_Window *w) {
  SDL_Surface *ic = g_icon_path[0] && SDL_GetPathInfo(g_icon_path, NULL) ? SDL_LoadPNG(g_icon_path) : NULL;
  if (ic) { SDL_SetWindowIcon(w, ic); SDL_DestroySurface(ic); }
}
#include "editor/picker.h"                           // which project to open, at launch

// ---------------------------------------------------------------------------

// "scene1.lua" -> "C:\prj\replay\scene1.lua". lite chdir()s into its project,
// so everything the game loads later must not depend on the cwd.
static char *absolute(const char *p) {
  char *out = NULL;
  if (p[0] == '/' || p[0] == '\\' || (p[0] && p[1] == ':')) out = SDL_strdup(p);
  else {
    char *cwd = SDL_GetCurrentDirectory();         // ends with a separator
    SDL_asprintf(&out, "%s%s", cwd ? cwd : "", p);
    SDL_free(cwd);
  }
  // "scene2\" -> "...scene2": folder worlds get paths joined to them
  size_t n = out ? strlen(out) : 0;
  while (n > 1 && (out[n - 1] == '/' || out[n - 1] == '\\') && out[n - 2] != ':') out[--n] = 0;
  return out;
}

static bool exists(const char *path) { return SDL_GetPathInfo(path, NULL); }
static char *last_sep(const char *p) {            // the last / or \\ (NULL: none)
  char *a = SDL_strrchr(p, '/'), *b = SDL_strrchr(p, '\\');
  return a > b ? a : b;
}
static bool cut_last(char *p) { char *e = last_sep(p); if (!e) return false; *e = 0; return true; }   // a/b/c -> a/b
static const char *last_part(const char *p) { const char *e = last_sep(p); return e ? e + 1 : p; }  // a/b/c -> c

// the project's plugins/: next to the exe (like games/), else in the cwd
// Help (F1, the main menu's Help): docs/HELP.md next to the exe (else
// here), opened in the editor: its markdown viewer (plugins/markdown)
static char g_help[1100];
static void help_find(const char *base, const char *cwd) {
  SDL_snprintf(g_help, sizeof g_help, "%sdocs/HELP.md", base ? base : "");
  SDL_PathInfo pi;
  if (!SDL_GetPathInfo(g_help, &pi)) SDL_snprintf(g_help, sizeof g_help, "%sdocs/HELP.md", cwd ? cwd : "./");
}
static void plugins_dir(const char *base, const char *cwd, char *out, size_t size) {
  SDL_snprintf(out, size, "%splugins", base ? base : "");
  SDL_PathInfo pi;
  if (!SDL_GetPathInfo(out, &pi) || pi.type != SDL_PATHTYPE_DIRECTORY) SDL_snprintf(out, size, "%splugins", cwd ? cwd : "./");
}

// the plugin that opens this file: one whose files.lua (plain data, read in
// an empty sandbox) lists its extension -> its name in out; false: none
static bool asset_plugin(const char *pd, const char *file, char *out, size_t size) {
  const char *dot = SDL_strrchr(last_part(file), '.');
  if (!dot || !dot[1]) return false;
  bool found = false;
  int n = 0;
  char **names = SDL_GlobDirectory(pd, "*", 0, &n);
  lua_State *L = luaL_newstate();
  for (int i = 0; names && i < n && !found; i++) {
    char f[1400], ed[1400];
    SDL_snprintf(f, sizeof f, "%s/%s/files.lua", pd, names[i]);
    SDL_snprintf(ed, sizeof ed, "%s/%s/editor.lua", pd, names[i]);
    if (!exists(ed) || luaL_loadfilex(L, f, "t") != LUA_OK) { lua_settop(L, 0); continue; }
    lua_newtable(L);                               // (its _ENV: empty)
    lua_setupvalue(L, -2, 1);
    if (lua_pcall(L, 0, 1, 0) == LUA_OK && lua_istable(L, -1)) {
      for (lua_Integer k = 1; !found; k++) {
        lua_rawgeti(L, -1, k);
        const char *e = lua_tostring(L, -1);
        if (!e) { lua_pop(L, 1); break; }
        if (*e == '.') e++;
        size_t fl = SDL_strlen(file), el = SDL_strlen(e);   // (its name ends in .<e>: "ui.atlas.lua" is atlas.lua's)
        if (*e && el < fl && file[fl - el - 1] == '.' && !SDL_strcasecmp(file + fl - el, e)) { found = true; SDL_strlcpy(out, names[i], size); }
        lua_pop(L, 1);
      }
    }
    lua_settop(L, 0);
  }
  lua_close(L);
  SDL_free(names);
  return found;
}
static int l_abspath(lua_State *L) {               // viewer_abspath(p): absolute (relative: to the cwd)
  char *a = absolute(luaL_checkstring(L, 1));
  lua_pushstring(L, a ? a : lua_tostring(L, 1));
  SDL_free(a);
  return 1;
}

// Alt+click on play: this same exe, on this world, --standalone, in its own
// process. Our window waits minimized (paused) and comes back when it exits.
static SDL_Process *launched;
static bool launch_was_paused;
static bool ws_has_tabs(const char *ws, const char *ws_old) {   // a saved lite workspace with a tab in it
  const char *p = exists(ws) ? ws : exists(ws_old) ? ws_old : NULL;
  if (!p) return false;
  size_t n = 0;
  char *t = (char *)SDL_LoadFile(p, &n);
  bool tabs = t && (strstr(t, "\"filename\"") || strstr(t, "\"module\""));
  SDL_free(t);
  return tabs;
}
static char launch_exe[1024];                      // absolute: lite chdir()s, so argv[0] may not resolve
static char launch_cwd[1024];                      // the cwd we started in (lite changes ours)
#ifndef SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING
#define SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING "SDL.process.create.working_directory"
#endif

static void launch_standalone(Viewer *V, SDL_Window *win) {
  if (launched) return;
  const char *args[] = { launch_exe, V->path, "--standalone", NULL };
  SDL_PropertiesID pr = SDL_CreateProperties();    // inherits our console
  SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
  if (launch_cwd[0]) SDL_SetStringProperty(pr, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, launch_cwd);
  launched = SDL_CreateProcessWithProperties(pr);
  SDL_DestroyProperties(pr);
  if (!launched) { SDL_snprintf(V->err, sizeof V->err, "launch failed: %s", SDL_GetError()); return; }
  V->launched = true;
  launch_was_paused = V->paused;
  V->paused = true;
  SDL_HideWindow(win);                             // out of the way: hidden, then minimized
  SDL_MinimizeWindow(win);
}

#include "editor/export.h"                           // Export: the game, ready to share (toolbar)
#include "editor/rec.h"                              // REC: screenshots, videos (the status bar's last button)

static void launch_poll(Viewer *V, SDL_Window *win) {
  int code = 0;
  if (!launched || !SDL_WaitProcess(launched, false, &code)) return;
  SDL_DestroyProcess(launched);
  launched = NULL;
  V->launched = false;
  V->paused = launch_was_paused;
  SDL_RestoreWindow(win);                          // back: restored, then shown
  SDL_ShowWindow(win);
  SDL_RaiseWindow(win);
  if (code) SDL_snprintf(V->info, sizeof V->info, "standalone game exited with code %d", code);
}

// Views: 0 game (editor hidden), 1 mixed (editor + the game over it at
// `fade`), 2 editor (no game). Which one follows the opacity (view_rules).

static void view_set(Viewer *V, bool *edfocus, int v) {
  if (v) V->edmode = v;
  if ((v != 0) != *edfocus) {
    *edfocus = v != 0;
    if (*edfocus) release_game_keys(V);           // (the keys are the editor's now: none left held in the game)
    editor_focus(*edfocus);
  }
}

// docked (plugins/gameview): who has the keys, the game (its tab) or lite. A click on the tab, lite making it
// its active view, or Play: the game's; a click elsewhere in lite: lite's
static void dock_focus(Viewer *V, bool *edfocus, bool game) {
  if (*edfocus == !game) return;
  *edfocus = !game;
  if (*edfocus) release_game_keys(V);
  editor_focus(*edfocus);
  if (game) editor_exec("if lite_gameview_focus then lite_gameview_focus() end");
}

// lite's backgrounds: as opaque as the editor shows (1 - the fade; the editor only, or the game in a tab: 1).
// Kept up every frame, the game playing over all of it too, so lite never draws a frame at an old value
static void lite_alpha_sync(const Viewer *V) {
  static float bg_alpha = -1;
  float a = V->edmode == 2 || g_dock.open ? 1.f : 1.f - V->fade;   // (docked: lite opaque, the game in its tab's hole)
  a = (int)(a * 100 + 0.5f) / 100.f;               // (steps of 1%: lite redraws on a change)
  if (a == bg_alpha) return;
  char code[64];
  SDL_snprintf(code, sizeof code, "lite_set_bg_alpha(%.2f)", a);
  editor_exec(code);
  bg_alpha = a;
}
// the game's tab open but behind another tab: Play, Rewind, a step, the timeline bring it to the front
// (plugins/gameview: lite_gameview_focus; the tab made active gives the game the keys too)
static void dock_show(void) {
  if (g_dock.open && !g_dock.on) editor_exec("if lite_gameview_focus then lite_gameview_focus() end");
}

// The game's opacity over the editor: one value (V->fade), always the mixed
// view in between: 0 the editor only, 1 the game only. Play takes it to 100%,
// Pause to the eye's value (V->blend: 75% unless the wheel set another), Stop
// to 0%, each in a short fade (FADE_SECS, ease-out). The eye toggles it: at 0%
// or 100% to the eye's value, else to 0%; the wheel over it moves it 5% a
// notch and keeps it as the eye's value (5% .. 95%: preferences' `blend`).
#define FADE_SECS 0.3f
static void fade_to(Viewer *V, float to) {
  V->af.on = SDL_fabsf(V->fade - to) > 0.001f;
  V->af.from = V->fade; V->af.to = to; V->af.p = 0;
  V->af.last_ms = SDL_GetTicks();
  if (!V->af.on) V->fade = to;
}
static void fade_step(Viewer *V) {                 // (each frame: the fade goes on)
  if (!V->af.on) return;
  Uint64 now = SDL_GetTicks();
  float dt = (now - V->af.last_ms) / 1000.f;
  V->af.last_ms = now;
  if (dt > 0.05f) dt = 0.05f;                      // (a slow frame, the world loading on Play: the fade doesn't jump)
  V->af.p += dt / FADE_SECS;
  if (V->af.p >= 1) { V->af.p = 1; V->af.on = false; }
  float t = 1 - V->af.p;
  V->fade = V->af.from + (V->af.to - V->af.from) * (1 - t * t * t);
  if (!V->af.on) V->fade = V->af.to;
}
// the eye (or anything else that sets the opacity) takes over: the fade stops where it is
static float *fade_now(Viewer *V) { V->af.on = false; return &V->fade; }
// the editor's whole picture (text too) while Play fades it out; else 1 (the
// mixed view keeps the editor's text and selection solid)
static float editor_alpha(const Viewer *V) {
  if (!V->af.on || V->af.to < 0.999f || V->af.from >= 0.999f) return 1.f;
  float a = (1.f - V->fade) / (1.f - V->af.from);
  return a < 0 ? 0 : a > 1 ? 1 : a;
}
static Viewer *g_fv;                               // (host_fade's)
// a C² kernel (editor/c2_lua.c): reloaded (the status line says so); a reload that didn't compile (the first error:
// the status line, the log at its place, the editor at its line; the rest: the log); one that crashed (its report,
// "file:line: f() crashed: ...": the status line and the log; in a game's system, the error overlay too, as the
// system's error: runtime/boot.lua error_where finds its place)
static void c2_reported(const char *path, unsigned version, const char *errors) {
  const char *name = SDL_strrchr(path, '/') ? SDL_strrchr(path, '/') + 1 : path;
  if (!errors) { if (g_fv) SDL_snprintf(g_fv->info, sizeof g_fv->info, "C\xc2\xb2: %s reloaded (v%u)", name, version); return; }
  char first[300];                                 // (its first line)
  SDL_strlcpy(first, errors, sizeof first);
  char *nl = SDL_strchr(first, '\n'); if (nl) *nl = 0;
  bool crash = SDL_strstr(first, ") crashed: ") != NULL;
  char file[1024] = "", where[1100] = "";          // ("file:line: ...": where it is)
  int line = 0;
  const char *c = first;
  for (const char *q = first; (q = SDL_strchr(q, ':')) != NULL; q++)
    if (q[1] >= '0' && q[1] <= '9') {
      const char *d = q + 1;
      while (*d >= '0' && *d <= '9') d++;
      if (*d == ':') { c = q; line = SDL_atoi(q + 1); break; }
    }
  if (line > 0 && (size_t)(c - first) < sizeof file) {
    SDL_memcpy(file, first, (size_t)(c - first)); file[c - first] = 0;
    SDL_snprintf(where, sizeof where, "%s:%d", file, line);
  }
  if (g_fv) SDL_snprintf(g_fv->info, sizeof g_fv->info, crash ? "C\xc2\xb2: %s" : "C\xc2\xb2: %s (the last that compiled runs on)", first);
  const char *msg = where[0] ? first + SDL_strlen(where) + 1 : first;
  while (*msg == ' ') msg++;
  ov_log_at(OV_ERROR, where[0] ? where : NULL, crash ? errors + (msg - first) : msg);   // (a crash: its call stack too)
  if (!crash && file[0] && editor_running()) editor_open_later_at(file, line);         // (the editor at its first error)
}
// host_window({ fullscreen = bool }) -> ok: a game's window settings (its options
// menu: runtime/options.lua's window items): the window full screen, and the
// game's own size (/config window) scaled to fill the game area (in the
// editor: the area beside the tab). In the editor, Stop undoes them.
static bool g_game_fullscreen;
static int g_step_hold;                            // (a step button held: -1 back, 1 on; replay.c's loop repeats it)
static Uint64 g_step_next;
static int l_host_window(lua_State *L) {
  if (!g_mwin || !lua_istable(L, 1)) return 0;
  lua_getfield(L, 1, "fullscreen");
  if (lua_isboolean(L, -1)) {
    bool on = lua_toboolean(L, -1);
    if (on != g_game_fullscreen) { g_game_fullscreen = on; SDL_SetWindowFullscreen(g_mwin, on || (g_mv && !g_mv->standalone && settings_fullscreen())); }
  }
  lua_pop(L, 1);
  lua_pushboolean(L, 1);
  return 1;
}
// End (the game view, editing; UE's): every selected 3D node dropped onto what's under it, each on its own: a ray
// down from the top of its bounds (its own meshes left out) to the first thing it meets, else y = 0. One undo level.
static bool path_in(const char *p, const char *top) { size_t n = strlen(top); return !strcmp(p, top) || (!strncmp(p, top, n) && p[n] == '/'); }
static int drop_to_ground(Viewer *V) {
  if (V->world == LUA_NOREF || !V->selected[0]) return 0;
  const char *sel[1 + SEL_MORE];
  int ns = 0;
  sel[ns++] = V->selected;
  for (int i = 0; i < nsel_more; i++) sel[ns++] = sel_more[i];
  lua_State *L = V->L;
  int base = lua_gettop(L);
  lua_getglobal(L, "viewer_drop3d");
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_newtable(L);
  int any = 0;
  for (int s_ = 0; s_ < ns; s_++) {
    const char *P = sel[s_];
    if (!strcmp(P, "/")) continue;
    for (int ci = 0; ci < (int)SDL_arraysize(cams3d); ci++) {
      const Cam3D *c = &cams3d[ci];
      float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
      bool has = false;
      for (int i = 0; i < c->np3; i++) {           // (its bounds, the world's: every mesh of it and under it)
        const Pick3D *e = &c->p3[i];
        if (!path_in(e->path, P)) continue;
        float bl[3], bh[3];
        if (e->shape) for (int k = 0; k < 3; k++) { bl[k] = e->c[k] - e->s[e->shape == 2 ? 0 : k]; bh[k] = e->c[k] + e->s[e->shape == 2 ? 0 : k]; }
        else if (e->m) { SDL_memcpy(bl, e->m->bmin, sizeof bl); SDL_memcpy(bh, e->m->bmax, sizeof bh); }
        else continue;
        for (int q = 0; q < 8; q++) {
          float pt[3] = { (q & 1) ? bh[0] : bl[0], (q & 2) ? bh[1] : bl[1], (q & 4) ? bh[2] : bl[2] }, w[3];
          m4_point(e->model, pt, 1, w);
          for (int k = 0; k < 3; k++) { lo[k] = SDL_min(lo[k], w[k]); hi[k] = SDL_max(hi[k], w[k]); }
        }
        has = true;
      }
      if (!has) continue;
      float O[3] = { (lo[0] + hi[0]) / 2, hi[1] + 1e-3f, (lo[2] + hi[2]) / 2 }, D[3] = { 0, -1, 0 }, best = 1e30f;
      for (int i = 0; i < c->np3; i++) {           // (what's under it, itself left out)
        float t;
        if (!path_in(c->p3[i].path, P) && pick3d_test(&c->p3[i], O, D, &t) && t < best) best = t;
      }
      float floor_y = best < 1e30f ? O[1] - best : 0;
      lua_pushnumber(L, floor_y - lo[1]);
      lua_setfield(L, -2, P);
      any++;
      break;                                       // (in one camera's view: that one's)
    }
  }
  int moved = 0;
  if (any && lua_pcall(L, 2, 1, 0) == 0) moved = (int)lua_tointeger(L, -1);
  else if (any) ov_log(OV_ERROR, "End: %s", lua_tostring(L, -1));
  lua_settop(L, base);
  return moved;
}
// does the game take a short ESC (an options menu: runtime/options.lua sets w.wants_escape; or /config
// window.escape = "game")? Then a short ESC is its, and a long one opens the ESC menu (the other way round).
static bool game_takes_esc(Viewer *V) {
  lua_State *L = V->L;
  if (V->world == LUA_NOREF) return false;
  lua_getglobal(L, "viewer_esc_game");
  if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return false; }
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (lua_pcall(L, 1, 1, 0) != 0) { lua_pop(L, 1); return false; }
  bool r = lua_toboolean(L, -1);
  lua_pop(L, 1);
  return r;
}
static int l_host_fade(lua_State *L) {             // host_fade() -> the game's opacity now, fading?, the keys the game's?, the eye's value, paused?, input detached? (tests)
  if (!g_fv) return 0;
  lua_pushnumber(L, g_fv->fade);
  lua_pushboolean(L, g_fv->af.on);
  lua_pushboolean(L, g_fv->keys_game);
  lua_pushnumber(L, g_fv->blend);
  lua_pushboolean(L, g_fv->paused);
  lua_pushboolean(L, g_detached);
  return 6;
}

static int l_host_fatal(lua_State *L) {            // host_fatal() -> the error overlay up?, its title, how many lines, paused? (tests)
  lua_pushboolean(L, g_fatal.on);
  lua_pushstring(L, g_fatal.title);
  lua_pushinteger(L, g_fatal.n);
  lua_pushboolean(L, g_fv && g_fv->paused);
  return 4;
}
static int l_host_editor_text(lua_State *L) {      // host_editor_text() -> the game's file as the editor has it (saved or not), or nil
  if (!g_fv || !editor_running()) return 0;
  size_t n = 0;
  const char *t = editor_file_text(g_fv->path, &n);
  if (!t) return 0;
  lua_pushlstring(L, t, n);
  return 1;
}

// every frame: the view follows the opacity (V->fade): 0 the editor, 1 the
// game, between: mixed (the editor with the game over it). Input: 100% gives
// the game everything; 0% the editor; mixed: the mouse is the editor's, and
// the keys too, but while playing after Play or the eye they're the game's
// (V->keys_game) till a click in the editor or the tab. Gamepads: the game's.
static void view_rules(Viewer *V, bool *edfocus, bool *was_stopped) {
  if (!editor_running()) return;
  int st = V->stopped ? 2 : V->paused ? 1 : 0;
  if (g_dock.open && !V->standalone) {             // docked: no fade, lite stays; Play gives the game the keys (when its tab shows)
    if (V->af.st != st && st == 0 && V->af.st >= 0 && g_dock.on) dock_focus(V, edfocus, true);
    V->af.st = st; V->af.on = false;
    V->edmode = 1;
    *was_stopped = V->stopped;
    return;
  }
  if (V->af.st != st) {                            // Play / Pause / Stop: a short fade there
    float to = st == 0 ? 1.f : st == 1 ? V->blend : 0.f;
    if (V->af.st >= 0) fade_to(V, to); else { V->af.on = false; V->fade = to; }   // (the first state: no fade into it)
    if (st == 0 && !g_detached) V->keys_game = true;   // (detached: the keys stay the editor's)
    V->af.st = st;
  }
  fade_step(V);
  if (st != 0) V->keys_game = false;
  int v = V->fade <= 0.001f ? 2 : V->fade >= 0.999f ? 0 : 1;
  *was_stopped = V->stopped;
  view_set(V, edfocus, v);
}
// Input detached (SHIFT+F1, or the ESC menu's Detach): the game runs on, the mouse and keys are the editor's (docked:
// Input detached (SHIFT+F1, or the ESC menu's Detach; render.h g_detached): the game runs on and hears nothing; the game
// view is the editor's as if paused: LMB picks (SHIFT / CTRL: more), the gizmo, RMB + W A S D Q E flies the camera,
// the tree and the properties. ESC (or SHIFT+F1 again) gives the game its input back: nothing selected, the cameras
// (the 2D pan and zoom, the 3D views' fly cameras) as they were when it was detached.
static struct { float camx, camy, zoom; bool fly[8]; } g_detach_cam;   // (the view as it was when detached: back when attached)
static void input_detach(Viewer *V, bool *edfocus, bool on) {
  if (V->standalone || !editor_running()) return;
  if (on && !g_detached) {                         // (the cameras as they are: picking and flying may move them)
    g_detach_cam.camx = V->camx; g_detach_cam.camy = V->camy; g_detach_cam.zoom = V->zoom;
    for (int i = 0; i < 8 && i < (int)SDL_arraysize(cams3d); i++) g_detach_cam.fly[i] = cams3d[i].fly;
  } else if (!on && g_detached) {                  // (attached again: nothing selected, the cameras as they were)
    sel_clear(V); V->info[0] = 0;
    world_status(V);
    V->camx = g_detach_cam.camx; V->camy = g_detach_cam.camy; V->zoom = g_detach_cam.zoom;
    for (int i = 0; i < 8 && i < (int)SDL_arraysize(cams3d); i++) cams3d[i].fly = g_detach_cam.fly[i];
    if (fly3d.held) fly3d_end();
  }
  g_detached = on;
  release_game_keys(V);                            // (none left held in the game)
  V->keys_game = !on && !V->stopped && !V->paused;
  if (!on && g_dock.open && g_dock.on) dock_focus(V, edfocus, true);
}
// ESC while playing (a short press): paused, a menu (menus.h "esc"); closed without a pick (ESC again, a click
// outside it): resumed. A long press is the game's ESC, as before.
static struct { bool open, paused_it; } g_escm;
static void esc_resume(Viewer *V) {
  if (g_escm.paused_it && V->paused && !V->stopped) { unsaved_take(V); V->paused = false; }
  g_escm.paused_it = false;
}
static void esc_menu_open(Viewer *V, float x, float y) {
  if (!V->paused) { V->paused = true; g_escm.paused_it = true; }
  mt_begin();
  mt_add(0, 'i', g_detached ? "Attach input" : "Detach input", "Shift+F1", "");
  mt_add(0, 'i', "Send ESC to the game", "hold ESC", "");
  mt_add(0, 'i', "Stop the game", "", "");
  mt_sep(0);
  mt_add(0, 'i', "Resume", "ESC", "");
  g_escm.open = editor_menu("esc", x, y, -1, g_mt, false);
  if (!g_escm.open) esc_resume(V);                 // (no lite to show it: as before, nothing)
}
static void esc_menu_pick(Viewer *V, const char *path) {
  int a = path_at(path, 0);
  bool dummy = false, *edfocus = g_edfocus_p ? g_edfocus_p : &dummy;
  g_escm.open = false;
  if (a == 3) { g_escm.paused_it = false; session_stop(V); return; }
  esc_resume(V);
  if (a == 1) input_detach(V, edfocus, !g_detached);
  else if (a == 2) { game_key(V, "escape", true); game_key(V, "escape", false); }
}
static void esc_menu_closed(Viewer *V) { g_escm.open = false; esc_resume(V); }
static void help_open(Viewer *V) {                 // F1 / Help: HELP.md in the editor (a plugin's tab: its own HELP.md if any; the game view: to the editor's, to read it)
  if (!editor_running() || V->standalone) return;
  SDL_PathInfo pi;
  if (!g_help[0] || !SDL_GetPathInfo(g_help, &pi)) { ov_log(OV_WARN, "help: no %s", g_help[0] ? g_help : "docs/HELP.md"); return; }
  float *f = fade_now(V);
  if (*f >= 0.999f) *f = 0;
  V->keys_game = false;                            // (to read it: the keys are the editor's)
  char code[1300];                                 // (in a plugin's tab: its own HELP.md, when it has one: lite_help, data/replay.lua)
  SDL_snprintf(code, sizeof code, "lite_help([==[%s]==])", g_help);
  editor_exec(code);
}

// --profile: where each frame's time goes, averaged over a second, in the
// window title (and on stderr): events, lite (its update + drawing, CPU),
// poll (folder worlds: the files re-read, twice a second), status (unsaved?
// the save button), the world's tick, drawing the game, blitting the
// layers, the overlay, the tab (tree, properties), the other panels (bar,
// menus), present, and wait (the frame limiter's sleep: idle time)
static bool g_prof;
enum { PF_EVENTS, PF_LITE, PF_POLL, PF_STATUS, PF_TICK, PF_GAME, PF_BLIT, PF_OVERLAY, PF_TAB, PF_PANELS, PF_PRESENT, PF_WAIT, PF_N };
static const char *PF_NAME[PF_N] = { "events", "lite", "poll", "status", "tick", "game", "blit", "overlay", "tab", "panels", "present", "wait" };
static double pf_sum[PF_N], pf_cur[PF_N];          // (this second's, this frame's)
static Uint64 pf_frame_no;
bool g_pf_snap;                                    // (a timeline snapshot was taken this frame: world.h)
static Uint64 pf_t, pf_t0;
static int pf_frames;
static void pf_mark(int k) {                       // the time since the last mark goes to section k
  if (!g_prof) return;
  Uint64 t = SDL_GetTicksNS();
  pf_sum[k] += (t - pf_t) / 1e6;
  pf_cur[k] += (t - pf_t) / 1e6;
  pf_t = t;
}
static void pf_frame(SDL_Window *win) {            // (after present) once a second: the averages
  if (!g_prof) return;
  pf_frames++; pf_frame_no++;
  {                                                // a hiccup: a frame of 25 ms or more (not counting the limiter's wait), its sections
    double tot = 0;
    for (int k = 0; k < PF_N; k++) if (k != PF_WAIT) tot += pf_cur[k];
    if (tot >= 25 && pf_frame_no > 10) {
      char h[400];
      int n = SDL_snprintf(h, sizeof h, "prof: hiccup, frame %llu: %.1f ms:", (unsigned long long)pf_frame_no, tot);
      for (int k = 0; k < PF_N; k++) if (k != PF_WAIT && pf_cur[k] >= 1) n += SDL_snprintf(h + n, sizeof h - n, " %s %.1f", PF_NAME[k], pf_cur[k]);
      if (g_pf_snap) n += SDL_snprintf(h + n, sizeof h - n, " (a timeline snapshot this frame)");
      fprintf(stderr, "%s\n", h);
    }
    for (int k = 0; k < PF_N; k++) pf_cur[k] = 0;
    g_pf_snap = false;
  }
  Uint64 t = SDL_GetTicksNS();
  if (!pf_t0) pf_t0 = t;
  if (t - pf_t0 >= 1000000000ull) {
    char s[400];
    double rms = 0, ums = 0; int rn = 0, nr = 0;
    if (editor_running()) editor_prof(&rms, &rn, &ums, &nr);
    int n = SDL_snprintf(s, sizeof s, "%d fps  ms/frame:", pf_frames);
    for (int k = 0; k < PF_N; k++) {
      n += SDL_snprintf(s + n, sizeof s - n, " %s %.1f", PF_NAME[k], pf_sum[k] / pf_frames);
      if (k == PF_LITE) n += SDL_snprintf(s + n, sizeof s - n, " (raster %.1f of which upload %.1f in %d rects, redrew %d/%d)",
                                          rms / pf_frames, ums / pf_frames, rn ? nr / rn : 0, rn, pf_frames);
      if (k == PF_GAME && g_walk3d_ms[0] + g_walk3d_ms[1] > 0)   // (of which the 3D cameras' walks: render.h, retain3d.h)
        n += SDL_snprintf(s + n, sizeof s - n, " (3d walked %.1f, kept %.1f)", g_walk3d_ms[0] / pf_frames, g_walk3d_ms[1] / pf_frames);
      if (k == PF_GAME && g_walk2d_ms[0] + g_walk2d_ms[1] > 0)   // (the 2D walk's, the 3D ones inside it: render.h, retain2d.h)
        n += SDL_snprintf(s + n, sizeof s - n, " (2d walked %.1f, kept %.1f)", g_walk2d_ms[0] / pf_frames, g_walk2d_ms[1] / pf_frames);
      pf_sum[k] = 0;
    }
    g_walk3d_ms[0] = g_walk3d_ms[1] = g_walk2d_ms[0] = g_walk2d_ms[1] = 0;
    SDL_SetWindowTitle(win, s);
    fprintf(stderr, "prof: %s\n", s);
    pf_frames = 0; pf_t0 = t;
  }
}

// Reset editor (the main menu): asked first; then .preferences.lua
// and lite's workspace of the project (.workspace.lua, .lite_workspace.lua)
// are deleted and the editor starts again, the same way (exe, arguments,
// folder). This process quits without writing them back: lite only saves its
// workspace when it quits itself, and the settings when the menu changes them.
// Unsaved changes in open files are lost (the question says so).
// what a tooltip under (x, y) is for: a bar / toolbar icon (its id), a
// main menu item (100 + i), the timeline (200), the console (201); -1:
// none of those. Moving within the same one keeps a tooltip shown
static int tip_zone(Viewer *V, int w, int h, float x, float y) {
  Bar b = bar_layout(w, h);
  int i = bar_button_at(&b, x, y);
  if (i >= 0) return i;
  if (y >= b.track.y - 3 && y < b.track.y + b.track.h + 3 && x >= b.track.x && x < b.track.x + b.track.w) return 200;
  if (in_rect(&b.con, x, y)) return 201;
  (void)V;
  return -1;
}

// quitting with the world's edits unsaved (the save icon yellow): with the
// menu's "Confirm close" on, an SDL dialog: Save / Don't save / Cancel.
// -> false: Cancel (keep running)
static bool quit_world_ok(Viewer *V, SDL_Window *win) {
  if (!settings_confirm_close() || !button_enabled(V, BTN_SAVE)) return true;
  const SDL_MessageBoxButtonData buttons[] = {
    { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Save" },
    { 0, 2, "Don't save" },
    { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 3, "Cancel" } };
  char msg[1200];
  SDL_snprintf(msg, sizeof msg, "The world has unsaved edits (%s).", V->script ? V->opath : V->path);
  const SDL_MessageBoxData box = { SDL_MESSAGEBOX_WARNING, win, "Unsaved changes", msg, 3, buttons, NULL };
  int which = 3;
  if (!SDL_ShowMessageBox(&box, &which)) return true;
  if (which == 1) { world_save(V); return !button_enabled(V, BTN_SAVE); }   // (the save failed: stay)
  return which == 2;
}

// another game, here (the content browser's Play): this one stopped, that one loaded and played; its file opened
// in a tab of the editor (a folder game: its root .lua); the window's title its name. The editor, its tabs and
// the content browser stay as they were
static void thumb_reset(void);
static void world_switch(Viewer *V, SDL_Window *win, const char *path) {
  char *ap = absolute(path);
  if (!ap) return;
  if (!V->stopped) session_stop(V);
  break_abort(V);
  audio_stop_all();
  if (V->world != LUA_NOREF) { luaL_unref(V->L, LUA_REGISTRYINDEX, V->world); V->world = LUA_NOREF; }
  SDL_free((void *)V->path);
  V->path = ap;
  V->isdir = false;
  V->selected[0] = V->via[0] = V->err[0] = V->code_err[0] = 0;
  V->camx = V->camy = 0; V->zoom = 1;
  tex_reset();                                     // (its pictures: its own)
  thumb_reset();
  load_world(V);
  char title[256];                                 // "pong_c2" / "pong.lua" -> "Pong_c2", "Pong"
  const char *b = V->path;
  for (const char *c = V->path; *c; c++) if ((*c == '/' || *c == '\\') && c[1]) b = c + 1;
  SDL_strlcpy(title, b, sizeof title);
  size_t n = strlen(title);
  while (n && (title[n - 1] == '/' || title[n - 1] == '\\')) title[--n] = 0;
  char *dot = SDL_strrchr(title, '.');
  if (dot && !V->isdir) *dot = 0;
  title[0] = (char)SDL_toupper((unsigned char)title[0]);
  if (win) SDL_SetWindowTitle(win, title[0] ? title : "Replay");
  if (editor_running()) {
    char root[1024];
    char full[1200];
    SDL_snprintf(full, sizeof full, "%s/README.md", V->path);
    if (!V->isdir) editor_open_later_at(V->path, 0);
    else if (exists(full)) editor_open_later(full);   // (a folder game: its README, else its root .lua)
    else if (find_root_lua(V->path, root, sizeof root)) {
      SDL_snprintf(full, sizeof full, "%s/%s", V->path, root);
      editor_open_later(full);
    }
  }
  if (V->err[0]) { ov_log(OV_ERROR, V->err); return; }
  play_start(V);
}

static char g_project_dir[1024];
static int g_argc; static char **g_argv;
static bool g_from_picker;                         // opened from the project launcher: quitting goes back to it

// start us again, in the folder we started in (it outlives us): with the same
// command line, or none (the project launcher)
static void relaunch(bool same_args) {
  const char *args[64];
  int n = 0;
  args[n++] = launch_exe;
  if (same_args) for (int i = 1; i < g_argc && n < 63; i++) args[n++] = g_argv[i];
  args[n] = NULL;
  SDL_PropertiesID pr = SDL_CreateProperties();
  SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
  SDL_SetBooleanProperty(pr, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);   // (outlives us)
  if (launch_cwd[0]) SDL_SetStringProperty(pr, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, launch_cwd);
  SDL_Process *np = SDL_CreateProcessWithProperties(pr);
  SDL_DestroyProperties(pr);
  if (np) SDL_DestroyProcess(np);                  // (forgets it; it keeps running)
}
// the game's picture for the content browser: once a play, at 3 s, when it has none yet (or one was asked for again:
// the browser's Refresh picture, host_call thumb_again). The game layer (the render target now): its middle, square
// (the central 85% of its short side), at most 256 px, over the editor's background where it's see-through; into
// its folder's .thumbnails.lua under its name (editor_set_thumb). A person's runs only (no tests, no exported game).
static void thumb_reset(void) { g_thumb_done = g_thumb_again = false; }
static bool thumb_key(const char *path, char *dir, size_t dn, char *key, size_t kn) {   // its folder, its name
  char *ap = absolute(path);                       // (games/, pong.lua / pong_c2)
  SDL_strlcpy(dir, ap ? ap : path, dn);
  SDL_free(ap);
  size_t n = strlen(dir);
  while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = 0;
  char *sl = dir + n;
  while (sl > dir && sl[-1] != '/' && sl[-1] != '\\') sl--;
  SDL_strlcpy(key, sl, kn);
  if (sl > dir) sl[-1] = 0; else SDL_strlcpy(dir, ".", dn);
  return key[0] != 0;
}
static void thumb_capture(Viewer *V) {
  if ((!g_interactive && !g_thumb_again) ||        // (asked for: in a scripted run too)
      V->standalone || V->world == LUA_NOREF || !V->path || !V->path[0] || !editor_running()) return;
  if (V->stopped) { g_thumb_done = false; return; }   // (played again: looked at again, at 3 s)
  if (g_thumb_done || V->paused || V->gtime < 3) return;
  g_thumb_done = true;
  char dir[1200], key[256];
  if (!thumb_key(V->path, dir, sizeof dir, key, sizeof key)) return;
  if (!g_thumb_again && editor_has_thumb(dir, key)) return;   // (it has one: kept)
  g_thumb_again = false;
  SDL_Surface *s = SDL_RenderReadPixels(V->ren, NULL);
  if (!s) return;
  SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(s);
  if (!c) return;
  int W = c->w, H = c->h;
  int side = (int)(SDL_min(W, H) * 0.85f);         // (its middle, square: an icon with no bars)
  int sx = (W - side) / 2, sy = (H - side) / 2;
  int m = SDL_min(256, side);
  unsigned char *out = side > 0 ? (unsigned char *)SDL_malloc((size_t)m * m * 4) : NULL;
  if (out) {
    const unsigned char *px = (const unsigned char *)c->pixels;
    for (int y = 0; y < m; y++) for (int x = 0; x < m; x++) {   // (a box of source pixels a pixel: averaged)
      int x0 = sx + x * side / m, x1 = SDL_max(x0 + 1, sx + (x + 1) * side / m);
      int y0 = sy + y * side / m, y1 = SDL_max(y0 + 1, sy + (y + 1) * side / m);
      unsigned sum[3] = { 0, 0, 0 }, cnt = 0;
      for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) {
        const unsigned char *p = px + (size_t)yy * c->pitch + (size_t)xx * 4;
        unsigned a = p[3];                         // (over the editor's background: 18, 20, 28)
        sum[0] += (p[0] * a + 18 * (255 - a)) / 255; sum[1] += (p[1] * a + 20 * (255 - a)) / 255; sum[2] += (p[2] * a + 28 * (255 - a)) / 255;
        cnt++;
      }
      unsigned char *o = out + ((size_t)y * m + x) * 4;
      o[0] = (unsigned char)(sum[0] / cnt); o[1] = (unsigned char)(sum[1] / cnt); o[2] = (unsigned char)(sum[2] / cnt); o[3] = 255;
    }
    editor_set_thumb(dir, key, m, m, out);
  }
  SDL_free(out);
  SDL_DestroySurface(c);
}
// a folder that is a game (a world on disk): its nodes' folders, or its systems' order
static bool is_game_dir(const char *dir) {
  static const char *marks[] = { "systems", "objects", "config", "data", "order.lua" };
  for (int i = 0; i < (int)SDL_arraysize(marks); i++) {
    char p[1200];
    SDL_snprintf(p, sizeof p, "%s/%s", dir, marks[i]);
    SDL_PathInfo pi;
    if (SDL_GetPathInfo(p, &pi)) return true;
  }
  return false;
}
// another editor, on a game (the content browser's "Open as game"): its own process, we stay
static void open_game_process(const char *path) {
  const char *args[] = { launch_exe, path, NULL };
  SDL_PropertiesID pr = SDL_CreateProperties();
  SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
  SDL_SetBooleanProperty(pr, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
  if (launch_cwd[0]) SDL_SetStringProperty(pr, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, launch_cwd);
  SDL_Process *np = SDL_CreateProcessWithProperties(pr);
  SDL_DestroyProperties(pr);
  if (np) SDL_DestroyProcess(np);
}
static bool reset_defaults(SDL_Window *win) {
  const SDL_MessageBoxButtonData buttons[] = {
    { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
    { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Reset" } };
  const SDL_MessageBoxData box = { SDL_MESSAGEBOX_WARNING, win, "Reset editor",
    "Unsaved changes in open files will be lost.\n"
    "Editor preferences and workspace will be restored.\n"
    "\nContinue?", 2, buttons, NULL };
  int which = 0;
  if (!SDL_ShowMessageBox(&box, &which) || which != 1) return false;
  remove(g_settings_path);
  if (g_project_dir[0]) {
    char p[1200];
    SDL_snprintf(p, sizeof p, "%s/.workspace.lua", g_project_dir); remove(p);
    SDL_snprintf(p, sizeof p, "%s/.lite_workspace.lua", g_project_dir); remove(p);
  }
  relaunch(true);                                  // the same command line
  return true;                                     // quit now, saving nothing
}

// moving a node in the game view (stopped or paused, the game view): LMB
// drag on it moves it, Alt+drag turns it around its middle, the wheel while
// dragging scales it; one undo level per drag (boot.lua: viewer_move_*)
static struct { bool on, moved; char path[256]; float cx, cy; } nmove;
static struct { bool on, moved, alt, add, toggle; float x, y, dx, dy; char path[256]; } lclick;   // (LMB down in the game view, stopped or paused: a pick on release, unless it was dragged)
static bool move_call(Viewer *V, const char *fn, int nargs, double a, double b, double c, double d) {
  lua_State *L = V->L;
  int base = lua_gettop(L);
  lua_getglobal(L, fn);
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (nargs == 1) lua_pushstring(L, nmove.path);
  if (nargs == 4) { lua_pushnumber(L, a); lua_pushnumber(L, b); lua_pushnumber(L, c); lua_pushnumber(L, d); }
  bool ok = false;
  if (lua_pcall(L, nargs + 1, 1, 0) != 0) ov_log(OV_ERROR, "move: %s", lua_tostring(L, -1));
  else ok = lua_toboolean(L, -1);
  lua_settop(L, base);
  return ok;
}
static bool move_start(Viewer *V, float gx, float gy, float ox, float oy) {   // (gx, gy: in the game area; ox, oy: its corner)
  if (!ed_editing(V) || V->standalone || V->world == LUA_NOREF) return false;
  const Pick *k = pick_at(gx, gy);
  if (!k) return false;
  SDL_strlcpy(nmove.path, k->via[0] ? k->via : k->path, sizeof nmove.path);
  if (!move_call(V, "viewer_move_begin", 1, 0, 0, 0, 0)) return false;
  nmove.on = true; nmove.moved = false;
  nmove.cx = ox + k->r.x + k->r.w / 2; nmove.cy = oy + k->r.y + k->r.h / 2;
  return true;
}
static void move_drag(Viewer *V, float x, float y, float dx, float dy, float z) {
  if ((SDL_GetModState() & SDL_KMOD_ALT) != 0) {   // turn: the angle the mouse went round its middle
    double a0 = atan2(y - dy - nmove.cy, x - dx - nmove.cx), a1 = atan2(y - nmove.cy, x - nmove.cx);
    double da = a1 - a0;
    if (da > SDL_PI_D) da -= 2 * SDL_PI_D; else if (da < -SDL_PI_D) da += 2 * SDL_PI_D;
    move_call(V, "viewer_move_by", 4, 0, 0, da, 1);
  } else {
    move_call(V, "viewer_move_by", 4, dx / z, dy / z, 0, 1);
    nmove.cx += dx; nmove.cy += dy;
  }
  nmove.moved = true;
}
static void select_node(Viewer *V, const char *path) {   // (a click in the game view: the tree and the properties show it; the keys stay the game view's)
  sel_clear(V);
  SDL_strlcpy(V->selected, path, sizeof V->selected);
  V->via[0] = 0; nsel_more = 0; V->reveal = true; V->info[0] = 0;
  world_status(V);
}
static void move_finish(Viewer *V) {
  nmove.on = false;
  if (move_call(V, "viewer_move_end", 0, 0, 0, 0, 0)) {   // moved: it's the selection now
    SDL_strlcpy(V->selected, nmove.path, sizeof V->selected);
    V->via[0] = 0; nsel_more = 0; V->reveal = true;
    world_status(V);
  }
}

// --help, -h, -?: every flag (docs/CMDLINE.md: the same, in more words)
static const char *HELP_TEXT =
  "replay [FILE] [FLAGS]\n"
  "\nRunning:\n"
  "  (no file)                    the project launcher: the games in games/ (arrows / enter, a gamepad, a click)\n"
  "  FILE                         a game: a .lua / .hurdy / .tl script, a world folder or a snapshot; another folder: the content browser; any other file: an asset, opened in its plugin\n"
  "  --stop                       start stopped, on the authored world (in the editor)\n"
  "  --standalone                 just the game: no editor, no tree\n"
  "  --editor                     the editor even in a shipped package (no .c files beside the exe)\n"
  "  --no-editor                  the viewer without Lite (the tree and the game only)\n"
  "  --game WxH                   the game area's size when the window opens (else the game's config/window.lua)\n"
  "  --tab PX                     the left tab's width\n"
  "  --fps N                      the frame limit while focused (0: none); also --fps-target\n"
  "  --gpu auto|off|vulkan|direct3d12|metal   the renderer on SDL_gpu (auto: when there's one; off: SDL's own)\n"
  "  --profile                    where each frame's time goes, in the window title (and on stderr)\n"
  "  --log                        write .output.txt beside the game (the default: the setting)\n"
  "  --no-log                     don't write .output.txt\n"
  "  -h, --help, -?               this list\n"
  "\nOnline:\n"
  "  --host [PORT]                host the game online (UDP; no port: the game's own, by its name)\n"
  "  --join ADDR[:PORT]           join the game that computer hosts (no port: the game's)\n"
  "  --join ROOM@INTRO[:PORT]     join through routers: the room an introducer knows\n"
  "  --via ROOM@INTRO[:PORT]      host through routers: known to that introducer as ROOM\n"
  "  --introducer [PORT]          introduce players behind routers (UDP; no port: its own, by name)\n"
  "\nHeadless and tests:\n"
  "  --headless                   no window: the world played, a summary printed, exit code 0 / 1 (for CI)\n"
  "  --ticks N                    with --headless: play N ticks (600 by default: 10 s)\n"
  "  --key \"KEY@F[-G]\"          hold KEY from frame / tick F (to G); up to 16\n"
  "  --type \"LUA@F\"             run a console line (the live world: w) at frame / tick F; up to 32\n"
  "  --lite \"LUA@F\"             run Lua inside Lite at frame F; up to 16\n"
  "  --events \"l X,Y@F ...\"     scripted mouse: l / r / m clicks, x / X press / release, m moves, w / W wheel\n"
  "  --frames N                   quit after N frames\n"
  "  --shot FILE.bmp              save a screenshot when quitting (60 frames when --frames isn't given)\n"
  "  --pick \"EVENTS\"            scripted clicks in the project launcher\n"
  "  --pick-shot FILE.bmp         a screenshot of the project launcher\n"
  "  --export-dir DIR             Export writes there without asking\n"
  "\nMore: docs/CMDLINE.md, docs/HELP.md\n";

static bool a_ok(int axis) { return axis >= 0 && axis < 6; }
// retina: the renderer's scale (points -> the display's pixels); sizes are in points
static float g_retina = 1;
// the game's mouse and analog pads (w.mouse, w.pads: viewer_input in boot.lua).
// A world that asks for the mouse (/config window = { mouse = true }) gets the
// buttons pressed on the game area while it plays (no camera drag then);
// window.cursor = false hides the pointer over it.
static bool g_game_mouse, g_game_nocursor, g_cursor_hidden, g_game_grab, g_grabbed;
static Uint32 g_game_buttons;                      // the buttons the game holds (SDL_BUTTON_MASK)
static float g_pad_axis[4][6];                     // pads 1..4: left x, y, right x, y, triggers (-1..1, 0..1)
static void game_input(Viewer *V, float mx, float my, SDL_FRect gv, bool edfocus, SDL_Window *win) {
  lua_State *L = V->L;
  if (V->world == LUA_NOREF) return;
  if (V->stopped || V->paused || g_detached) g_game_buttons = 0;  // (not playing, or detached: nothing held)
  float gx = mx - gv.x, gy = my - gv.y;
  bool inside = gx >= 0 && gy >= 0 && gx < gv.w && gy < gv.h && (V->standalone || !edfocus) && !g_detached;
  int vi = vp_at(gx, gy);                          // (its view: the one under it, else the first)
  if (vi < 0 || vi >= g_nvp) vi = 0;
  SDL_FRect vr = g_vp[vi];
  float z = V->zoom * g_vp_fit;
  if (z <= 0) z = 1;
  float wx = (gx - (vr.x + vr.w / 2.f)) / z + V->camx, wy = (gy - (vr.y + vr.h / 2.f)) / z + V->camy;
  lua_getglobal(L, "viewer_input");
  if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  lua_pushnumber(L, wx); lua_pushnumber(L, wy); lua_pushboolean(L, inside);
  lua_pushboolean(L, (g_game_buttons & SDL_BUTTON_LMASK) != 0);
  lua_pushboolean(L, (g_game_buttons & SDL_BUTTON_MMASK) != 0);
  lua_pushboolean(L, (g_game_buttons & SDL_BUTTON_RMASK) != 0);
  int npads = 0;
  SDL_JoystickID *ids = SDL_GetGamepads(&npads);
  SDL_free(ids);
  lua_createtable(L, npads, 0);
  for (int i = 0; i < npads && i < 4; i++) {
    lua_createtable(L, 0, 6);
    static const char *K[6] = { "lx", "ly", "rx", "ry", "lt", "rt" };
    for (int k = 0; k < 6; k++) {
      float v = g_pad_axis[i][k];
      if (k < 4 && v > -0.12f && v < 0.12f) v = 0;   // (a dead zone: a resting stick reads 0)
      lua_pushnumber(L, v); lua_setfield(L, -2, K[k]);
    }
    lua_rawseti(L, -2, i + 1);
  }
  lua_pushinteger(L, jobs_pending());              // (w.jobs: work still going on off the main thread)
  if (lua_pcall(L, 9, 3, 0) != 0) { lua_pop(L, 1); return; }
  g_game_mouse = lua_toboolean(L, -3);
  g_game_nocursor = lua_toboolean(L, -2);
  g_game_grab = lua_toboolean(L, -1);
  lua_pop(L, 3);
  // a standalone game steered by the mouse keeps the pointer in its window
  // while it has the focus (/config window.grab = false: not); never the editor
  bool grab = V->standalone && g_game_grab && (SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS);
  if (grab != g_grabbed) { g_grabbed = grab; SDL_SetWindowMouseGrab(win, grab); }
  lua_getglobal(L, "viewer_where");                // w.in_editor, w.is_retail (boot.lua)
  if (lua_isfunction(L, -1)) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
    lua_pushboolean(L, !V->standalone); lua_pushboolean(L, V->standalone);
    if (lua_pcall(L, 3, 0, 0) != 0) lua_pop(L, 1);
  } else lua_pop(L, 1);
  bool hide = g_game_nocursor && inside && !V->stopped && !V->paused && (SDL_GetWindowFlags(win) & SDL_WINDOW_MOUSE_FOCUS);
  if (hide != g_cursor_hidden) { g_cursor_hidden = hide; if (hide) SDL_HideCursor(); else SDL_ShowCursor(); }
}
// the keys the host keeps (viewer_keys_kept: /config keys = { fullscreen =, quit = })
static void keys_kept(Viewer *V, bool *fullscreen, bool *quit) {
  *fullscreen = *quit = true;
  lua_State *L = V->L;
  if (V->world == LUA_NOREF) return;
  lua_getglobal(L, "viewer_keys_kept");
  if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
  lua_rawgeti(L, LUA_REGISTRYINDEX, V->world);
  if (lua_pcall(L, 1, 2, 0) != 0) { lua_pop(L, 1); return; }
  *fullscreen = lua_toboolean(L, -2); *quit = lua_toboolean(L, -1);
  lua_pop(L, 2);
}
static bool is_fullscreen_key(const SDL_Event *e, bool standalone) {   // Alt+Enter; F11 too when standalone (the editor: F11 too, but a breakpoint's step comes first)
  if (e->type != SDL_EVENT_KEY_DOWN || e->key.repeat) return false;
  bool alt = (e->key.mod & SDL_KMOD_ALT) != 0;
  return (alt && (e->key.key == SDLK_RETURN || e->key.key == SDLK_KP_ENTER)) || (standalone && e->key.key == SDLK_F11 && !(e->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_SHIFT)));
}
static bool is_quit_key(const SDL_Event *e) {      // Cmd+Q (macOS), Alt+F4 (Windows, Linux)
  if (e->type != SDL_EVENT_KEY_DOWN || e->key.repeat) return false;
#ifdef __APPLE__
  return e->key.key == SDLK_Q && (e->key.mod & SDL_KMOD_GUI);
#else
  return e->key.key == SDLK_F4 && (e->key.mod & SDL_KMOD_ALT);
#endif
}
static void out_size(SDL_Renderer *r, int *w, int *h) {
  SDL_GetRenderOutputSize(r, w, h);
  *w = (int)(*w / g_retina); *h = (int)(*h / g_retina);
}
// replay --lua script.lua [args]: replay as a plain Lua interpreter (its Lua 5.5 and the standard libraries; no
// window, no SDL), as `lua script.lua args`: arg[0] the script, arg[-1] "--lua", arg[-2] replay. The main menu's
// Tests runs runtime/tests/run.lua this way (menus.h: tests_run), so testing needs nothing but replay.
static int lua_msgh(lua_State *L) {
  const char *m = lua_tostring(L, 1);
  luaL_traceback(L, L, m ? m : "(an error that isn't a string)", 1);
  return 1;
}
static int lua_script_main(int argc, char **argv) {
#if defined(_WIN32) && defined(_MSC_VER)
  // (a window program: popen's cmd.exe would open a console window per command. Run with no console (the editor's
  //  Tests: a hidden one's child), so take the parent's, hidden, or make one and hide it: the commands share it)
  if (!GetConsoleWindow() && !AttachConsole((unsigned long)-1)) {
    void *o = GetStdHandle((unsigned long)-11), *e = GetStdHandle((unsigned long)-12);
    if (AllocConsole()) {
      if (GetConsoleWindow()) ShowWindow(GetConsoleWindow(), 0);   // (SW_HIDE)
      SetStdHandle((unsigned long)-11, o); SetStdHandle((unsigned long)-12, e);   // (where our output went: kept)
    }
  }
#endif
  lua_State *L = luaL_newstate();
  if (!L) { fprintf(stderr, "replay --lua: no memory\n"); return 1; }
  luaL_openlibs(L);
  lua_createtable(L, argc, 2);
  for (int i = 0; i < argc; i++) { lua_pushstring(L, argv[i]); lua_rawseti(L, -2, i - 2); }
  lua_setglobal(L, "arg");
  lua_pushcfunction(L, lua_msgh);
  int rc = 0;
  if (luaL_loadfile(L, argv[2]) != LUA_OK) { fprintf(stderr, "replay --lua: %s\n", lua_tostring(L, -1)); rc = 1; }
  else {
    for (int i = 3; i < argc; i++) lua_pushstring(L, argv[i]);   // (and as ..., as lua.c does)
    if (lua_pcall(L, argc - 3, 0, 1) != LUA_OK) { fprintf(stderr, "replay --lua: %s\n", lua_tostring(L, -1)); rc = 1; }
  }
  fflush(stdout); fflush(stderr);
  lua_close(L);
  return rc;
}

int main(int argc, char **argv) {
#if defined(_WIN32) && defined(_MSC_VER)
  int out_r = std_redirected((unsigned long)-11), err_r = std_redirected((unsigned long)-12);   // (STD_OUTPUT_HANDLE, STD_ERROR_HANDLE)
  if (!(out_r && err_r) && AttachConsole((unsigned long)-1)) {   // (ATTACH_PARENT_PROCESS: started from a terminal: print there;
    FILE *f;                                       //  what's redirected stays where it goes: runtime/tests/run.lua reads it)
    if (!out_r) freopen_s(&f, "CONOUT$", "w", stdout);
    if (!err_r) freopen_s(&f, "CONOUT$", "w", stderr);
  }
#endif
  if (argc >= 3 && !strcmp(argv[1], "--lua")) return lua_script_main(argc, argv);
  g_argc = argc; g_argv = argv;
  Viewer V = { 0 };
  V.world = LUA_NOREF;
  V.panel = true;
  V.zoom = 1;
  V.tab_w = 216;                                   // tree tab, left
  V.speed = 1;
  V.blend = 0.75f;                                 // (the eye's value: preferences' blend, when they're read)
  V.af.st = -1;                                     // (the first state: no fade into it)
  V.fade = 0;
  V.edmode = 1;                                    // mixed
  int game_w = 640, game_h = 480;                  // game area, right of the tab
  bool game_arg = false;                           // (--game given: it wins over the world's screen)
  const char *path = NULL;                         // world to open (default: see below)
  bool want_standalone = false, want_editor = false, want_stopped = false, tab_arg = false;
  const char *shot = NULL;
  int frames = 0;
  bool use_editor = true;
  const char *events = NULL;                       // scripted clicks, for tests
  const char *keys[16]; int nkeys = 0;             // --key "F1@frame": key press, for tests
  const char *typed[32]; int ntyped = 0;           // --type "text@frame": console lines, for tests
  const char *pick_events = NULL, *pick_shot = NULL;   // --pick / --pick-shot: the picker, for tests
  const char *lites[16]; int nlites = 0;           // --lite "lua@frame": run in lite, for tests
  int headless = 0;                                // --headless [--ticks N]: no window, the world played N ticks (viewer_headless)
  const char *online_host = NULL, *online_join = NULL;   // --host [port] / --join addr[:port]: played online (players.lua)
  const char *online_via = NULL, *introducer = NULL;     // --via room@intro[:port] (a host through routers), --introducer [port] (nat.lua)
  int log_arg = -1;                                // --log 1, --no-log 0
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h") || !strcmp(argv[i], "-?") || !strcmp(argv[i], "/?")) {
      fputs(HELP_TEXT, stdout); fflush(stdout); return 0;
    }
    else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
    else if (!strcmp(argv[i], "--events") && i + 1 < argc) events = argv[++i];
    else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--type") && i + 1 < argc) { ++i; if (ntyped < 32) typed[ntyped++] = argv[i]; }   // (more: left out, never taken for the file)
    else if (!strcmp(argv[i], "--key") && i + 1 < argc && nkeys < 16) keys[nkeys++] = argv[++i];
    else if (!strcmp(argv[i], "--headless")) { if (!headless) headless = 600; }
    else if (!strcmp(argv[i], "--host")) online_host = (i + 1 < argc && atoi(argv[i + 1]) > 0) ? argv[++i] : "";   // ("": the game's own ports, by its name)
    else if (!strcmp(argv[i], "--join") && i + 1 < argc) online_join = argv[++i];
    else if (!strcmp(argv[i], "--via") && i + 1 < argc) { online_via = argv[++i]; if (!online_host) online_host = ""; }
    else if (!strcmp(argv[i], "--introducer")) introducer = (i + 1 < argc && atoi(argv[i + 1]) > 0) ? argv[++i] : "";
    else if (!strcmp(argv[i], "--ticks") && i + 1 < argc) { headless = atoi(argv[++i]); if (headless < 1) headless = 1; }
    else if (!strcmp(argv[i], "--pick") && i + 1 < argc) pick_events = argv[++i];
    else if (!strcmp(argv[i], "--lite") && i + 1 < argc && nlites < 16) lites[nlites++] = argv[++i];
    else if (!strcmp(argv[i], "--pick-shot") && i + 1 < argc) pick_shot = argv[++i];
    else if (!strcmp(argv[i], "--game") && i + 1 < argc) { sscanf(argv[++i], "%dx%d", &game_w, &game_h); game_arg = true; }
    else if (!strcmp(argv[i], "--tab") && i + 1 < argc) { V.tab_w = atoi(argv[++i]); tab_arg = true; }
    else if ((!strcmp(argv[i], "--fps") || !strcmp(argv[i], "--fps-target")) && i + 1 < argc)
      fps_limit_arg = (float)atof(argv[++i]);     // 0 = unlimited
    else if (!strcmp(argv[i], "--no-editor")) use_editor = false;
    else if (!strcmp(argv[i], "--standalone")) want_standalone = true;
    else if (!strcmp(argv[i], "--editor")) want_editor = true;
    else if (!strcmp(argv[i], "--stop") || !strcmp(argv[i], "--stopped")) want_stopped = true;   // (--stopped, --prof: their old names)
    else if (!strcmp(argv[i], "--profile") || !strcmp(argv[i], "--prof")) g_prof = true;
    else if (!strcmp(argv[i], "--log")) log_arg = 1;
    else if (!strcmp(argv[i], "--no-log")) log_arg = 0;
    else if (!strcmp(argv[i], "--gpu") && i + 1 < argc) SDL_strlcpy(g_gpu_arg, argv[++i], sizeof g_gpu_arg);
    else if (!strcmp(argv[i], "--export-dir") && i + 1 < argc) SDL_strlcpy(g_export_dir_arg, argv[++i], sizeof g_export_dir_arg);
    else path = argv[i];
  }
  if (shot && frames <= 0) frames = 60;
  g_no_dialogs = events != NULL || nlites > 0;      // (scripted tests: no questions that would wait for a person)
  editor_set_scripted(events != NULL || nlites > 0 || ntyped > 0 || nkeys > 0);   // (and no workspace: each starts clean, leaves nothing)
  if (game_w < 64) game_w = 64;
  if (game_h < 64) game_h = 64;
  if (V.tab_w < 80) V.tab_w = 80;
  char *cwd = SDL_GetCurrentDirectory();
  const char *base = SDL_GetBasePath();
  {                                                // our own exe, absolute (Alt+click on play)
    const char *a0 = argc > 0 && argv[0] ? argv[0] : "replay";
    const char *b = a0;
    for (const char *c = a0; *c; c++) if (*c == '/' || *c == '\\') b = c + 1;
    SDL_snprintf(launch_exe, sizeof launch_exe, "%s%s", base ? base : "", b);
    if (!exists(launch_exe)) {                     // (started as "replay": the file is replay.exe)
      char withexe[1100];
      SDL_snprintf(withexe, sizeof withexe, "%s.exe", launch_exe);
      if (exists(withexe)) SDL_strlcpy(launch_exe, withexe, sizeof launch_exe);
    }
    SDL_strlcpy(launch_cwd, cwd ? cwd : "", sizeof launch_cwd);
    char probe[1100];                              // Export: where runtime/ is (beside the exe, else the cwd)
    SDL_snprintf(probe, sizeof probe, "%sruntime/ecs.lua", base ? base : "");
    if (exists(probe) || !cwd) SDL_strlcpy(g_export_root, base ? base : "", sizeof g_export_root);
    else SDL_snprintf(g_export_root, sizeof g_export_root, "%s%s", cwd, cwd[0] && cwd[strlen(cwd) - 1] != '/' && cwd[strlen(cwd) - 1] != '\\' ? "/" : "");
  }

  // The exe's name picks the defaults, so a renamed copy is a game:
  // pong.exe opens pong/ (or pong.lua) next to it and uses pong.png as icon.
  char stem[256];
  {
    const char *a0 = argc > 0 && argv[0] ? argv[0] : "game";
    const char *b = a0;
    for (const char *c = a0; *c; c++) if (*c == '/' || *c == '\\') b = c + 1;
    SDL_strlcpy(stem, b, sizeof stem);
    char *dot = SDL_strrchr(stem, '.');
    if (dot && dot != stem) *dot = 0;               // pong.exe -> pong
  }
  SDL_snprintf(g_icon_path, sizeof g_icon_path, "%s%s.png", base ? base : "", stem);   // (the picker's window too)
  // The argument picks what opens:
  //   none                       the project launcher (games/*). (A renamed
  //                              copy, pong.exe, opens its game: shipping)
  //   a .lua, .hurdy, .tl or a folder a game: it runs
  //   a folder that's no game    the content browser (plugins/content) shows it,
  //                              no world (a game folder: systems/, objects/,
  //                              config/, data/ or order.lua in it)
  //   any other file             an asset: the plugin that takes its
  //                              extension opens it (plugins/<name>/files.lua),
  //                              in front; the world is the game it's in
  //                              (games/<name>/..., stopped), else none. No
  //                              plugin takes it: exit -1
  static char asset[1024], asset_game[1024];
  bool asset_only = false;                         // (an asset, in no game: no world)
  if (path) {
    SDL_PathInfo pi;
    size_t n = strlen(path);
    bool code = (n > 4 && !SDL_strcasecmp(path + n - 4, ".lua")) || (n > 6 && !SDL_strcasecmp(path + n - 6, ".hurdy"))
             || (n > 3 && !SDL_strcasecmp(path + n - 3, ".tl")) || (n > 3 && !SDL_strcasecmp(path + n - 3, ".c2"));   // (.c2: a game in C², docs/C_GAMES.md)
    if (SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY && !is_game_dir(path)) {
      char *a = absolute(path);                    // (a folder of files: browsed, as an asset is opened)
      SDL_strlcpy(asset, a ? a : path, sizeof asset);
      SDL_free(a);
      path = NULL;
      want_stopped = true;
      asset_only = true;
    } else if (!code && SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_FILE) {
      char pd[1100], plugin[256];
      plugins_dir(base, cwd, pd, sizeof pd);
      if (!asset_plugin(pd, path, plugin, sizeof plugin)) {
        fprintf(stderr, "%s: no plugin opens it (none of %s/*/files.lua lists its extension)\n", path, pd);
        return -1;
      }
      char *a = absolute(path);
      SDL_strlcpy(asset, a ? a : path, sizeof asset);
      SDL_free(a);
      path = NULL;
      want_stopped = true;                         // (editing an asset: its game doesn't run)
      SDL_strlcpy(asset_game, asset, sizeof asset_game);
      while (cut_last(asset_game)) {               // up one folder at a time: games/<name>?
        char parent[1024];
        SDL_strlcpy(parent, asset_game, sizeof parent);
        if (!cut_last(parent)) break;
        if (!SDL_strcasecmp(last_part(parent), "games")) { path = asset_game; break; }
      }
      asset_only = !path;
    }
  }
  char guess[1024];
  if (!path && !asset_only) {                      // <exe>/, <exe>.lua|.hurdy, games/<exe>/, games/<exe>.lua|.hurdy,
    static const char *where[] = { "", "games/" };  // else: the project picker (games/*)
    for (int i = 0; i < 2 && !path; i++) {
      SDL_snprintf(guess, sizeof guess, "%s%s%s", base ? base : "", where[i], stem);
      SDL_PathInfo pi;
      if (SDL_GetPathInfo(guess, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) path = guess;
      else for (int k = 0; k < 4 && !path; k++) {    // <exe>.lua, then <exe>.hurdy, <exe>.tl, <exe>.c2
        static const char *ext[] = { ".lua", ".hurdy", ".tl", ".c2" };
        SDL_snprintf(guess, sizeof guess, "%s%s%s%s", base ? base : "", where[i], stem, ext[k]);
        if (exists(guess)) path = guess;
      }
    }
    if (!path && pick_events) {                    // (the old launcher: its tests only, --pick)
      if (!pick_scan(base) && cwd && (!base || strcmp(cwd, base))) pick_scan(cwd);
      settings_path_init(base);
      settings_load();
      V.blend = settings_blend();
      path = pick_project(pick_events, pick_shot);
      if (!path) return 0;
      g_from_picker = true;
    } else if (!path) {                            // the home: the content browser on games/ (else the folder we're in)
      char home[1200] = "";
      const char *roots[2] = { cwd, base };
      for (int i = 0; i < 2 && !home[0]; i++) {
        if (!roots[i]) continue;
        SDL_snprintf(home, sizeof home, "%s%sgames", roots[i], roots[i][0] && roots[i][strlen(roots[i]) - 1] != '/' && roots[i][strlen(roots[i]) - 1] != '\\' ? "/" : "");
        SDL_PathInfo hp;
        if (!SDL_GetPathInfo(home, &hp) || hp.type != SDL_PATHTYPE_DIRECTORY) home[0] = 0;
      }
      if (!home[0]) SDL_strlcpy(home, cwd ? cwd : ".", sizeof home);
      char *a = absolute(home);
      SDL_strlcpy(asset, a ? a : home, sizeof asset);
      SDL_free(a);
      want_stopped = true;
      asset_only = true;
      g_home = true;
    }
  }
  // Shipping: with no .c sources next to the exe this is a packaged game, so
  // it runs standalone (--editor / --standalone override it).
  if (want_standalone) V.standalone = true;
  else if (!want_editor && base) {
    int nsrc = 0;
    char **src = SDL_GlobDirectory(base, "*.c", 0, &nsrc);
    SDL_free(src);
    if (nsrc == 0) V.standalone = true;
  }
  V.stopped = !V.standalone;                       // dev UI: start stopped, press play
  if (V.standalone) { use_editor = false; V.tab_w = 0; BAR_H = 0; V.paused = false; }
  g_tab_w = V.tab_w;
  V.path = asset_only ? SDL_strdup("") : absolute(path);   // ("": no world)

  // Lua (game world VM)
  lua_State *L = V.L = luaL_newstate();
  luaL_openlibs(L);
  {
    lua_getglobal(L, "package");                   // find runtime/ecs.lua in cwd or next to the exe
    lua_pushfstring(L, "%sruntime/?.lua;%sruntime/?/init.lua;%sruntime/?.lua;%sruntime/?/init.lua;%s?.lua;%s?.lua;",
                    cwd ? cwd : "./", cwd ? cwd : "./", base ? base : "", base ? base : "",
                    cwd ? cwd : "./", base ? base : "");   // runtime/?/init.lua: hurdyl
    lua_getfield(L, -2, "path");
    lua_concat(L, 2);
    lua_setfield(L, -2, "path");
    lua_pop(L, 1);
  }
  register_hostfs(L);
  editor_udp_register(L);                          // `udp`: real sockets (net.udp: hosting / joining a game online)
  sound_register(L);                               // host_sound: the game's sounds (runtime/sound.lua)
  {                                                // require "c2": editor/3rd/c2 here or beside the exe (its runtime/)
    char root[1100] = "";
    const char *at[2] = { cwd ? cwd : "./", base ? base : "" };
    for (int i = 0; i < 2 && !root[0]; i++) {
      char probe[1200];
      SDL_snprintf(probe, sizeof probe, "%seditor/3rd/c2/runtime/reflect.c2", at[i]);
      if (SDL_GetPathInfo(probe, NULL)) SDL_snprintf(root, sizeof root, "%seditor/3rd/c2", at[i]);
    }
    c2lua_register(L, root);
    c2lua_report = c2_reported;
  }
  lua_register(L, "host_fade", l_host_fade);       // (tests: the automatic fade)
  lua_register(L, "host_fatal", l_host_fatal);     // (tests: the error overlay)
  lua_register(L, "host_jobs", l_host_jobs);        // (jobs.h: how many off the main thread; host_jobs(true) waits for them: tests)
  luajobs_register(L);                              // (w:job: host_job, host_job_take)
  rows_register(L);                                 // (host_row: typed components, columns.h)
  comps_register(L);                                // (host_comps: a node's components, a proxy whose writes are seen)
  lua_register(L, "host_camera3d", l_host_camera3d);   // (tests: a 3D viewport's picture: render.h)
  lua_register(L, "host_pick", l_host_pick);
  lua_register(L, "host_retain2d", l_host_retain2d);   // (tests: the 2D walk's kept list: retain2d.h)
  lua_register(L, "host_pick3d", l_host_pick3d);       // (tests: a ray through a camera3d's picture)
  lua_register(L, "host_gizmo", l_host_gizmo);         // (tests: the transform gizmo: info, mode, press / drag / release)
  lua_register(L, "host_outline3d", l_host_outline3d); // (tests: a camera's selection outline, in pixels)           // (tests: what a right-click picks: picking.h)
  lua_register(L, "host_pose3d", l_host_pose3d);       // (tests: a skinned model's vertex, posed: render.h)
  lua_register(L, "host_mesh3d", l_host_mesh3d);       // (tests: a model as read: render.h, mesh3d.h)
  lua_register(L, "host_render3d", l_host_render3d);   // ("gpu" | "cpu": what draws 3D here)
  lua_register(L, "host_editor_text", l_host_editor_text);   // (the game's file as the editor has it: boot.lua's "code" event)
  lua_register(L, "host_window", l_host_window);   // (a game's window settings: full screen)
  fonts_register(L, &V);                           // host_text_size: w:text_size (TrueType text: render.h)
  lua_register(L, "viewer_abspath", l_abspath);    // (boot.lua: unsaved editor files, by absolute path)
  ov_register(L, !V.standalone);                   // `dd`: no-ops when standalone
  {                                                // the viewer's Lua side (runtime/boot.lua)
    char err[2048];
    if (!boot_load(L, cwd, base, err, sizeof err)) {
      fprintf(stderr, "viewer boot failed: %s\n", err);
      return 1;
    }
  }
  {                                                // /plugins: the folders of plugins/ (next to the exe, like games/; else here)
    char pd[1100];
    plugins_dir(base, cwd, pd, sizeof pd);
    lua_pushstring(L, pd);
    lua_setglobal(L, "viewer_plugins_dir");
    editor_set_plugins_dir(pd);                    // (lite loads their editor.lua: the same folders)
    help_find(base, cwd);
  }
  probe_init(&V);
  players_init(&V);
  load_world(&V);
  if (V.err[0]) fprintf(stderr, "%s\n", V.err);
  if (headless) {                                  // no window: the world played, the result printed, its exit code
    jobs_set_inline(true);                         // (no frame loop to put results in place: assets read at once)
    int code = 1;
    if (V.world != LUA_NOREF) {
      lua_getglobal(L, "viewer_headless");
      lua_rawgeti(L, LUA_REGISTRYINDEX, V.world);
      lua_pushinteger(L, headless);
      lua_newtable(L);
      for (int i = 0; i < nkeys; i++) { lua_pushstring(L, keys[i]); lua_rawseti(L, -2, i + 1); }
      lua_newtable(L);
      for (int i = 0; i < ntyped; i++) { lua_pushstring(L, typed[i]); lua_rawseti(L, -2, i + 1); }
      lua_newtable(L);
      if (online_host) { lua_pushinteger(L, atoi(online_host)); lua_setfield(L, -2, "host"); }
      if (online_join) { lua_pushstring(L, online_join); lua_setfield(L, -2, "join"); }
      if (online_via) { lua_pushstring(L, online_via); lua_setfield(L, -2, "via"); }
      if (introducer) { lua_pushinteger(L, atoi(introducer)); lua_setfield(L, -2, "introducer"); }
      if (lua_pcall(L, 5, 1, 0) != 0) fprintf(stderr, "headless: %s\n", lua_tostring(L, -1));
      else code = (int)lua_tointeger(L, -1);
    } else fprintf(stderr, "headless: no world\n");
    fflush(stdout);
    lua_close(L);
    return code;
  }

  // SDL: windowed and centered; client = tab + game
  // a click on an unfocused window must not be eaten by window activation
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
  SDL_SetHint(SDL_HINT_WINDOWS_CLOSE_ON_ALT_F4, "0");   // (Alt+F4: ours, so a game can take it: is_quit_key)
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
  if (!TTF_Init()) fprintf(stderr, "fonts (SDL3_ttf): %s\n", SDL_GetError());   // (without it: the 8 x 8 font only)
  SDL_Window *win = NULL;
  char title[256];                                  // "pong/" or "scene1.lua" -> "Pong", "Scene1"
  {
    const char *b = V.path;
    for (const char *c = V.path; *c; c++) if ((*c == '/' || *c == '\\') && c[1]) b = c + 1;
    SDL_strlcpy(title, b, sizeof title);
    size_t n = strlen(title);
    while (n && (title[n - 1] == '/' || title[n - 1] == '\\')) title[--n] = 0;
    if (n > 4 && !strcmp(title + n - 4, ".lua")) title[n - 4] = 0;
    else if (n > 6 && !strcmp(title + n - 6, ".hurdy")) title[n - 6] = 0;
    else if (n > 3 && (!strcmp(title + n - 3, ".tl") || !strcmp(title + n - 3, ".c2"))) title[n - 3] = 0;
    title[0] = (char)SDL_toupper((unsigned char)title[0]);
    if (!title[0]) SDL_strlcpy(title, "Replay", sizeof title);
  }
  if (V.world != LUA_NOREF) {                      // the world's own size and title: /config's window
    lua_rawgeti(L, LUA_REGISTRYINDEX, V.world);      // = { w =, h =, title = } (config/window.lua), else
    int wt = lua_gettop(L);                          // the root's screen = { w =, h = } (screen.lua)
    lua_getfield(L, wt, "nodes");
    if (lua_istable(L, -1)) lua_getfield(L, -1, "/config"); else lua_pushnil(L);
    if (lua_istable(L, -1)) lua_getfield(L, -1, "c"); else lua_pushnil(L);
    if (lua_istable(L, -1)) lua_getfield(L, -1, "window"); else lua_pushnil(L);
    if (!lua_istable(L, -1)) {
      lua_pop(L, 1);
      lua_getfield(L, wt, "root");
      if (lua_istable(L, -1)) lua_getfield(L, -1, "c"); else lua_pushnil(L);
      if (lua_istable(L, -1)) lua_getfield(L, -1, "screen"); else lua_pushnil(L);
    }
    if (lua_istable(L, -1)) {
      int t = lua_gettop(L);
      int sw = (int)fnum(L, t, "w", game_w), sh = (int)fnum(L, t, "h", game_h);
      if (!game_arg && sw >= 64 && sh >= 64 && sw <= 8192 && sh <= 8192) { game_w = sw; game_h = sh; }
      lua_getfield(L, t, "title");
      if (lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0]) SDL_strlcpy(title, lua_tostring(L, -1), sizeof title);
      lua_pop(L, 1);
    }
    lua_settop(L, wt - 1);
  }
  if (shot) printf("window \"%s\"%s: %s\n", title, V.standalone ? " (standalone)" : "", V.path);
  bool retina = false;                             // the display's own pixels (Retina); .preferences.lua retina = false: off
  settings_path_init(base); settings_load(); retina = g_settings.retina != 0; audio_set_volume(settings_volume());   // (the game alone too: sharp on a Retina display)
  const char *force = SDL_getenv("REPLAY_SCALE");   // (test hook: a window of N times the pixels, as a Retina shows it)
  float fk = force ? (float)SDL_atof(force) : 1;
  if (fk < 1) fk = 1;
  g_interactive = !shot && !frames && !g_no_dialogs && !game_arg && !V.standalone && ntyped == 0 && nkeys == 0;
  SDL_Rect wr = { 0, 0, 0, 0 };                    // a person's run: where its workspace last saw the window, else 75%
  if (g_interactive) window_place(V.isdir ? V.path : (cwd ? cwd : "."), &wr);   //  of the main display's work area
  win = SDL_CreateWindow(title, wr.w ? wr.w : (int)((V.tab_w + game_w) * fk), wr.h ? wr.h : (int)((game_h + BAR_H) * fk),
                         SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | (retina ? SDL_WINDOW_HIGH_PIXEL_DENSITY : 0));
  if (win) apply_window_icon(win);                 // (before it's shown: Windows' taskbar keeps the icon the window had when it first showed)
  V.ren = win ? gpu_create_renderer(win) : NULL;   // (editor/gpu.h: on SDL_gpu when there's one)
  if (!win || !V.ren) {
    fprintf(stderr, "%s\n", SDL_GetError());
    return 1;
  }
  if (shot) printf("renderer: %s (gpu: %s)\n", SDL_GetRendererName(V.ren), gpu_driver());
  SDL_SetWindowMinimumSize(win, V.standalone ? 160 : V.tab_w + 360, 160 + BAR_H);
  g_mwin = win;                                    // (host_window: the game's full screen, the editor's or alone)
  if (wr.w) { SDL_SetWindowPosition(win, wr.x, wr.y); g_win_rect = wr; }   // (placed while hidden: shown once, where it belongs)
  else SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  if (!V.standalone && !shot && settings_fullscreen()) SDL_SetWindowFullscreen(win, true);   // (.preferences.lua fullscreen: Editor > Full screen;
                                                   //  Alt+Enter: back to that window, placed and sized as above)
  SDL_ShowWindow(win);                             // (shown before its density is asked: a hidden one may not know its display yet)
  if (retina || force) {                            // drawn in points at the display's density; lite at its pixels
    float d = force ? fk : SDL_GetWindowPixelDensity(win);
    if (d > 1.01f) { SDL_SetRenderScale(V.ren, d, d); editor_set_scale(d); g_retina = d; }
  }
  SDL_RaiseWindow(win);                            // take focus from the launching terminal
  apply_window_icon(win);                          // window icon: <exe name>.png next to the exe (again, shown)
  SDL_SetRenderDrawBlendMode(V.ren, SDL_BLENDMODE_BLEND);
  SDL_SetRenderVSync(V.ren, 0);                    // no vsync lock: our own limiter below
  update_fps_limit(win);
  Uint64 frame_deadline = SDL_GetTicksNS();

  int w = 0, h = 0;                                // window, then the game area inside it
  out_size(V.ren, &w, &h);
  SDL_FRect gv = { (float)V.tab_w, 0, (float)(w - V.tab_w), (float)(h - BAR_H) };
  SDL_FRect lv = gv;                               // lite's pane (the game area, unless the game is docked in a tab of it: then gv is that tab)

  // lite editor, behind the game area. It opens the world folder, or the cwd.
  bool edfocus = false;
  g_edfocus_p = &edfocus;                          // (editor/side.h: opening a source from the tab shows the editor)
  if (use_editor) {
    char *datadir = NULL;
    SDL_asprintf(&datadir, "%seditor/3rd/lite", base ? base : "");
    char probe[1024];
    SDL_snprintf(probe, sizeof probe, "%s/data/core/init.lua", datadir);
    if (!exists(probe)) { SDL_free(datadir); SDL_asprintf(&datadir, "%seditor/3rd/lite", cwd ? cwd : ""); }
    char *project = SDL_strdup(V.isdir ? V.path : (cwd ? cwd : "."));
    SDL_strlcpy(g_project_dir, project, sizeof g_project_dir);   // (Reset editor: its workspace)
    size_t n = strlen(project);                   // stat() dislikes a trailing separator
    while (n > 1 && (project[n - 1] == '/' || project[n - 1] == '\\') && project[n - 2] != ':')
      project[--n] = 0;
    {                                              // .output.txt in the project: this run's messages
      char lp[1200];
      SDL_snprintf(lp, sizeof lp, "%s/.output.txt", project);
      ov_log_open(lp);
    }
    { int ow = 0, oh = 0; out_size(V.ren, &ow, &oh); editor_viewport((int)gv.x, (int)gv.y, (int)gv.w, (int)gv.h, ow, oh); }
    editor_set_host_call(host_call);               // (lite's menus answer here: menus.h)
    g_mv = &V; g_mwin = win; g_fv = &V;
    editor_set_probe(probe_get);
    editor_set_probe_eval(probe_eval);
    editor_set_breaks(probe_break_set, probe_break_where);   // (host_break_set / host_break_where in lite)
    editor_set_world_file(probe_world_file);       // (host_world_file: the main script; its breakpoints stop at Play)
    editor_set_view3d(lite3d_request, lite3d_info, lite3d_pixel);  // (host_view3d, host_model_info: the model viewer)
    editor_set_model_thumb(lite3d_thumb);           // (host_model_thumb: the tree's /assets pictures of models)
    editor_set_break_step(probe_break_step);       // (host_break_step: F5 / F10 / F11 / shift+F11)                   // (host_probe in lite: the graph asks what ran)
    if (editor_init(win, V.ren, datadir, project)) {
      side_init();                                 // (the tab's host functions: editor/side.h)
      ov_replay(editor_log);                       // lite's log gets what came before it, then all the rest
      ov.forward = editor_log;
      edfocus = false;                             // view_rules picks the view (stopped: mixed)
      editor_focus(false);
      settings_path_init(base);                    // the command line, then .preferences.lua, else hidden
      settings_load();
      if (!tab_arg && g_settings.tab_width != SET_NONE) {   // the tab's width, as it was left (--tab wins)
        V.tab_w = g_tab_w = tab_width_fit(g_settings.tab_width, w);
        SDL_SetWindowMinimumSize(win, V.tab_w + 360, 160 + BAR_H);
      }
      editor_boot_log(log_arg >= 0 ? log_arg : g_settings.log_window);
      update_fps_limit(win);                       // (the menu's FPS)
      if (settings_confirm_close()) editor_exec("require('core.config').confirm_close_unsaved = true");
      if (g_settings.theme >= 0) settings_apply_theme();   // (unset: lite's own, as it started)
      settings_apply_text();                       // (the text editor's settings: Code > Text editor > Settings)
      if (g_settings.tab_font != SET_NONE) editor_ui_font(g_settings.tab_font);   // (the tab's font size, CTRL+wheel)
      // a project opened for the first time (no lite workspace saved there
      // yet): lite starts on its root file, the world script or the folder's
      // outermost .lua. Later sessions get the tabs lite saved.
      char ws[1200], ws_old[1200];                 // (.lite_workspace.lua: its old name, still read once)
      SDL_snprintf(ws, sizeof ws, "%s/.workspace.lua", project);
      SDL_snprintf(ws_old, sizeof ws_old, "%s/.lite_workspace.lua", project);
      // A file given on the command line always opens (in front of the
      // restored tabs); a folder world opens its root file when there's no
      // workspace yet, or one with no tabs in it, or the world didn't load.
      if (!V.isdir || !ws_has_tabs(ws, ws_old) || V.err[0]) {
        char root[1024];
        int eline = 0;                             // it didn't load: at the line the error names (else: where it was)
        const char *bn = V.path;                   // (by its name: Lua shortens long paths to ...tail)
        for (const char *c = V.path; *c; c++) if (*c == '/' || *c == '\\') bn = c + 1;
        const char *at = V.err[0] && !V.isdir && *bn ? strstr(V.err, bn) : NULL;
        if (at && at[strlen(bn)] == ':') eline = atoi(at + strlen(bn) + 1);
        if (!V.isdir) editor_open_later_at(V.path, eline);
        else if (find_root_lua(project, root, sizeof root)) editor_open_later(root);   // (relative: lite works in the folder)
      }
      if (asset[0]) editor_open_later(asset);      // (an asset given: in front)
    } else {
      SDL_snprintf(V.err, sizeof V.err, "%s", editor_error());
      fprintf(stderr, "%s\n", V.err);
    }
    SDL_free(project);
    SDL_free(datadir);
  }

  SDL_Texture *layer = NULL;                       // the game, drawn over the editor
  int layer_w = 0, layer_h = 0;

  Uint64 last = SDL_GetTicksNS(), fps_t = last;
  double reload_t = 0;
  int fps = 0, fps_n = 0;
  bool running = true, dragging = false;
  int lite_refresh[2] = { 0, 0 };                  // frames at which lite repaints whole again (a window change)
  int swallow_up = 0;                              // button whose release belongs to an inspect click
  Uint32 ed_held = 0;                              // buttons pressed into the editor: their release goes there too
  int alt_pending = 0;                             // --events "a..." = Alt+right-click
  int ctrl_pending = 0;                            // --events "c..." = Ctrl+left-click
  bool bar_drag = false;                           // dragging the timeline playhead
  bool edge_drag = false;                          // dragging the tab's right edge (its width)
  Uint64 esc_t0 = 0;                               // ESC held since (0 = not held)
  bool esc_long = false;                           // this press already went to the game
  bool esc_game = false;                           // this press: the game takes a short one (its menu); a long one: the ESC menu
  float mx = 0, my = 0;                            // last mouse position, render pixels
  Uint64 mouse_still = 0;                          // when the mouse last moved or clicked

  // start playing, in the game view (--stop: start on the authored world)
  if (!V.standalone && !want_stopped && V.world != LUA_NOREF) session_start(&V);
  if (online_host || online_join) {               // --host / --join: the power button on (online), playing now: online now
    int top = lua_gettop(L);
    lua_getglobal(L, "viewer_online_set");
    lua_pushboolean(L, 1);
    lua_pushstring(L, online_host ? "host" : "join");
    lua_pushstring(L, online_host ? online_host : online_join);
    if (online_via) lua_pushstring(L, online_via); else lua_pushnil(L);
    if (lua_pcall(L, 4, 0, 0) != 0) ov_log(OV_ERROR, "online: %s", lua_tostring(L, -1));
    lua_settop(L, top);
    if (!V.stopped) { online_begin(&V); if (V.err[0]) ov_log(OV_ERROR, "%s", V.err); }
  }
  if (introducer) {                               // --introducer: players behind routers meet here (nat.lua)
    int top = lua_gettop(L);
    lua_getglobal(L, "viewer_introducer");
    lua_pushinteger(L, atoi(introducer));
    if (lua_pcall(L, 1, 2, 0) != 0) ov_log(OV_ERROR, "introducer: %s", lua_tostring(L, -1));
    else if (!lua_toboolean(L, -2)) ov_log(OV_ERROR, "introducer: %s", lua_tostring(L, -1));
    lua_settop(L, top);
  }
  bool was_stopped = V.stopped;
  while (running) {
    ui_begin();                                    // lite's font and theme, for the tab, tooltips, the bar (ui.h)
    view_rules(&V, &edfocus, &was_stopped);        // which views are allowed now (see view_rules)
    audio_update(!V.standalone && (V.paused || V.stopped));   // (the game's sounds pause with it; the music's fades)
    launch_poll(&V, win);                          // the standalone copy has exited: come back
    if (g_want_join) {                             // the power menu's Join...: the console, join("|")
      g_want_join = false;
      con_focus(win, true, edfocus);
      le_set(&con.e, "join(\"\")");
      con.e.cur = con.e.len - 2;
      if (con_lite) editor_prompt("set", con.e.s, (float)con.e.cur, 0, 0);   // (lite types it: the caret between the quotes)
    }
    export_poll(&V, win);                          // Export: a folder picked? copy, then say how it went
    // --events "r640,400@10 l20,40@30 w520,240@5": right/left click, or
    // wheel up (w) / down (W), at x,y (window units, like real mouse
    // events) on frame N. Also: a = Alt+right-click, c = Ctrl+left-click,
    // d / m / u = left down / mouse move / left up (drags), e / E = ESC down / up,
    // k / K = a key down / up (x = its keycode; x,1: the function key Fx), x / X = right down / up
    for (const char *ev = events; ev && *ev; ) {
      char b; float x, y; int f, used = 0;
      if (sscanf(ev, " %c%f,%f@%d%n", &b, &x, &y, &f, &used) != 4) break;
      ev += used;
      if (f != V.frame) continue;
      SDL_Event c = { 0 };
      c.button.windowID = SDL_GetWindowID(win);    // like real events (needed for coord conversion)
      if (b == 'e' || b == 'E') {                  // ESC down / up (x,y ignored)
        c.type = b == 'e' ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        c.key.key = SDLK_ESCAPE;
        c.key.down = b == 'e';
        SDL_PushEvent(&c);
        continue;
      }
      if (b == 'k' || b == 'K') {                  // a key down / up: x = its code (e.g. 119 = w)
        c.type = b == 'k' ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        c.key.key = y > 0 ? (SDL_Keycode)(SDLK_F1 + (int)x - 1) : (SDL_Keycode)x;   // (y = 1: F<x>)
        c.key.down = b == 'k';
        SDL_PushEvent(&c);
        continue;
      }
      if (b == 'w' || b == 'W') {                  // wheel up / down at x,y
        c.type = SDL_EVENT_MOUSE_WHEEL;
        c.wheel.windowID = SDL_GetWindowID(win);
        c.wheel.y = b == 'w' ? 1.f : -1.f;
        c.wheel.mouse_x = x; c.wheel.mouse_y = y;
        SDL_PushEvent(&c);
        continue;
      }
      if (b == 'x' || b == 'X') {                  // right down / up, apart (x = down, X = up)
        c.type = b == 'x' ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        c.button.button = SDL_BUTTON_RIGHT; c.button.down = b == 'x';
        c.button.x = x; c.button.y = y; c.button.clicks = 1;
        SDL_PushEvent(&c);
        continue;
      }
      if (b == 'd' || b == 'u' || b == 'm') {      // left down / up / mouse move, apart
        if (b == 'm') {
          c.type = SDL_EVENT_MOUSE_MOTION;
          c.motion.windowID = SDL_GetWindowID(win);
          static float lmx, lmy;                   // relative motion too, like a real mouse
          c.motion.x = x; c.motion.y = y;
          c.motion.xrel = x - lmx; c.motion.yrel = y - lmy;
          lmx = x; lmy = y;
        } else {
          c.type = b == 'd' ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
          c.button.button = SDL_BUTTON_LEFT; c.button.down = b == 'd';
          c.button.x = x; c.button.y = y; c.button.clicks = 1;
        }
        SDL_PushEvent(&c);
        continue;
      }
      if (b == 'c') { ctrl_pending++; b = 'l'; }     // Ctrl+left-click
      if (b == 'a') alt_pending++;                  // Alt+right-click
      c.button.button = (b == 'r' || b == 'a') ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
      c.button.x = x; c.button.y = y; c.button.clicks = 1; c.button.down = true;
      c.type = SDL_EVENT_MOUSE_BUTTON_DOWN; SDL_PushEvent(&c);
      c.button.down = false;
      c.type = SDL_EVENT_MOUSE_BUTTON_UP; SDL_PushEvent(&c);
    }

    // --type "w:node('/scene/box').c.spin = 5@40": at frame N, type the text
    // into the console (focusing it) and press Enter
    for (int i = 0; i < ntyped; i++) {
      const char *at = strrchr(typed[i], '@');
      if (!at || atoi(at + 1) != V.frame) continue;
      static char tbuf[32][512];
      SDL_snprintf(tbuf[i], sizeof tbuf[i], "%.*s", (int)(at - typed[i]), typed[i]);
      if (g_fatal.on) { le_set(&con.e, tbuf[i]); con_run(&V); continue; }   // (the error overlay up: no keys reach the console; the line runs as typed)
      if (!g_side_focus && !g_menu_open) con_focus(win, true, edfocus);   // else: it types the value (or a menu's search, the tree filter's)
      SDL_Event c = { 0 };
      c.type = SDL_EVENT_TEXT_INPUT; c.text.windowID = SDL_GetWindowID(win); c.text.text = tbuf[i];
      SDL_PushEvent(&c);
      if (g_menu_open) continue;                   // (a menu: it only filters; --key Return picks)
      SDL_Event k = { 0 };
      k.type = SDL_EVENT_KEY_DOWN; k.key.windowID = c.text.windowID; k.key.key = SDLK_RETURN; k.key.down = true;
      SDL_PushEvent(&k);
    }

    for (int i = 0; i < nlites; i++) {             // --lite "core.log('hi')@30": Lua inside lite
      const char *at = lites[i] ? strrchr(lites[i], '@') : NULL;
      if (!at || atoi(at + 1) != V.frame) continue;
      char *code = SDL_strndup(lites[i], (size_t)(at - lites[i]));
      lites[i] = NULL;                             // (once: a world loaded again counts its frames from 0 again)
      editor_exec(code);
      SDL_free(code);
    }

    for (int i = 0; i < nkeys; i++) {              // --key "F1@30": press + release
      const char *at = strrchr(keys[i], '@');
      if (!at || atoi(at + 1) != V.frame) continue;
      char kn[64];
      SDL_snprintf(kn, sizeof kn, "%.*s", (int)(at - keys[i]), keys[i]);
      SDL_Event k = { 0 };
      k.key.windowID = SDL_GetWindowID(win);
      SDL_Keycode held[2];                         // ("ctrl+z@30", "shift+home@30", "ctrl+shift+left@30": the modifiers pressed
      int nheld = 0;                               //  around it too, as a keyboard does: lite counts them by their keys)
      for (;;) {
        if (!SDL_strncasecmp(kn, "ctrl+", 5)) { k.key.mod |= SDL_KMOD_LCTRL; held[nheld++] = SDLK_LCTRL; SDL_memmove(kn, kn + 5, strlen(kn + 5) + 1); }
        else if (!SDL_strncasecmp(kn, "shift+", 6)) { k.key.mod |= SDL_KMOD_LSHIFT; held[nheld++] = SDLK_LSHIFT; SDL_memmove(kn, kn + 6, strlen(kn + 6) + 1); }
        else break;
        if (nheld == 2) break;
      }
      SDL_Event mk = k;
      for (int m = 0; m < nheld; m++) { mk.type = SDL_EVENT_KEY_DOWN; mk.key.down = true; mk.key.key = held[m]; SDL_PushEvent(&mk); }
      k.key.key = SDL_GetKeyFromName(kn);
      k.type = SDL_EVENT_KEY_DOWN; k.key.down = true; SDL_PushEvent(&k);
      k.type = SDL_EVENT_KEY_UP; k.key.down = false; SDL_PushEvent(&k);
      for (int m = nheld - 1; m >= 0; m--) { mk.type = SDL_EVENT_KEY_UP; mk.key.down = false; mk.key.key = held[m]; mk.key.mod = 0; SDL_PushEvent(&mk); }
    }

    SDL_Event e;
    for (int k = 0; k < 2; k++)                    // (a window change's later repaints: see below)
      if (lite_refresh[k] && V.frame >= lite_refresh[k]) { lite_refresh[k] = 0; editor_render_reset(false); }
    while (SDL_PollEvent(&e)) {
      if (V.keys_game && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.y >= TOOLS_H && e.button.y < h - BAR_H &&
          (V.edmode == 1 || e.button.x < V.tab_w)) {   // (mixed: a click in the editor or the tab takes the keys back from the game)
        V.keys_game = false;
        release_game_keys(&V);
      }
      if (e.type == SDL_EVENT_RENDER_TARGETS_RESET || e.type == SDL_EVENT_RENDER_DEVICE_RESET ||
          e.type == SDL_EVENT_WINDOW_EXPOSED) {    // the GPU lost what textures held: lite's image whole again (editor/editor.c)
        editor_render_reset(e.type == SDL_EVENT_RENDER_DEVICE_RESET);
        if (e.type == SDL_EVENT_RENDER_DEVICE_RESET) { tex_reset(); ttf_reset(); }   // (the game's images: read again)
      }
      // the window maximized / restored / resized / shown, or moved to
      // another display: lite repaints whole and sends it all, now and
      // again a few frames and ~1/4 s later (Windows can drop a texture's
      // contents after the event: the text editor, the only part not
      // redrawn every frame, then kept old pixels)
      if (e.type == SDL_EVENT_WINDOW_MAXIMIZED || e.type == SDL_EVENT_WINDOW_RESTORED ||
          e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
          e.type == SDL_EVENT_WINDOW_SHOWN || e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
          e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
        editor_render_reset(false);
        lite_refresh[0] = V.frame + 3;
        lite_refresh[1] = V.frame + 15;
      }
      SDL_Event raw = e;                           // before conversion, for the click log
      bool isbtn = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP;
      // Mouse events arrive in window units; we draw and pick in render
      // pixels. They differ with Windows display scaling (e.g. 150%), so
      // convert first: everything below (picking, tab, lite) sees pixels.
      SDL_ConvertEventToRenderCoordinates(V.ren, &e);
      bool ed = editor_running();
      bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      int zone0 = tip_zone(&V, w, h, mx, my);      // (what a tooltip shown is for, before this event)
      if (fly3d.held) ;                            // (flying: the cursor is hidden and stays where RMB went down; nothing under it lights or takes clicks)
      else if (down || e.type == SDL_EVENT_MOUSE_BUTTON_UP) { mx = e.button.x; my = e.button.y; }
      else if (e.type == SDL_EVENT_MOUSE_MOTION) { mx = e.motion.x; my = e.motion.y; }
      else if (e.type == SDL_EVENT_MOUSE_WHEEL) { mx = e.wheel.mouse_x; my = e.wheel.mouse_y; }
      if (fatal_event(&V, &e, mx, my)) continue;   // (the error overlay: modal, every input is its: editor/fatal.h)
      // dragging the timeline's playhead: X alone counts, wherever the mouse is (over the game, lite, the
      // tab, out of the window), until the button is let go
      if (bar_drag && e.type == SDL_EVENT_MOUSE_MOTION) { seek(&V, bar_time_at(&V, w, h, mx)); continue; }
      if (bar_drag && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) { bar_drag = false; dragging = false; continue; }
      // a menu open (lite draws every popup: menus.h): it has the mouse and the
      // keys until it closes (a click outside it closes it, and goes no further)
      if (ed && g_menu_open && (e.type == SDL_EVENT_MOUSE_MOTION || down || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                                e.type == SDL_EVENT_MOUSE_WHEEL || e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP ||
                                e.type == SDL_EVENT_TEXT_INPUT)) {
        if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.key == SDLK_ESCAPE && (e.key.repeat || e.type == SDL_EVENT_KEY_UP)) {
          if (e.type == SDL_EVENT_KEY_UP) esc_t0 = 0;
          continue;                                // (ESC still held from opening it, its repeats: not "close": a new press closes it)
        }
        if (down) ed_held |= SDL_BUTTON_MASK(e.button.button);
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) ed_held &= ~SDL_BUTTON_MASK(e.button.button);
        if (e.type == SDL_EVENT_MOUSE_MOTION && SDL_GetCursor() != SDL_GetDefaultCursor()) SDL_SetCursor(SDL_GetDefaultCursor());
        editor_event(&e);
        mouse_still = SDL_GetTicks();
        continue;
      }
      // the Lua prompt pressed (typed in lite): the drag selects, wherever the mouse goes
      if (con_drag && e.type == SDL_EVENT_MOUSE_MOTION) { editor_prompt("mouse", "moved", mx, my, 0); continue; }
      if (con_drag && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
        editor_prompt("mouse", "released", mx, my, 0);
        con_drag = false;
        continue;
      }
      // the left tab (lite draws it: editor/side.h, plugins/sidetab.lua): the
      // mouse there is lite's (a press there is released there, wherever the
      // mouse is then), and the keyboard while it types (a value, the filter)
      if (ed && !V.standalone) {
        bool in_side = mx >= 0 && mx < V.tab_w - 3 && my > TOOLS_H && my < h - BAR_H &&
                       !edge_drag && !tab_edge_at(h - BAR_H, mx, my, V.tab_w);   // (the tab's edge, or dragging it: ours)
        static Uint32 side_held;
        static bool side_in;
        bool mouse = e.type == SDL_EVENT_MOUSE_MOTION || down || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL;
        bool held_up = e.type == SDL_EVENT_MOUSE_BUTTON_UP && (side_held & SDL_BUTTON_MASK(e.button.button));
        if (down && !in_side && g_side_focus) editor_side_blur();   // (a click elsewhere: the value typed is kept)
        if (mouse && ((in_side && e.type != SDL_EVENT_MOUSE_BUTTON_UP) || held_up || (side_held && e.type == SDL_EVENT_MOUSE_MOTION))) {
          if (down) {
            side_held |= SDL_BUTTON_MASK(e.button.button);
            if (con.focus) con_focus(win, false, edfocus);
            if (e.button.button == SDL_BUTTON_LEFT && ctrl_pending > 0) { ctrl_pending--; g_ctrl_pending++; }   // (--events "c...")
          }
          if (held_up) side_held &= ~SDL_BUTTON_MASK(e.button.button);
          editor_mods(SDL_GetModState());
          editor_event(&e);
          side_in = in_side;
          if (e.type == SDL_EVENT_MOUSE_MOTION) {
            g_edge_hot = false;
            if (SDL_GetTicks() - mouse_still > 0) mouse_still = SDL_GetTicks();
          }
          continue;
        }
        if (e.type == SDL_EVENT_MOUSE_MOTION && side_in) {   // out of it: its hovers end
          side_in = false;
          SDL_Event away = e;
          away.motion.x = away.motion.y = -100000.f;
          editor_event(&away);
        }
        if (g_side_focus && (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP ||
                             e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_TEXT_EDITING)) {
          editor_event(&e);
          continue;
        }
      }
      if (e.type == SDL_EVENT_MOUSE_MOTION) {      // the view under the mouse gets the keyboard (Players)
        int vp = vp_at(mx - gv.x, my - gv.y);
        if (vp > 0) g_key_player = vp;
      }
      if (e.type == SDL_EVENT_MOUSE_MOTION && ed) {   // the mouse left lite's area (the tab, the bar): it hears so once,
        static bool ed_in = false;                     // and its hovers end (a tab's tooltip, a highlighted button)
        bool in = mx >= lv.x && mx < lv.x + lv.w && my >= lv.y && my < lv.y + lv.h;
        if (ed_in && !in && !ed_held) {
          SDL_Event away = e;
          away.motion.x = away.motion.y = -100000.f;
          editor_event(&away);
        }
        ed_in = in;
      }
      bool in_tab = mx < V.tab_w;
      bool tip_on = SDL_GetTicks() - mouse_still >= TIP_DELAY_MS;   // a tooltip shown: moving within what it's for keeps it
      bool same_zone = e.type == SDL_EVENT_MOUSE_MOTION && tip_on && zone0 >= 0 && tip_zone(&V, w, h, mx, my) == zone0;
      if ((e.type == SDL_EVENT_MOUSE_MOTION && !same_zone) || down || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
        mouse_still = SDL_GetTicks();                // moving away or clicking hides tooltips (the wheel doesn't: a tooltip stays while hovering)
      ov_input_event(&e);                          // overlay: shows what is pressed
      // gamepads are always the game's (any view, wherever the mouse is):
      // buttons reach it like keys, "pad a", "pad dpup"... (as the overlay
      // names them); the left stick as keys too, "pad left" / "right" / "up" /
      // "down" (past half way), and the triggers, "pad lt" / "pad rt".
      // (Analog values: no game API for them yet.)
      if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
          e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        SDL_JoystickID which = e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION ? e.gaxis.which : e.gbutton.which;
        int pads = 0, pad = 0;                     // pad N is player N (one player: every pad is theirs)
        SDL_JoystickID *ids = SDL_GetGamepads(&pads);
        for (int i = 0; ids && i < pads; i++) if (ids[i] == which) pad = i;
        SDL_free(ids);
        int pl = players_now(&V) == 1 ? 1 : pad + 1;   // (out of the game: nobody's)
        if (e.type != SDL_EVENT_GAMEPAD_AXIS_MOTION) {
          char pn[64];
          SDL_snprintf(pn, sizeof pn, "pad %s", SDL_GetGamepadStringForButton((SDL_GamepadButton)e.gbutton.button));
          if (!V.stopped) game_key_to(&V, pl, pn, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
          continue;
        }
        if (a_ok(e.gaxis.axis) && (pad & 7) < 4) {   // (the analog value too: w.pads)
          float f = e.gaxis.value / 32767.f;
          g_pad_axis[pad & 3][e.gaxis.axis] = f < -1 ? -1 : f > 1 ? 1 : f;
        }
        static unsigned char held[8];              // per pad: bits left, right, up, down, lt, rt
        static const char *names[6] = { "pad left", "pad right", "pad up", "pad down", "pad lt", "pad rt" };
        int a = e.gaxis.axis, v = e.gaxis.value, p8 = pad & 7, lo = -1, hi = -1;
        if (a == SDL_GAMEPAD_AXIS_LEFTX) lo = 0, hi = 1;
        else if (a == SDL_GAMEPAD_AXIS_LEFTY) lo = 2, hi = 3;
        else if (a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) hi = 4;
        else if (a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) hi = 5;
        for (int k = 0; k < 2; k++) {
          int bit = k ? hi : lo;
          if (bit < 0) continue;
          bool was = held[p8] >> bit & 1, on = k ? v > (was ? 12000 : 16000) : v < -(was ? 12000 : 16000);   // (a little hysteresis)
          if (on == was) continue;
          held[p8] ^= (unsigned char)(1 << bit);
          if (!V.stopped) game_key_to(&V, pl, names[bit], on);
        }
        continue;
      }
      // a release goes where its press went: a button pressed into the editor
      // is released there, wherever the mouse is now and whatever the view
      // (else lite keeps it held: e.g. a graph panning with no button down).
      // Any release ends a camera drag (its press may have gone to the game
      // in another view).
      if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && (g_game_buttons & SDL_BUTTON_MASK(e.button.button))) {
        g_game_buttons &= ~SDL_BUTTON_MASK(e.button.button);   // (the game had it: its release is the game's)
        dragging = false;
        continue;
      }
      if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        dragging = false;
        Uint32 bit = SDL_BUTTON_MASK(e.button.button);
        if (ed && (ed_held & bit)) {
          ed_held &= ~bit;
          if (e.button.button == swallow_up) swallow_up = 0;
          editor_event(&e);
          continue;
        }
      }

      // standalone: no dev UI at all. Every key goes to the game (ESC too);
      // the window's close button quits.
      if (V.standalone) {
        if (is_fullscreen_key(&e, true) || is_quit_key(&e)) {   // the host's keys, unless the game took them (/config keys)
          bool kfs, kquit;
          keys_kept(&V, &kfs, &kquit);
          if (kfs && is_fullscreen_key(&e, true)) {
            bool on = !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN);
            g_game_fullscreen = on;
            SDL_SetWindowFullscreen(win, on);
            continue;
          }
          if (kquit && is_quit_key(&e)) { running = false; continue; }
        }
        if (e.type == SDL_EVENT_QUIT) running = false;
        else if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) update_fps_limit(win);
        else if (down && g_game_mouse) g_game_buttons |= SDL_BUTTON_MASK(e.button.button);
        else if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && !e.key.repeat)
          send_key(&V, e.key.key, e.type == SDL_EVENT_KEY_DOWN);
        continue;
      }
      Bar cb_ = bar_layout(w, h);
      (void)cb_;
      if (down && con.focus && !in_rect(&cb_.con, mx, my))
        con_focus(win, false, edfocus);              // click elsewhere: leave the console

      // the tab's right edge: drag it sideways (the tab wider / narrower; its
      // width is saved in .preferences.lua: tab_width)
      if (edge_drag && e.type == SDL_EVENT_MOUSE_MOTION) {
        V.tab_w = g_tab_w = tab_width_fit((int)SDL_lroundf(mx), w);
        continue;
      }
      if (edge_drag && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
        edge_drag = false;
        g_edge_hot = tab_edge_at(h - BAR_H, mx, my, V.tab_w);
        SDL_SetWindowMinimumSize(win, V.tab_w + 360, 160 + BAR_H);
        g_settings.tab_width = V.tab_w;
        if (editor_running()) settings_save();
        continue;
      }
      if (down && e.button.button == SDL_BUTTON_LEFT && e.button.clicks == 2 && tab_edge_at(h - BAR_H, mx, my, V.tab_w)) {
        V.tab_w = g_tab_w = tab_width_fit(216, w);   // a double-click: its default width again
        SDL_SetWindowMinimumSize(win, V.tab_w + 360, 160 + BAR_H);
        g_settings.tab_width = SET_NONE;
        if (editor_running()) settings_save();
        continue;
      }
      if (down && e.button.button == SDL_BUTTON_LEFT && tab_edge_at(h - BAR_H, mx, my, V.tab_w)) {
        edge_drag = g_edge_hot = true;
        continue;
      }
      // docked (plugins/gameview): the mouse over the game's tab is the game's (a press there gives it the keys
      // too); elsewhere it's lite's (a press there gives lite the keys back). A drag that began in one stays there.
      if (ed && g_dock.on && !V.standalone && editor_running() &&
          (down || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_WHEEL)) {
        bool in = mx >= gv.x && my >= gv.y && mx < gv.x + gv.w && my < gv.y + gv.h;
        bool game_held = dragging || nmove.on || tg.dragging || fly3d.held || g_game_buttons != 0 || lclick.on;
        if (in && !ed_held && edfocus && (down || e.type == SDL_EVENT_MOUSE_WHEEL)) dock_focus(&V, &edfocus, true);
        else if (in && !ed_held && edfocus && e.type == SDL_EVENT_MOUSE_MOTION) { tg_hover(mx - gv.x, my - gv.y); continue; }   // (hovering the game: its gizmo lights)
        else if (!in && !game_held && !edfocus) {
          if (down) dock_focus(&V, &edfocus, false);   // (then lite's, below)
          else { editor_event(&e); continue; }      // (hovers over lite)
        }
      }
      // the fly camera (RMB held on a camera3d's picture, render.h fly3d): the mouse looks, W A S D Q E move,
      // the wheel its speed, R the game's camera again; its keys go nowhere else while it flies
      if (fly3d.held) {
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_RIGHT) {   // (its release: swallowed below)
          fly3d_end();
          if (SDL_GetWindowRelativeMouseMode(win)) SDL_SetWindowRelativeMouseMode(win, false);   // (the cursor back, where it was)
        }
        else if (e.type == SDL_EVENT_MOUSE_MOTION) {   // (looking: the cursor hidden, kept in the window)
          if (!SDL_GetWindowRelativeMouseMode(win)) SDL_SetWindowRelativeMouseMode(win, true);
          fly3d_look(e.motion.xrel, e.motion.yrel);
          continue;
        }
        else if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && fly3d_key(e.key.key, e.type == SDL_EVENT_KEY_DOWN)) continue;
        else if (e.type == SDL_EVENT_MOUSE_WHEEL) { fly3d.speed = SDL_clamp(fly3d.speed * (e.wheel.y > 0 ? 1.25f : 0.8f), 0.1f, 200.f); continue; }
        else if (e.type == SDL_EVENT_TEXT_INPUT) continue;
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) continue;   // (other buttons while flying: nowhere)
      }
      // an inspect click moves focus to the editor: keep its release from
      // reaching lite (a stray right-release would open lite's context menu)
      if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == swallow_up) {
        clicklog_add(&raw, &e, "swallowed (release of an inspect click)");
        swallow_up = 0;
        dragging = false;
        bar_drag = false;
        continue;
      }

      // status bar (bottom, full width): ours in any mode
      if (e.type == SDL_EVENT_MOUSE_MOTION) {       // hand over clickable bar parts
        static SDL_Cursor *hand, *arrow;
        Bar b = bar_layout(w, h);
        static SDL_Cursor *ibeam, *ew, *ns;
        static int over = 0;                       // 0 arrow, 1 hand, 2 text, 5 the tab's right edge
        int now_over = 0;
        // a hand only over things a click would do something on
        int bh = bar_button_at(&b, mx, my);
        g_edge_hot = tab_edge_at(h - BAR_H, mx, my, V.tab_w);
        if (g_edge_hot) now_over = 5;
        else if (bh >= 0) now_over = button_enabled(&V, bh) ? 1 : 0;
        else if (my >= h - BAR_H)
          now_over = in_rect(&b.con, mx, my) ? 2 :
            (!V.stopped && mx >= b.track.x && mx < b.track.x + b.track.w) ? 1 : 0;
        if (!(mx < V.tab_w && my > TOOLS_H)) g_tree_hover[0] = 0;   // (the tree's row hovered: lite says, editor/side.h)
        if (!hand) { hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
                     arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
                     ibeam = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
                     ew = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
                     ns = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NS_RESIZE); }
        // Over our own UI (tab, toolbar, bar) the cursor is ours, every time
        // (lite sets its own on its mouse moves; it never sees these). Over
        // the game area lite (or the game) decides; set ours only on change.
        bool our_ui = my >= h - BAR_H || (mx < V.tab_w && my <= TOOLS_H) || g_edge_hot;   // (the tab below the toolbar: lite's)
        if (our_ui || now_over != over) {
          SDL_Cursor *want = now_over == 4 ? ns : now_over == 3 || now_over == 5 ? ew : now_over == 2 ? ibeam : now_over ? hand : arrow;
          if (SDL_GetCursor() != want) SDL_SetCursor(want);
          over = now_over;
        }
        if (our_ui) continue;                      // lite only hovers inside its own area
      }
      Bar bb_ = bar_layout(w, h);
      if ((my >= h - BAR_H || bar_button_at(&bb_, mx, my) >= 0) && (down || e.type == SDL_EVENT_MOUSE_WHEEL)) {
        bool rmb = down && e.button.button == SDL_BUTTON_RIGHT;
        if (rmb && bar_button_at(&bb_, mx, my) < 0) rmb = false;   // (RMB: on the icons only)
        if ((down && e.button.button == SDL_BUTTON_LEFT) || rmb) {   // the icons take LMB and RMB alike
          Bar b = bar_layout(w, h);
          int btn = bar_button_at(&b, mx, my);
          if (btn >= 0 && button_enabled(&V, btn)) {     // disabled buttons ignore clicks
            if (btn == BTN_PLAY || btn == BTN_REW || btn == BTN_STEPB || btn == BTN_STEPF) dock_show();   // (the game's tab behind another: to the front)
            switch (btn) {
            case BTN_PLAY:                                      // play (stopped), pause (playing), resume (paused)
              if (V.stopped) {
                if (rmb || (SDL_GetModState() & SDL_KMOD_ALT)) launch_standalone(&V, win);   // play + RMB or Alt+click: the game alone (standalone)
                else play_start(&V);                            // play + LMB: plays
              } else {                                          // pause / resume: LMB or RMB
                if (V.paused) unsaved_take(&V);                 // (resuming: the code changed in the editor, unsaved, runs now)
                V.paused = !V.paused;
              }
              break;
            case BTN_STOP: session_stop(&V); break;
            case BTN_REW:                                       // from the start: t=0, x1, playing
              V.speed = 1;
              if (V.stopped) play_start(&V);
              else { seek(&V, 0); if (!unsaved_take(&V)) viewer_call(&V, "viewer_rebuild_systems", 0); V.paused = false; }   // (the code changed in the editor, unsaved: that)
              break;
            case BTN_POWER: power_click(&V); break;             // (stopped only) on / off
            case BTN_PLAYERS: {                                 // LMB or RMB: the quarter's player in / out (the cross: nothing)
              int q = players_quarter(&b.btn[BTN_PLAYERS], mx, my);
              if (q > 1 && rmb && V.stopped && power_mode(&V, NULL, NULL, 0))   // (the switch on, stopped: hosts nearby, an address)
                lobby_menu_open(&V, q, b.btn[BTN_PLAYERS].x, b.btn[BTN_PLAYERS].y + b.btn[BTN_PLAYERS].h, b.btn[BTN_PLAYERS].y - 4);
              else if (q && power_mode(&V, NULL, NULL, 0)) players_online_click(&V, q, rmb);   // (the switch on: seats, see players.lua)
              else if (q) V.pmask ^= 1 << (q - 1);
              break;
            }                                            // (playing: they join / part now; stopped: on play)
            case BTN_NET:                                       // LMB: the next preset down (awful: local again); RMB: its menu
              if (rmb) net_menu_open(&V, b.btn[BTN_NET].x, b.btn[BTN_NET].y + b.btn[BTN_NET].h, b.btn[BTN_NET].y - 4);   // (lite draws it: menus.h)
              else players_net(&V, net_click(&V));
              break;
            case BTN_SPEED: V.speed = speed_next(&V); break;
            case BTN_REC:                                       // REC: recording: stop; else its menu (editor/rec.h)
              if (rec_active()) rec_stop(&V);
              else rec_menu_open(&V, b.btn[BTN_REC].x, b.btn[BTN_REC].y + b.btn[BTN_REC].h, b.btn[BTN_REC].y - 4);
              break;
            case BTN_STEPB: case BTN_STEPF:                     // a tick back / on (paused); held: again and again
              step_tick(&V, btn == BTN_STEPB ? -1 : 1);
              g_step_hold = btn == BTN_STEPB ? -1 : 1;
              g_step_next = SDL_GetTicks() + 350;
              break;
            case BTN_SAVE: world_save(&V); break;
            case BTN_EXPORT: export_start(&V, win); break;
            case BTN_GIZMO: V.gizmos = !V.gizmos; break;
            case BTN_PICK:                                      // picking on with the game hidden (the editor only): mixed, to see what to pick
              V.pickdbg = !V.pickdbg;
              if (V.pickdbg && V.fade < 0.02f) *fade_now(&V) = V.blend;   // (the game hidden: shown at the eye's value)
              break;
            case BTN_VOL: {                                     // the volume: 0% -> 50% -> 100% -> 0% (anything else: the next one up)
              float v = audio_volume();
              audio_set_volume(v < 0.499f ? 0.5f : v < 0.999f ? 1.f : 0.f);
              settings_set_volume(audio_volume());
              break;
            }
            case BTN_CAM: V.camx = V.camy = 0; V.zoom = 1; break;
            case BTN_MENU:                                      // the main menu (menus.h: lite draws it)
              main_menu_open(&V, b.btn[BTN_MENU].x + b.btn[BTN_MENU].w, b.btn[BTN_MENU].y + b.btn[BTN_MENU].h + 2);
              break;
            case BTN_FADE: {                                    // the eye: the game shown at its value / hidden
              float *f = fade_now(&V);                          // (0% or 100%: to the eye's value; else 0%)
              *f = *f <= 0.001f || *f >= 0.999f ? V.blend : 0.f;
              if (!V.stopped && !V.paused) V.keys_game = true;   // (playing: the keys stay the game's)
            }
              dragging = false;
              break;
            }
          }
          else if (in_rect(&b.con, mx, my)) {      // console: focus, caret under the mouse (lite: a drag selects)
            con_focus(win, true, edfocus);
            if (con_lite) {
              editor_prompt("mouse", "pressed", mx, my, (float)e.button.clicks);
              con_drag = true;
            } else {
              int c = con.e.view + (int)((mx - (b.con.x + 18) + 4) / 8);
              con.e.cur = c < 0 ? 0 : c > con.e.len ? con.e.len : c;
              while (con.e.cur > 0 && utf8_cont(con.e.s[con.e.cur])) con.e.cur--;
            }
          }
          else if (!V.stopped && mx >= b.track.x - 4 && mx < b.track.x + b.track.w + 4) {
            dock_show();
            V.paused = true;                       // scrubbing: look at the blended state
            bar_drag = true;
            seek(&V, bar_time_at(&V, w, h, mx));
          }
          clicklog_add(&raw, &e, "status bar");
        }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) {     // wheel over the fade button: finer steps
          Bar b = bar_layout(w, h);
          int wb = bar_button_at(&b, mx, my);
          if (wb == BTN_FADE && e.wheel.y != 0 && button_enabled(&V, BTN_FADE)) {   // 5% a notch, 0% .. 100%; kept as the eye's value (5% .. 95%)
            float *f = fade_now(&V);
            *f = SDL_roundf(*f * 20 + (e.wheel.y > 0 ? 1 : -1)) / 20;
            *f = *f < 0 ? 0 : *f > 1 ? 1 : *f;
            if (*f > 0.001f && *f < 0.999f && SDL_fabsf(*f - V.blend) > 0.001f) { V.blend = *f; settings_set_blend(*f); }
          } else if (wb == BTN_VOL && e.wheel.y != 0) {   // 5% a notch
            audio_set_volume(SDL_roundf(audio_volume() * 20 + (e.wheel.y > 0 ? 1 : -1)) / 20);
            settings_set_volume(audio_volume());
          } else if (wb == BTN_NET && e.wheel.y != 0) {
            players_net(&V, net_wheel(&V, e.wheel.y));   // 1% a notch, 0% (awful) .. 100% (local: no network)
          } else if (wb == BTN_SPEED && e.wheel.y != 0) {
            V.speed = speed_wheel(&V, e.wheel.y);  // fine speed: x0.01 .. x4.00
          } else if (wb < 0 && e.wheel.y != 0 && V.paused && !V.stopped &&
                     mx >= b.track.x && mx < b.track.x + b.track.w) {
            step_tick(&V, e.wheel.y > 0 ? 1 : -1);  // paused, the wheel over the timeline: a tick a notch
          }
          if ((wb == BTN_FADE || wb == BTN_VOL || wb == BTN_NET || wb == BTN_SPEED) && e.wheel.y != 0)
            mouse_still = SDL_GetTicks() - TIP_DELAY_MS;   // the tooltip shows at once while wheeling: the value changing
        }
        if (down) swallow_up = e.button.button;
        dragging = false;
        continue;
      }

      // the tab (its toolbar's gaps; below it: lite's, above): nothing else's
      if (in_tab && (down || e.type == SDL_EVENT_MOUSE_WHEEL)) {
        if (down) clicklog_add(&raw, &e, "tree tab");
        dragging = false;
        continue;
      }
      // right-click in the game area is ours in the game view: RMB = the
      // instance under the mouse, Alt+RMB = the class/asset part it is drawn
      // from, a miss deselects. Mixed and editor views: the mouse is the
      // editor's (lite's menus, panning).
      bool rmb_lite = ed && edfocus;
      // picking on (the toolbar's dashed box): LMB in the game area picks, in
      // any view (mixed too: over the editor); the game doesn't get it then
      // (its release: swallowed above, as an inspect click's)
      if (V.pickdbg && V.fade > 0.02f && !g_menu_open && down && e.button.button == SDL_BUTTON_LEFT &&   // (the editor only, the game hidden: LMB is the editor's)
          mx >= gv.x && my >= gv.y && mx < gv.x + gv.w && my < gv.y + gv.h) {
        bool alt = (SDL_GetModState() & SDL_KMOD_ALT) != 0;
        const Pick *k = pick_at(mx - gv.x, my - gv.y);
        const char *target = !k ? NULL : (!alt && k->via[0]) ? k->via : k->path;
        char note[300] = { 0 };
        if (k && k->via[0])
          SDL_snprintf(note, sizeof note, alt ? " (class part, via %s)" : " (instance of %s)", alt ? k->via : k->cls);
        clicklog_add(&raw, &e, k ? "PICK (LMB, picking on)" : "miss (LMB, picking on) -> deselect");
        if (k) inspect(&V, target, note, &edfocus);
        else { sel_clear(&V); V.info[0] = 0; }
        swallow_up = SDL_BUTTON_LEFT;
        dragging = false;
        continue;
      }
      // RMB in the game view, stopped or paused: held on a 3D picture, it flies that view's camera (the
      // editor's; picking is LMB's). Playing: RMB is the game's (a game that wants the mouse), never the camera's
      bool editing = ed_editing(&V);
      if (!rmb_lite && editing && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_RIGHT) continue;
      if (!rmb_lite && editing && down && e.button.button == SDL_BUTTON_RIGHT) {
        if (alt_pending > 0) alt_pending--;
        if (!V.standalone && fly3d_begin(mx - gv.x, my - gv.y))   // (over a 3D picture: held, it flies the editor's camera)
          SDL_snprintf(V.info, sizeof V.info, "RMB held: fly (mouse looks, W A S D Q/C E, Shift faster, wheel: speed, R: the game's camera)");
        swallow_up = SDL_BUTTON_RIGHT;
        dragging = false;
        continue;
      }

      // console (opened by clicking it): while it has focus it gets the
      // whole keyboard; ESC or a click elsewhere leaves it
      bool iskey = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP;
      if (con.focus && (iskey || e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_TEXT_EDITING)) {
        con_event(&V, win, &e, edfocus);
        continue;
      }

      // ESC while lite has the keys (typing in a file, the command box, find; not while playing with the keys the
      // game's): lite's own ESC (several cursors -> one, a box closed...), not the ESC menu
      if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.key == SDLK_ESCAPE && ed && edfocus && !g_detached &&
          !(V.keys_game && V.edmode == 1 && !V.stopped && !V.paused) && (e.type == SDL_EVENT_KEY_DOWN || !esc_t0)) {
        editor_event(&e);
        continue;
      }
      // ESC, the game's keys: short press = paused, the ESC menu (Detach input, Send ESC to the game, Stop, Resume;
      // closed: resumed), long press (>= 0.5 s) = a regular ESC for the game (sent when the 0.5 s is reached,
      // see below). ESC never quits (a menu open has the keys: its ESC closes it).
      if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.key == SDLK_ESCAPE) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
          esc_t0 = SDL_GetTicksNS(); esc_long = false;
          esc_game = ed && !V.stopped && !V.standalone && game_takes_esc(&V);
        }
        if (e.type == SDL_EVENT_KEY_UP && esc_t0) {
          if (g_detached) {                        // (detached: ESC, short or held, gives the game its input back, and plays on)
            input_detach(&V, &edfocus, false);
            if (V.paused && !V.stopped) { unsaved_take(&V); V.paused = false; }
          }
          else if (esc_game) { if (!esc_long && !V.stopped) { game_key(&V, "escape", true); game_key(&V, "escape", false); } }   // (its menu; a long one opened ours)
          else if (esc_long) game_key(&V, "escape", false);
          else if (ed && !V.stopped && !V.standalone) {   // (playing or paused: paused, the ESC menu in the game's middle; dragging stops)
            dragging = false;
            esc_menu_open(&V, gv.x + gv.w / 2 - 90, gv.y + gv.h / 3);
          }
          esc_t0 = 0;
        }
        continue;
      }

      if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) update_fps_limit(win);
      // window events always reach the editor (expose, focus...; size is ours)
      if (ed && ((e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) ||
                 e.type == SDL_EVENT_DROP_FILE)) {
        editor_event(&e);
        continue;
      }
      // closing: the world's unsaved edits first (the save icon yellow), then
      // lite asks about its unsaved files (it calls back when done). Both ask
      // only with the menu's "Confirm close" on
      if (e.type == SDL_EVENT_QUIT) {
        if (!quit_world_ok(&V, win)) continue;     // (Cancel: still running)
        if (ed) editor_event(&e); else running = false;
        continue;
      }
      if (g_broken && iskey && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&   // stopped at a breakpoint:
          (e.key.key == SDLK_F5 || e.key.key == SDLK_F10 || e.key.key == SDLK_F11)) {   // F5 / F10 / F11 in any view
        bool sh = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        probe_break_step(e.key.key == SDLK_F5 ? "continue" : e.key.key == SDLK_F10 ? "over" : sh ? "out" : "in");
        continue;                                  // (not the game's, not lite's: the same step once)
      }
      if (is_fullscreen_key(&e, true)) {            // Alt+Enter, F11: the editor's window full screen, or back (saved: Editor > Full screen)
        editor_fullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN));
        continue;
      }
      if (is_quit_key(&e)) {                         // Alt+F4 (Cmd+Q: the app menu's): close, asking about unsaved work as the window's close does
        SDL_Event q = { .type = SDL_EVENT_QUIT };
        SDL_PushEvent(&q);
        continue;
      }
      if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.key == SDLK_F1 && !V.standalone && editor_running()) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.mod & SDL_KMOD_SHIFT)) input_detach(&V, &edfocus, !g_detached);   // SHIFT+F1: the game's input to the editor, and back (UE's)
        else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) help_open(&V);   // F1: how to use it (docs/HELP.md), in any view
        continue;                                  // (its release too: never the game's)
      }
      if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_Z && (e.key.mod & SDL_KMOD_CTRL) &&
          !V.standalone && !g_side_focus &&
          (mx < V.tab_w || (!(ed && edfocus) && (V.stopped || V.paused)))) {   // CTRL+Z over the tree / props, or the game view while not playing: the last change undone
        tree_undo(&V);
        continue;
      }
      if (ed && edfocus && V.keys_game && V.edmode == 1 && !V.stopped && !V.paused && !g_menu_open && !g_side_focus &&
          ((iskey && !(e.key.mod & SDL_KMOD_CTRL)) || e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_TEXT_EDITING)) {   // mixed while playing: the keys are the game's (Play, the eye; Ctrl+keys: the editor's)
        if (iskey && !e.key.repeat) send_key(&V, e.key.key, e.type == SDL_EVENT_KEY_DOWN);
        continue;
      }
      if (ed && edfocus) {                         // mixed / editor view: mouse and keys are the editor's
        if (isbtn) clicklog_add(&raw, &e, "editor has focus");
        if (down) ed_held |= SDL_BUTTON_MASK(e.button.button);
        editor_event(&e);
        continue;
      }
      if (isbtn && !(down && e.button.button == SDL_BUTTON_RIGHT)) clicklog_add(&raw, &e, "game");

      if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && ed_editing(&V) && !V.standalone && V.world != LUA_NOREF &&
          !(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) && tg_key(e.key.key))
        continue;                                  // (W / E / R, not playing: the gizmo's move / rotate / scale)
      if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_END && ed_editing(&V) && !V.standalone && !tg.dragging) {
        int n = drop_to_ground(&V);                // (End: the selection onto the ground, UE's)
        if (n) SDL_snprintf(V.info, sizeof V.info, "End: %d dropped to the ground (Ctrl+Z undoes it)", n);
        continue;
      }
      if (iskey && !e.key.repeat && !V.stopped && !g_detached)   // every key goes to the game too (stopped: the authored world, no; detached: neither)
        send_key(&V, e.key.key, e.type == SDL_EVENT_KEY_DOWN);
      switch (e.type) {                            // game area mouse: pan / zoom the camera
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (g_game_mouse && !V.stopped && !V.paused && !g_detached &&
            mx >= gv.x && my >= gv.y && mx < gv.x + gv.w && my < gv.y + gv.h) {
          g_game_buttons |= SDL_BUTTON_MASK(e.button.button);   // (a game that wants the mouse: its button, no camera drag)
          break;
        }
        if (e.button.button == SDL_BUTTON_RIGHT) {  // (playing: a game that doesn't want the mouse, nothing)
        } else if (e.button.button == SDL_BUTTON_LEFT && mx >= gv.x && my >= gv.y && tg_press(&V, mx - gv.x, my - gv.y)) {
          dragging = false;                        // (on the gizmo: its handle dragged)
        } else {
          // stopped or paused: LMB picks what's under it when let go without a drag (Alt: the class /
          // asset part it's drawn from; nothing there: none); a double-click opens its source too
          bool editing_now = ed_editing(&V) && !V.standalone && V.world != LUA_NOREF &&
                             e.button.button == SDL_BUTTON_LEFT && mx >= gv.x && my >= gv.y && mx < gv.x + gv.w && my < gv.y + gv.h;
          if (editing_now) {
            bool alt = (SDL_GetModState() & SDL_KMOD_ALT) != 0;
            const Pick *k = pick_at(mx - gv.x, my - gv.y);
            SDL_Keymod km = SDL_GetModState();     // (SHIFT: added to the selection; CTRL / CMD: in or out of it)
            lclick.on = true; lclick.moved = false; lclick.alt = alt; lclick.dx = lclick.dy = 0;
            lclick.add = (km & SDL_KMOD_SHIFT) != 0; lclick.toggle = (km & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
            SDL_strlcpy(lclick.path, !k ? "" : (!alt && k->via[0]) ? k->via : k->path, sizeof lclick.path);
            if (k && e.button.clicks >= 2) {       // (a double-click: its source, in the editor)
              char note[300] = { 0 };
              if (k->via[0]) SDL_snprintf(note, sizeof note, alt ? " (class part, via %s)" : " (instance of %s)", alt ? k->via : k->cls);
              clicklog_add(&raw, &e, "LMB double-click: its source");
              lclick.on = false;
              inspect(&V, lclick.path, note, &edfocus);
              swallow_up = SDL_BUTTON_LEFT;
              dragging = false;
              break;
            }
          }
          if (e.button.button == SDL_BUTTON_LEFT && move_start(&V, mx - gv.x, my - gv.y, gv.x, gv.y))
            dragging = false;                      // (on a node, not playing: moving it)
          else dragging = true;
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_UP:
        if (tg.dragging && e.button.button == SDL_BUTTON_LEFT) tg_release(&V);
        if (nmove.on && e.button.button == SDL_BUTTON_LEFT) move_finish(&V);
        if (lclick.on && e.button.button == SDL_BUTTON_LEFT) {   // (let go without a drag: picked)
          lclick.on = false;
          if (!lclick.moved) {
            clicklog_add(&raw, &e, lclick.path[0] ? "PICK (LMB)" : "miss (LMB) -> deselect");
            if (lclick.toggle || lclick.add) {     // (more than one: CTRL in or out, SHIFT in; a miss keeps the selection)
              if (lclick.path[0] && (lclick.toggle || !is_selected(&V, lclick.path))) { sel_toggle(&V, lclick.path); V.reveal = true; world_status(&V); }
            }
            else if (lclick.path[0]) select_node(&V, lclick.path);
            else { sel_clear(&V); V.info[0] = 0; }
          }
        }
        dragging = false;
        break;
      case SDL_EVENT_MOUSE_MOTION:
        if (tg.dragging) { tg_drag(&V, e.motion.x - gv.x, e.motion.y - gv.y, V.zoom * g_vp_fit); break; }
        tg_hover(e.motion.x - gv.x, e.motion.y - gv.y);
        if (lclick.on) {                           // (more than a few points: a drag, not a pick)
          lclick.dx += e.motion.xrel; lclick.dy += e.motion.yrel;
          if (lclick.dx * lclick.dx + lclick.dy * lclick.dy > 16) lclick.moved = true;
        }
        if (nmove.on) { move_drag(&V, e.motion.x, e.motion.y, e.motion.xrel, e.motion.yrel, V.zoom * g_vp_fit); break; }
        if (dragging && !(e.motion.state & ~SDL_BUTTON_RMASK)) dragging = false;   // (no button held after all)
        if (dragging) { V.camx -= e.motion.xrel / (V.zoom * g_vp_fit); V.camy -= e.motion.yrel / (V.zoom * g_vp_fit); }
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (nmove.on) { if (e.wheel.y != 0) { move_call(&V, "viewer_move_by", 4, 0, 0, 0, e.wheel.y > 0 ? 1.1 : 1 / 1.1); nmove.moved = true; } break; }   // (dragging a node: its scale)
        if (tg_wheel(&V, mx - gv.x, my - gv.y, e.wheel.y)) break;   // (over the gizmo's Snap: its step)
        V.zoom *= e.wheel.y > 0 ? 1.1f : 1 / 1.1f;
        break;
      }
    }

    // layout: tab on the left, game area = the rest of the window
    out_size(V.ren, &w, &h);
    SDL_FRect nv = { (float)V.tab_w, 0, (float)(w - V.tab_w), (float)(h - BAR_H) };
    if (nv.w < 1) nv.w = 1;
    editor_viewport((int)nv.x, (int)nv.y, (int)nv.w, (int)nv.h, w, h);   // (lite: views in the game area, popups anywhere in the window)
    editor_pane_shown(edfocus || g_dock.open);       // (playing at 100%: the game covers lite's views; its menus show alone. Docked: lite's always show)
    if (!V.standalone) editor_side(0, TOOLS_H + 1, (float)V.tab_w - 3, (float)(h - BAR_H) - TOOLS_H - 1);   // (the tab: lite's, under the toolbar)
    lv = gv = nv;
    if (g_dock.on && !V.standalone && editor_running()) {   // docked (plugins/gameview): the game is its tab's rect
      SDL_FRect d = { g_dock.px.x / g_retina, g_dock.px.y / g_retina, g_dock.px.w / g_retina, g_dock.px.h / g_retina }, in;
      if (SDL_GetRectIntersectionFloat(&d, &nv, &in) && in.w >= 8 && in.h >= 8) gv = (SDL_FRect){ SDL_floorf(in.x), SDL_floorf(in.y), SDL_floorf(in.w), SDL_floorf(in.h) };
    }
    if (g_dock.want >= 0) { dock_focus(&V, &edfocus, g_dock.want == 1); g_dock.want = -1; }
    if (g_dock.open && !g_dock.on && !edfocus && !V.standalone && editor_running()) dock_focus(&V, &edfocus, false);   // (the game's tab shown nowhere: the mouse and keys can't be the game's, or lite's tabs stop answering)
    tg_gv = gv;   // (lite's active view changed: the keys follow)
    int vw = (int)gv.w, vh = (int)gv.h;

    // ESC held long enough: it's the game's ESC now
    if (esc_t0 && !esc_long && SDL_GetTicksNS() - esc_t0 >= 500000000ull) {
      esc_long = true;
      if (g_detached) ;                            // (detached: its release gives the input back)
      else if (esc_game) { if (!V.stopped) esc_menu_open(&V, gv.x + gv.w / 2 - 90, gv.y + gv.h / 3); }   // (a game with its own ESC: held, ours)
      else game_key(&V, "escape", true);           // (held: the game's ESC, whatever it does with it)
    }
    if (g_game_fullscreen && V.stopped && !V.standalone) {   // (Stop: the game's full screen undone; the editor's own setting back)
      g_game_fullscreen = false;
      SDL_SetWindowFullscreen(win, settings_fullscreen());
    }

    // P overlay: watch the right button at the OS level too. A change the
    // OS sees with no matching SDL event above means SDL dropped the click
    // (e.g. it believes the button is still held down).
    if (V.pickdbg) {
      static bool os_r = false;
      float gx, gy;
      bool now_r = (SDL_GetGlobalMouseState(&gx, &gy) & SDL_BUTTON_RMASK) != 0;
      if (now_r != os_r) {
        char l[160];
        SDL_snprintf(l, sizeof l, "OS: R %s   sdl thinks R %s   window focus %s",
                     now_r ? "dn" : "up",
                     (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_RMASK) ? "held" : "free",
                     (SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS) ? "yes" : "NO");
        clicklog_text(l);
        os_r = now_r;
      }
    }

    pf_mark(PF_EVENTS);
    if (editor_running()) lite_alpha_sync(&V);   // (before lite draws: while the game played lite wasn't shown, its alpha not kept up; the first Pause drew it opaque for a frame)
    editor_frame();
    lobby_menu_poll(&V);                           // (the lobby menu: shown again when its scan is done)
    if (edge_drag || g_edge_hot) {                 // the tab's edge: its cursor (lite may have set its own this frame)
      static SDL_Cursor *ew_c;
      if (!ew_c) ew_c = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
      if (ew_c && SDL_GetCursor() != ew_c) SDL_SetCursor(ew_c);
    }
    if (g_side_focus && !SDL_TextInputActive(win)) SDL_StartTextInput(win);   // (typing into the tab: text events on, whatever turned them off)
    {
      SDL_FRect ovr[16];
      g_menu_open = editor_overlays(ovr, 16) > 0 && editor_menu_modal();  // (lite's popups: they take the mouse and keys, above)
    }
    {                                              // lite failed in a frame (a view's draw...): to the log and .output.txt, once each
      static int seen;
      if (editor_error_seq() != seen) { seen = editor_error_seq(); ov_log_at(OV_ERROR, NULL, editor_error()); }   // (whole: its traceback too)
    }
    pf_mark(PF_LITE);
    if (editor_wants_quit()) running = false;
    if (g_want_help) { g_want_help = false; help_open(&V); }   // the main menu's Help
    if (!(SDL_GetWindowFlags(win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))) {
      SDL_GetWindowPosition(win, &g_win_rect.x, &g_win_rect.y);   // (a window: its place, for the workspace; full screen
      SDL_GetWindowSize(win, &g_win_rect.w, &g_win_rect.h);       //  keeps the one it had before)
    }
    if (g_want_game[0]) {                          // the content browser's Play: that game, here (asked first if this
      char gp[1024];                               //  world has unsaved edits)
      SDL_strlcpy(gp, g_want_game, sizeof gp);
      g_want_game[0] = 0;
      if (quit_world_ok(&V, win)) world_switch(&V, win, gp);
    }
    if (g_want_reset) {                            // the main menu's Reset editor: asked, done, gone
      g_want_reset = false;
      if (reset_defaults(win)) { running = false; g_from_picker = false; }   // (it starts us again itself)
    }

    Uint64 now = SDL_GetTicksNS();
    double dt = (now - last) / 1e9, real_dt = dt;
    {                                              // an introducer (nat.lua) answers in real time, playing or not
      int top = lua_gettop(L);
      lua_getglobal(L, "viewer_introducer_tick");
      if (lua_isfunction(L, -1)) { lua_pushnumber(L, real_dt); if (lua_pcall(L, 1, 0, 0) != 0) ov_log(OV_ERROR, "introducer: %s", lua_tostring(L, -1)); }
      lua_settop(L, top);
    }
    if (shot) dt = 1.0 / 60;                       // deterministic screenshots
    if (dt > 0.1) dt = 0.1;
    g_fx_frame++;
    jobs_poll();                                   // (work finished off the main thread: its results put in place)
    placeholders_read(&V);                         // (/config placeholders: what's drawn while an asset is being read)
    g_fx_dt = (V.stopped || V.paused) ? 0.f : (float)dt * (float)(V.speed > 0 ? V.speed : 1);   // (particles: their step this frame; frozen while not playing)
    last = now;
    reload_t += dt;
    pf_mark(PF_EVENTS);
    if (reload_t > 0.5) { reload_t = 0; check_reload(&V); }
    pf_mark(PF_POLL);
    {                                              // unsaved edits? (save button turns yellow)
      static Uint64 dirty_t;
      static char sel_sig[300];                    // selection changed: check it now
      char sig[300];
      SDL_snprintf(sig, sizeof sig, "%s|%d|%s", V.selected, nsel_more, nsel_more ? sel_more[nsel_more - 1] : "");
      bool sel_changed = strcmp(sig, sel_sig) != 0;
      if (sel_changed) SDL_strlcpy(sel_sig, sig, sizeof sel_sig);
      if ((V.stopped ? V.savable : !V.standalone) && (sel_changed || SDL_GetTicks() - dirty_t >= 150)) {
        dirty_t = SDL_GetTicks();
        world_status(&V);
      }
    }
    pf_mark(PF_STATUS);
    if (!g_fatal.on) game_input(&V, mx, my, gv, edfocus, win);   // (the error overlay up: the game reads nothing, pads neither)
    if (g_step_hold) {                             // a step button held: a tick again, every 50 ms (after 350)
      if (!(SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) || !V.paused) g_step_hold = 0;
      else if (SDL_GetTicks() >= g_step_next) { step_tick(&V, g_step_hold); g_step_next = SDL_GetTicks() + 50; }
    }
    g_win_max = (SDL_GetWindowFlags(win) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) != 0;
    editor_watch(&V);                              // (the world hears the editor: Play, Pause, a node picked; it may point at a button)
    tick_world(&V, dt, real_dt);
    fatal_poll(&V);                                // (a system failed, a tick, the game's panic: the error overlay, modal)
    if (g_probe_step) {                            // paused, a graph opened on a file this frame didn't record:
      g_probe_step = false;                        // run one frame more (not after a seek: that would cut the timeline)
      if (V.paused && !V.stopped && !V.seeked && !g_broken) { V.paused = false; tick_world(&V, 1.0 / 60, 1.0 / 60); V.paused = true; }
    }

    pf_mark(PF_TICK);
    // lite is only visible while editing; while playing the game area is
    // exactly what the game draws, on its own opaque background
    SDL_Texture *bg = edfocus || (g_dock.open && !V.standalone) ? editor_texture() : NULL;   // (docked: lite always shows, the game in its tab)
    tg_lite_shown = bg != NULL;

    // game layer (game-area sized): transparent where nothing is drawn
    if (!layer || layer_w != vw || layer_h != vh) {
      if (layer) SDL_DestroyTexture(layer);
      layer = SDL_CreateTexture(V.ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,   // (at the display's pixels: retina)
                                (int)SDL_ceilf(vw * g_retina), (int)SDL_ceilf(vh * g_retina));
      SDL_SetTextureBlendMode(layer, SDL_BLENDMODE_BLEND);
      layer_w = vw, layer_h = vh;
    }
    SDL_SetRenderTarget(V.ren, layer);
    SDL_SetRenderScale(V.ren, g_retina, g_retina);  // (a target has its own scale: drawn in points, at the display's pixels)
    if (bg) SDL_SetRenderDrawColor(V.ren, 0, 0, 0, 0);
    else SDL_SetRenderDrawColor(V.ren, 18, 20, 28, 255);
    SDL_RenderClear(V.ren);

    V.drawn = 0;
    npicks = 0;
    tg_frame_begin(&V);                            // (the gizmo: the selection's place, found again as it's drawn)
    g3_grid = tg.grid && !V.standalone && ed_editing(&V) && editor_running();   // (the ground grid in 3D views: editing only)
    nsegs = 0;
    nppts = 0;                                     // bounds shapes are rebuilt every frame
    npolys = 0;
    players_sync(&V);                              // the Players button: join / part now
    g_nvp = vp_layout(players_now(&V), (float)vw, (float)vh, g_vp, g_vp_who);
    g_vp_fit = SDL_min(g_vp[0].w / vw, g_vp[0].h / vh);   // every view shows what the whole area would, smaller
    if (g_game_fullscreen || (g_dock.on && !V.standalone))   // (the game's full screen, or docked in a tab: its own size, /config window, fills the area)
      g_vp_fit *= SDL_min((float)vw / (float)game_w, (float)vh / (float)game_h);
    int hostv = -1;                                // the host's view (player 1's, or the server's): none when player 1 is out
    for (int i = 0; i < g_nvp; i++) if (g_vp_who[i] == 0 || g_vp_who[i] == 1) hostv = i;
    if (V.world != LUA_NOREF) {
      float z = V.zoom * g_vp_fit;
      for (int j = 0; j < g_nvp; j++) {            // the host's view last: its picks stay
        int i = hostv < 0 ? j : (j + hostv + 1) % g_nvp;
        if (g_vp_who[i] < 0) continue;
        SDL_FRect *vr = &g_vp[i];
        Mat cam = { z, 0, 0, z, vr->x + vr->w / 2.f - V.camx * z, vr->y + vr->h / 2.f - V.camy * z };
        if (g_nvp > 1) { SDL_Rect clip = { (int)vr->x, (int)vr->y, (int)vr->w, (int)vr->h }; SDL_SetRenderClipRect(V.ren, &clip); }
        if (i != hostv) { draw_peer(&V, g_vp_who[i], cam); draw_ghost(&V, g_vp_who[i], cam); continue; }
        Col white = { 220, 220, 220, 255 };
        lua_rawgeti(L, LUA_REGISTRYINDEX, V.world);
        lua_getfield(L, -1, "root");
        draw_layers(&V, -1, cam, white);
        lua_pop(L, 2);
        draw_ghost(&V, g_vp_who[i], cam);           // (faint: what the owners sent last of what it predicts)
        draw_selection(&V);
        tg.cam2 = cam; tg.vp2 = *vr; tg.cam2_ok = true;   // (the 2D grid: this view's camera)
        tg_draw(&V, 0, 0, (float)vh);                         // (the transform gizmo: on the selection, stopped or paused)
        draw_tree_hover(&V);                         // (a tree item hovered: what it draws, teal)
        if (V.pickdbg) draw_pick_debug(&V, mx - gv.x, my - gv.y);
      }
      SDL_SetRenderClipRect(V.ren, NULL);
      draw_views(&V, !edfocus);
    }
    ov_world = hostv < 0 ? (SDL_FRect){ 0, 0, -1, -1 } : g_nvp > 1 ? g_vp[hostv] : (SDL_FRect){ 0, 0, 0, 0 };   // debugdraw: the host's view

    pf_mark(PF_GAME);
    view_rules(&V, &edfocus, &was_stopped);        // events may have played / stopped / opened a file
    thumb_capture(&V);                             // (playing: the game layer, now the target, for the content browser)
    rec_frame(&V, 0, gv, mx, my, bg != NULL, g_retina);   // (REC, the game alone: from its layer)
    // compose: the game (and its overlay: selection, gizmos) behind, lite on
    // top. lite's backgrounds take their alpha from the fade (mixed: 1 - fade,
    // editor: opaque, no game); its text and selection stay opaque
    SDL_SetRenderTarget(V.ren, NULL);
    SDL_SetRenderDrawColor(V.ren, 18, 20, 28, 255);
    SDL_RenderClear(V.ren);
    if (g_dock.open && !V.standalone ? g_dock.on : (!bg || V.edmode != 2)) {   // (docked: in its tab, when that's shown)
      SDL_SetTextureAlphaModFloat(layer, 1.f);
      SDL_RenderTexture(V.ren, layer, NULL, &gv);
    }
    if (bg) {
      lite_alpha_sync(&V);
      g3_release_views = cams3d_release;
      lite3d_draw(&V, lv, g_retina);               // (3D views under lite's picture: its holes show them; editor.h host_view3d)
      SDL_FRect src = { lv.x * g_retina, lv.y * g_retina, lv.w * g_retina, lv.h * g_retina };   // (lite's surface is the whole window: its pane)
      float ea = editor_alpha(&V);                 // (a fade running: the editor's text too; premultiplied: colour and alpha both)
      SDL_SetTextureColorModFloat(bg, ea, ea, ea);
      SDL_SetTextureAlphaModFloat(bg, ea);
      SDL_RenderTexture(V.ren, bg, &src, &lv);
      SDL_SetTextureColorModFloat(bg, 1, 1, 1);
      SDL_SetTextureAlphaModFloat(bg, 1);
    }

    pf_mark(PF_BLIT);
    fps_n++;
    if (now - fps_t >= 1000000000ull) { fps = fps_n; fps_n = 0; fps_t = now; }

    // overlay (dev UI only): debugdraw, then stats / messages / input text.
    // Messages: info is an event (consumed); err and code_err are states,
    // logged when they change, so a lasting problem fades instead of nagging.
    V.editing = edfocus;                           // for the toolbar (fade button state)
    if (!V.standalone) {
      // every message also goes to lite's log (its Log tab, opened now or
      // later, has them all; the status bar shows the last) and to .output.txt
      ov.forward = editor_running() ? editor_log : NULL;
      static char last_err[512], last_code[512];
      lua_getglobal(V.L, "viewer_select");        // ... or a node to select (a new class)
      if (lua_isstring(V.L, -1)) {
        sel_clear(&V);
        SDL_strlcpy(V.selected, lua_tostring(V.L, -1), sizeof V.selected);
        V.reveal = true;
        lua_pushnil(V.L); lua_setglobal(V.L, "viewer_select");
      }
      lua_pop(V.L, 1);
      lua_getglobal(V.L, "viewer_open");          // ... or a file to open in the editor (a new asset: its plugin's tab)
      if (lua_isstring(V.L, -1)) {
        if (editor_running()) editor_open(lua_tostring(V.L, -1), 1);
        lua_pushnil(V.L); lua_setglobal(V.L, "viewer_open");
      }
      lua_pop(V.L, 1);
      lua_getglobal(V.L, "viewer_note");          // the viewer's Lua has something to say (a class upgraded its nodes)
      if (lua_isstring(V.L, -1)) {
        SDL_strlcpy(V.info, lua_tostring(V.L, -1), sizeof V.info);
        lua_pushnil(V.L); lua_setglobal(V.L, "viewer_note");
      }
      lua_pop(V.L, 1);
      if (V.info[0]) { ov_log(OV_INFO, "%s", V.info); V.info[0] = 0; }
      if (strcmp(V.err, last_err)) {
        if (V.err[0]) ov_log(OV_ERROR, "%s", V.err);
        SDL_strlcpy(last_err, V.err, sizeof last_err);
      }
      if (strcmp(V.code_err, last_code)) {
        if (V.code_err[0]) ov_log(OV_ERROR, "%s", V.code_err);
        SDL_strlcpy(last_code, V.code_err, sizeof last_code);
      }
      char s1[64], s2[64], s3[64], s4[64];
      if (fps_limit > 0) SDL_snprintf(s1, sizeof s1, "%d/%.0f fps  %d drawn", fps, fps_limit, V.drawn);
      else SDL_snprintf(s1, sizeof s1, "%d fps (no limit)  %d drawn", fps, V.drawn);
      int njobs = jobs_pending();                  // (work off the main thread: an impostor's pictures being made...)
      if (njobs) SDL_snprintf(s1 + strlen(s1), sizeof s1 - strlen(s1), "  %d job%s", njobs, njobs > 1 ? "s" : "");
      if (V.pickdbg) SDL_snprintf(s2, sizeof s2, "mouse %d,%d px", (int)mx, (int)my);
      else SDL_snprintf(s2, sizeof s2, "zoom %.2f  fade %.2f", V.zoom, V.fade);
      SDL_snprintf(s3, sizeof s3, "%s  dpi %d%%", !editor_running() ? "no editor" : !edfocus ? "playing" : V.edmode == 2 ? "editor" : "mixed",
                   (int)(SDL_GetWindowDisplayScale(win) * 100 + 0.5f));
      if (V.stopped) SDL_snprintf(s4, sizeof s4, "stopped%s", V.dirty ? "  (unsaved)" : "");
      else if (V.paused) SDL_snprintf(s4, sizeof s4, "%.2fs  tick %d  x%.2f  paused", V.gtime, V.gframe, V.speed);   // (step mode: where you are, to the tick)
      else SDL_snprintf(s4, sizeof s4, "%.1fs  x%.2f", V.gtime, V.speed);
      const char *stats[3] = { s1, s2, s3 };      // top-right; s4 goes under "frame N"
      ov.banner[0][0] = ov.banner[1][0] = 0;       // stopped at a breakpoint: said over the game too (game view)
      if (g_broken && !V.stopped) {
        const char *bw = probe_break_where();
        char file[1024] = "?"; int line = 0;
        if (bw) sscanf(bw, "%1023[^\n]\n%d", file, &line);
        const char *base = SDL_strrchr(file, '/');
        SDL_snprintf(ov.banner[0], sizeof ov.banner[0], "BREAKPOINT  %s:%d", base ? base + 1 : file, line);
        SDL_snprintf(ov.banner[1], sizeof ov.banner[1], "F5 / play: continue   F10: over   F11: into   SHIFT+F11: out");
      }
      if (!bg && !rec_hide_overlay()) ov_render(V.ren, &gv, V.zoom * g_vp_fit, V.camx, V.camy, stats, 3, V.gframe, s4);   // (frame N: the game's, it pauses and rewinds)
      pf_mark(PF_OVERLAY);

      if (editor_running()) V.logwin = editor_log_shown();   // (closing the tab in lite unchecks it)
      g_edge_drag = edge_drag;                     // (its line: drawn as dragged)
      pf_mark(PF_PANELS);
      draw_tab(&V, h - BAR_H, mx, my, !g_menu_open && SDL_GetTicks() - mouse_still >= TIP_DELAY_MS, w);   // (a menu open: no tooltips under it)
      pf_mark(PF_TAB);
      draw_bar(&V, w, h, mx, my, !g_menu_open && SDL_GetTicks() - mouse_still >= TIP_DELAY_MS);   // (a menu open: no tooltips under it)
      draw_tooltips(V.ren);                        // the tooltip asked for this frame
      {                                            // (the game's own area: in its full screen, the size it scales to)
        SDL_FRect client = gv;
        if (g_game_fullscreen && game_w > 0 && game_h > 0) {
          float sc = SDL_min(gv.w / game_w, gv.h / game_h);
          client = (SDL_FRect){ gv.x + (gv.w - game_w * sc) / 2, gv.y + (gv.h - game_h * sc) / 2, game_w * sc, game_h * sc };
        }
        draw_point_at(&V, w, h, client);
        fatal_draw(&V, w, h, gv, mx, my);          // (the error overlay: over the game, its overlay, the pointer)
      }                     // (a game pointing at a part of the editor: w:point_at)
      {                                            // lite's popups (menus.h): their part of its surface, over all of it
        SDL_FRect ovr[16];
        int no = editor_overlays(ovr, 16);
        SDL_Texture *lt = editor_texture();
        for (int i = 0; lt && i < no; i++) {         // (lite shown: the part over its pane is there already, with the
          SDL_FRect part[4], o = ovr[i];             //  fade's alpha: only what's outside it; hidden: all of it)
          int np = 0;
          SDL_FRect in;
          if (bg && SDL_GetRectIntersectionFloat(&o, &gv, &in)) {
            if (in.y > o.y) part[np++] = (SDL_FRect){ o.x, o.y, o.w, in.y - o.y };
            if (in.y + in.h < o.y + o.h) part[np++] = (SDL_FRect){ o.x, in.y + in.h, o.w, o.y + o.h - in.y - in.h };
            if (in.x > o.x) part[np++] = (SDL_FRect){ o.x, in.y, in.x - o.x, in.h };
            if (in.x + in.w < o.x + o.w) part[np++] = (SDL_FRect){ in.x + in.w, in.y, o.x + o.w - in.x - in.w, in.h };
          } else part[np++] = o;
          for (int k = 0; k < np; k++) {
            SDL_FRect src = { part[k].x * g_retina, part[k].y * g_retina, part[k].w * g_retina, part[k].h * g_retina };
            SDL_RenderTexture(V.ren, lt, &src, &part[k]);
          }
        }
      }
    } else if (V.err[0] || V.code_err[0]) {        // standalone: report problems on stderr once
      static char last[1024];
      char cur[1024];
      SDL_snprintf(cur, sizeof cur, "%s%s%s", V.err, V.err[0] && V.code_err[0] ? " | " : "", V.code_err);
      if (strcmp(cur, last)) { fprintf(stderr, "%s\n", cur); SDL_strlcpy(last, cur, sizeof last); }
    }
    if (V.standalone) fatal_draw(&V, w, h, gv, mx, my);   // (an exported game: its error overlay too, its panic screen)

    ov_end_frame();
    V.frame++;
    if (frames > 0 && V.frame >= frames) { if (shot) save_shot(&V, shot); running = false; }   // (--frames alone quits too)
    pf_mark(PF_PANELS);
    if (!V.standalone) {                           // REC: the frame as drawn (the editor, or the game with its overlay)
      rec_frame(&V, 1, gv, mx, my, bg != NULL, g_retina);
      rec_tick(&V, w, h, gv, g_retina, bg != NULL, layer);
    }
    SDL_RenderPresent(V.ren);
    pf_mark(PF_PRESENT);
    pf_frame(win);

    // frame limiter: sleep precisely until the next frame is due. The
    // deadline advances by whole frame periods, so the average rate is exact;
    // if we fell behind (a slow frame), it restarts from now instead of racing.
    float lim = fps_limit_now(win, !V.standalone && !shot);   // (unfocused, minimized: the menu's)
    if (lim > 0) {
      Uint64 period = (Uint64)(1e9 / lim), t = SDL_GetTicksNS();
      frame_deadline += period;
      if (frame_deadline > t) SDL_DelayPrecise(frame_deadline - t);
      else frame_deadline = t;
    }
    pf_mark(PF_WAIT);
  }

  {                                                // leaving: online off, our ports on the router closed (portmap.lua; up to 1 s)
    static const char *bye[] = { "viewer_online_drop", "viewer_release_ports" };
    for (int i = 0; i < 2; i++) {
      lua_getglobal(L, bye[i]);
      if (lua_isfunction(L, -1)) { if (lua_pcall(L, 0, 0, 0) != LUA_OK) lua_pop(L, 1); } else lua_pop(L, 1);
    }
  }
  lua_getglobal(L, "viewer_history_forget");         // a clean quit: the tree's undo stack forgotten (a crash keeps it)
  if (lua_isfunction(L, -1)) { if (lua_pcall(L, 0, 0, 0) != LUA_OK) lua_pop(L, 1); } else lua_pop(L, 1);
  if (rec_active()) rec_stop(&V);                  // (a video still recording: finished before we go)
  if (g_rec.th) { while (!SDL_GetAtomicInt(&g_rec.done)) SDL_Delay(5); rec_poll(); }
  editor_shutdown();
  if (layer) SDL_DestroyTexture(layer);
  luajobs_shutdown();                              // (a game's running jobs: stopped at their next check)
  jobs_shutdown();                                 // (the workers stopped before what their jobs read goes)
  luajobs_clear();
  gpu_shutdown(V.ren);
  SDL_DestroyWindow(win);
  TTF_Quit();
  SDL_Quit();
  lua_close(L);
  SDL_free(cwd);
  if (g_from_picker && !shot && !pick_events && !V.standalone) relaunch(true);    // opened from the launcher: back to it, with the same flags (--profile...: the launcher had no file to open)
  return 0;
}
