# Embedding C² (c2.h)

C² is a library first: a game or tool compiles scripts at run time and calls them through plain
function pointers.  The README has a short example; this is the whole picture.  Every function is
documented in [`c2.h`](../c2.h).

```c
#include "c2.h"
typedef struct { float x, y, z; } Vec3;
Vec3 vec3_add(Vec3 a, Vec3 b);                       /* a host function */

C2 *c2 = C2_new();
C2_declare(c2, "typedef struct { float x, y, z; } Vec3;");          /* types every script sees */
C2_add_function(c2, "Vec3 vec3_add(Vec3 a, Vec3 b);", (void *)vec3_add);   /* scripts just call it */
C2_add_variable(c2, "int score;", &score);                              /* ...and use score */
const char *err = C2_compile_file(c2, "game.c");  /* "" on success, else the errors */
if (*err) puts(err);
Vec3 (*update)(float) = (Vec3 (*)(float))C2_get(c2, "update");
update(dt);
C2_compile_file(c2, "game.c");                      /* hot reload; on error the old code stays */
C2_load(c2, "sdl.h", "SDL2");                       /* bind a C library: header + SDL2.dll/.so/.dylib */
C2_delete(c2);
```

- Compile `c2.c` with `C2_NO_MAIN` into your program and link `3rd/mir.c` and `3rd/mir-gen.c` (MIR).
- `C2_compile(c2, filename, source)` and `C2_compile_file()` return `""` on success, or the error messages. 
- `C2_errors()` has all diagnostics of the last compile, warnings included.
- `C2_add_function(c2, "prototype;", fn)` and `C2_add_variable(c2, "type name;", &var)` declare a host
  symbol once for every script, which then uses it without repeating the prototype (and gets an error if
  it declares it differently); `C2_declare` adds the types they need.  `C2_add_symbol(c2, name, addr)`
  is the untyped form: the script declares the symbol itself.
- `C2_use_interpreter(c2, 1)` runs scripts with MIR's interpreter instead
- `C2_set_opt_level()` tunes code generation
- `C2_set_lazy()`  has a faster boot time but there is a penalty for each function on its first call.
- `C2_sandbox(c2, 1)` (off by default) makes the next compiles' scripts unable to delete, rename or write
  files, start programs or load libraries: `remove`, `unlink`, `rename`, `fopen` for writing, `system`,
  `popen`, `exec*`, `dlopen`, `MoveFileExA`... fail when called (errno `EPERM`; a save just returns false),
  and nothing else is looked up by name in the C library or the OS (an error at compile time).  The
  host's own symbols and the libraries it loaded still work.  `exit()` and `abort()` don't end the host:
  the script returns from every function (defers run) and `C2_exited(c2, &code)` says it exited.  It guards against a script's mistakes, not
  against hostile code: C can still write anywhere in the process.
- Surviving a crash: `C2_guard(c2, fn, ud)` runs `fn(ud)`, host code that calls the program's functions,
  so that a crash in it (a bad memory access, a division by zero, a stack overflow, an illegal
  instruction, `abort()`) comes back as an error instead of ending the host.  It returns `""` when `fn`
  returned, else what happened, with the script call stack when compiled with `C2_set_debug`.  The
  program is then set aside, until a compile succeeds: `C2_guard` returns the same message without
  calling `fn`, and `C2_faulted(c2)` is 1.  What the program allocated and the globals it changed stay as
  they were (a wild write before the crash may have damaged them: with an arena, below, it lands in
  the scripts' own memory, not the host's).  The guard costs a `sigsetjmp` (POSIX, no system call) or a
  `RtlCaptureContext` (Windows) per `C2_guard`, nothing per script call inside it.  Guards nest; the
  host's own signal handlers are put back after the last one, and called for crashes outside guards.
  ```c
  void tick(void *ud) { update(*(float *)ud); draw(); }       /* script functions, from C2_get */
  const char *crash = C2_guard(c2, tick, &dt);
  if (*crash) { editor_show_error(crash); }                    /* fix the script, save: it compiles again */
  ```
