# Requests to C²

What Replay would like from C² (https://github.com/r-lyeh/c2), to be asked there formally. Each one says what
Replay does meanwhile. Found while adopting C² 1.0.0's arena, crash guard and debugger hooks (2026-12,
editor/c2_lua.c).

## 1. An arena for every instance, not 8

`C2_set_arena` returns 0 past 8 instances: the programs reach their arena through wrappers bound to a slot
(`arena_slot[8]`, `ARENA_SLOT(0..7)`). Replay makes a C2 instance per kernel, and the editor and a game easily
hold more than 8 (particles, landscape, foliage, terrain, path, flock, sfxr, soundgraph, a game's systems).

- Asked: no fixed limit. For example, one set of wrappers that find their arena through the running instance (a
  thread-local "current C2", set when a program is entered: `C2_guard`, a host call into it), or wrappers
  generated per instance at link time (MIR can make a small function a slot).
- Meanwhile: the 9th kernel and later use Replay's own arena (the same rules: chunks, size classes, frozen after
  a crash, a cap). `c2.memory(k)` says whose ("c2" or "replay").

## 2. Arena statistics

`C2_arena_used` gives the bytes in use, headers and size-class rounding included (100 bytes count as 144).

- Asked: `C2_arena_stats(c2, &stats)`: in use (asked for, and with overhead), the most in use since the arena
  began (a peak), bytes mapped (its chunks), how many chunks are frozen, how many crashes froze some.
- Meanwhile: Replay reads `Arena` itself (c2.c is compiled into editor/c2_lua.c): mapped from its chunks; the peak
  only as seen between calls; frozen as a count of crashes.

## 3. Changing an arena's cap without a compile

`C2_set_arena(c2, 1, max)` changes the cap of an existing arena (it calls `arena_cap`), but the comment says
"from the next compile", and with `on = 0` it can't be turned off.

- Asked: say that a live arena's cap changes at once (it does); `C2_set_arena(c2, 0, 0)`: the next compile
  without it (or a documented "can't").
- Meanwhile: `c2.arena_cap(bytes)` calls `arena_cap` on every slot.

## 4. A function's file in the call stack and the hooks

The last function before a `#line` directive reports the `#line`'s file in `C2_frame`, `C2_backtrace` and the
hooks: its file is taken from the token after its closing brace. Replay appends its Lua call wrappers after a
`#line 1 "(c2 lua calls)"`, so the last function of every kernel said "(c2 lua calls)", and the probe and
breakpoints didn't see it.

    int g(int a) { ... }           // main.c2:2  (right)
    int f(int a) { return g(a); }  // (tail):6   (wrong: main.c2:6)
    #line 1 "(tail)"
    int tailf(int a) { return f(a); }

- Asked: take the file where the function's body ends (its `}`), not from the lookahead.
- Meanwhile: Replay puts a line between (`typedef int __c2lua_source_end;`) before its `#line`.

## 5. Pausing in a hook without a nested UI loop

`C2_set_hook` says: to pause, don't return (run the UI loop inside the hook). Replay's main loop isn't reentrant
(and its game ticks are Lua coroutines that yield at a breakpoint), so a kernel call that may stop runs on a
coroutine of its own (minicoro, from c2.c) and the hook yields it. That needs C²'s internals: `host_dbg_top`
saved and put back around the yield (the frames on the coroutine's stack), and minicoro's `mco_current_co` put
back after a crash inside it (C2_guard jumps out of the coroutine).

- Asked: a supported way: `C2_call_on_stack` / `C2_resume`, or a hook result that suspends the call
  (`C2_HOOK_YIELD`) with `C2_resume(c2, state)` and `C2_abandon(state)`; C2_guard aware of it (a crash inside a
  suspended-and-resumed call); the frame chain and the coroutine bookkeeping C²'s own.
- Meanwhile: editor/c2_lua.c does it with c2.c's statics (`host_dbg_top`, `mco_current_co`).

## 6. Line events per line, or per statement with a column

`C2_HOOK_LINE` fires on every statement, so a line with several statements fires several times; Lua's line hook
fires when the line changes. A debugger's "step over" on `a = 1; b = 2;` stops on the same line again.

- Asked: either a `C2_HOOK_NEWLINE` (only when the line changes in that frame), or the statement's column in
  `C2FrameInfo` so a host can tell them apart.
- Meanwhile: Replay's probe ignores events on the line it continued from until another line runs (at that
  depth).

## 7. Debug info without recompiling

Hooks need `C2_set_debug` at compile time (a store a statement, ~1.8x on a numeric loop), so a kernel compiled
without it can't be probed: Replay compiles a watched kernel again with it, which restarts its globals (only
`[[persist]]` ones carry over).

- Asked: either a cheaper always-on form (the line hook's "a load and a branch" without the frame stores, frames
  only while a hook is set), or `C2_set_debug` per function / per file, or a reload that keeps all globals (as
  the REPL does).
- Meanwhile: compiled again once, when its own file is first watched (docs/C2.md).

## 8. A local's type

`C2Local` has a kind and a size, not a type: a debugger can't show a struct's members, or what a pointer points to.
`C2_local_text` gives `"b = {...}"` for a struct, an address for a pointer.

- Asked: `C2Local.type`, a `const c2type *` (reflect's tables) for each local and parameter, so a host can walk
  it: a pointer's pointee, a struct's fields, nested ones; and `C2_local_text` without the `name = ` part.
- Meanwhile: Replay compiles a probed .c2 kernel with `__c2lua_t_NAME()` returning `reflect(NAME)` for each struct
  its source defines, finds a local's declared type in its function's text (`Paddle *p`), and reads the memory
  itself (checked readable first: a pointer not set yet holds anything). Plain .c kernels (no reflect) show
  addresses only.

## 9. `[[rename]]` kept as an alias for a release

1.0.0 renamed `[[rename("x")]]` to `[[name("x")]]`; the old one is now ignored without a word (the field saved
under its C name), so code that had it changes behaviour silently (Replay's typed-views test caught it).

- Asked: the old spelling accepted with a warning for a release, or an error naming the new one (as `.super()`
  got).

## 10. The compiler's stack: less recursion, or a stated need

C² 1.0.0's parser recurses deep on ordinary code: compiling games/pong.c2 needs ~600 KB of stack with gcc -O2,
more unoptimized (MSVC's debug build overflowed Windows' default 1 MB at load: Replay closed with no message). C²'s
own build links with `/STACK:8388608`; an embedder isn't told.

- Asked: the parser's expression levels with less stack (an operator-precedence loop instead of a call a level),
  and the need written in c2.h / EMBEDDING.md (or C2_compile running itself on a stack of its own).
- Meanwhile: Replay compiles each kernel on a thread with a 16 MB stack (editor/c2_lua.c compile_big), and its
  MSVC build links with an 8 MB stack, as C²'s.