- An arena per instance: `C2_set_arena(c2, 1, max_bytes)` makes the next compiles' `malloc`, `calloc`,
  `realloc`, `free`, `strdup` and `strndup` (and so the runtime's strings, arrays and maps) take memory
  from chunks this `C2` owns.  A script's wild writes then can't reach the host's heap, and a crash
  inside `malloc` can't leave the host's allocator half-updated.  `max_bytes` caps what the programs
  hold at once (0: no limit; past it `malloc` returns `NULL`), `C2_arena_used(c2)` says how much they
  hold.  The memory outlives reloads (`[[persist]]` globals point into it); after a crash caught by
  `C2_guard` it is frozen, kept but never written again, and new memory comes from new chunks; all of
  it goes with `C2_delete`.  Freeing a pointer the C library gave (a host's string) gives it back to
  the C library.  Size classes with a free list each, 1 MiB chunks, blocks over 64 KiB in chunks of
  their own; no lock (one thread); up to 8 instances with an arena at once.
- The program's functions, by name: `C2_list_functions(c2, 1)`, then after each compile
  `C2_functions(c2, &n)` lists the functions the program's own files define, `.c` files too (no runtime
  needed): name, prototype as text (`"V2 v2add(V2 a, V2 b)"`), parameter count, the function, and
  `call(args, result)`, a thunk that takes each argument from a pointer to it and stores the result:
  enough to call any of them with values a binding (Lua, a console) has at run time.  Variadic functions
  and ones whose types can't be written as a declaration are left out.
- Errors as records: `C2_diagnostics(c2, &n)` gives the last compile's messages as `{file, line, column,
  severity, message}` (2 error, 1 warning, 0 note), for an editor's gutter; the same text as
  `C2_errors`.  The column is where the token being read was on that line (the preprocessor doesn't keep
  columns), 0 when it isn't found there.
- A debugger for running scripts, as Lua's debug hooks (`lua_sethook`, `lua_getstack`, `lua_getlocal`,
  `lua_setlocal`), on scripts compiled with `C2_set_debug`: `C2_set_hook(hook, mask, ud)` calls `hook(event,
  ud)` on `C2_HOOK_LINE` (every statement), `C2_HOOK_CALL` / `C2_HOOK_RETURN`, or `C2_HOOK_BREAK` (a
  statement on a `C2_breakpoint(file, line, 1)` line; with only that in the mask the lines are checked in
  C² and the hook hears nothing else).  The hook runs inside the script: to pause, don't return (run the
  editor's UI loop there); step with `C2_depth()`.  In it, `C2_frame(level, &info)` gives each frame's
  function, file, line and variable count, `C2_local(level, i, &local)` a variable's name, kind, size and
  address (read or write it), `C2_local_text` its value as text (`"hp = 75"`), `C2_local_set(level, i,
  "120")` a new value for a number, char or bool.  The cost: a load and a branch per statement while no
  hook is set.  `tour/demo_58_embedding.c` shows it all, run by `c2` itself.
- Lockstep and replays: `C2_set_deterministic(c2, 1)` (`c2 -det`) makes the next compiles give the same
  results on x86 and ARM, Windows, Linux and macOS: a division by 0 crashes everywhere, `INT_MIN / -1`
  wraps, a float to int conversion out of range is the same (NaN 0, else the nearest end).  Integers wrap
  and float arithmetic is plain IEEE (no fused multiply-add) either way.  The math functions (`sin`,
  `pow`, `lgamma`...) are runtime/libm.c2's, the same bits everywhere and under 1 ulp; each is `[[weak]]`,
  so a script's own `sin` replaces it.
- Debugging: `C2_set_debug(c2, 1)` makes the next compiles keep a script call stack (a store per
  statement and a few per call, variables kept in memory, at most `-O1`: up to twice as slow on
  call-heavy code; see LANGUAGE.md); crash reports show each frame's parameters and variables.  `C2_backtrace()` returns it, innermost
  first (`  update() at game.c2:42`), say from a host function a script called; `C2_crash_handler(1)`
  prints it when the program crashes (a bad pointer, a division by zero, `abort()`...), then lets it crash
  as before.  `c2 -g` does both.  Coroutines keep their own stacks.  For breakpoints and stepping, `c2 -C`
  writes `#line` directives: gdb, lldb or Visual Studio then show the `.c2` lines of the generated C.
- Script functions use the platform C calling convention, structs by value included, so both sides call each other through plain function
pointers.
- `C2_load(c2, header, library)` binds a C library: scripts compiled afterwards see the header's
  declarations (as if they `#include`d it) and its functions resolve from the library.  `library` has no
  extension: `"SDL2"` loads `SDL2.dll` on Windows, `libSDL2.dylib` or `SDL2.dylib` on macOS, `libSDL2.so`
  or `SDL2.so` elsewhere, from the system's search path or the current directory (a path may come
  first: `"libs/SDL2"`).  Common header decorations (`__declspec`, `__attribute__`, `__cdecl`...) are
  ignored.  On Windows mind `long`: it is 64-bit in C², 32-bit in MSVC-built libraries.
  `C2_unload(c2, header)` drops it from the next compiles; the library is closed once a new program
  replaced the current one.  The command line has `-load header.h,library`.  A script can bind a library
  itself, LuaJIT's ffi style: `#include` the declarations, then `#import "SDL3"` (in .c2 files) or
  `#pragma comment(lib, "SDL3")` (MSVC's spelling, in .c files too): the same search as `C2_load`, plus
  the script's folder and c2's, or an exact file name (`"libSDL3.so.0"`).  `c2 -C` output links it as
  any C program would.
- Compiler is currently not thread-safe, so do not share compiler contexts between threads.
- Hot reload: compiling again replaces the program.  A failed compile changes nothing.  A successful
  one invalidates every address the old program gave out (functions, globals, string literals, static
  data): `C2_get` again what you keep; memory the script `malloc`ed stays valid.  Don't recompile from
  inside a script call.  `C2_keep_previous(c2, 1)` keeps the old program until `C2_release_previous`, so
  the host can copy from it (`C2_get_previous`).  In the script, `[[persist]] int score;` keeps a global's
  value across reloads (a persisted function pointer moves to the new function of the same name), and
  `void __on_reload(void)`, if defined, runs after each reload.  When its type changes and the script
  imports the runtime, a persisted struct moves field by field: fields match by name, numbers convert,
  enums keep their value's name, arrays, maps and sets keep their items, strings move; a field that
  can't starts again from its initializer (with a warning), one the new type dropped is freed.
  `C2_safe_reload(c2, 1)` refuses a compile while a script function is running (a script that calls
  the host, which compiles).  Without
  the runtime, a changed type starts again.  Details in `c2.h`.
- `C2_runtime(c2, 0)` compiles `.c2` scripts without the automatic `#import "runtime"`.
