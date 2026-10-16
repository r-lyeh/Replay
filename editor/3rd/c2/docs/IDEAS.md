## Ideas
What's left to do, by priority.  Finished work is in CHANGELOG.md (an idea that's done leaves this file).
Effort is a rough guess at the size of the change in `c2.c` (S: < 100 lines, M: a few hundred, L: a large
change or a design question first).

### 1. Next
- **Units: `10Km 1024KiB 10cm 3ft`** (M): if wanted, user-defined literal suffixes that call a function
  (watch hex literals: `0x1F`).
- **C functions that differ by OS, the rest** (S-M): `stat` / `_stat64` (the struct differs: a C²
  `struct stat` of its own, filled from either), `fopen` of UTF-8 paths on Windows (`_wfopen`), and
  `c2 -C` output that builds on the other OS (it takes the compiling machine's side today).
- **Iteration, the rest**: `[[unroll]]` on a for-each; glyphs back to front (`s.glyphs().reversed()`);
  Unicode's rule GB9c (Indic conjuncts, Unicode 15.1: its `InCB` property isn't in the tables yet).
- **Generics with `T` and `S`** (L) *(MR)*: `T add(T one, T two) { return one + two; }` makes a version
  per argument types, as C++ templates; `S` a second type.  To settle: reserved only where not declared,
  or always in .c2; calls where T can't be deduced (`zero(int)()`); mixed int/double arguments; generic
  structs (`pair(int, string)`); overloads with a generic version; where versions live (`add__int` in
  `-C` output).  Today's nearest: macros with `typeof`, and `array(T)`, `map(K, V)`, `set(K)`.
- **Hot reload, the rest** (M): `[[persist]]` without the runtime's reflection (the compiler could emit
  the tables for persisted types alone), so plain `.c` files can persist; stable function addresses
  across reloads (a jump table the host keeps); keeping the previous program alive until suspended
  coroutines finish, instead of refusing the reload.  Reload cost: each compile with the runtime takes
  ~60 ms on Linux (it was ~0.2 s) and several times that on Windows (see Start-up).
- **Start-up, the rest** (M): a hello world takes ~60 ms (it was ~200: a module's functions are compiled
  only when used, Dec/2026); most of the rest is reading the runtime's declarations and macros.  Next: an
  on-disk cache of them keyed by a hash of source and options (MIR's `MIR_write` / `MIR_read` for the
  bodies), and `-det`'s `[[weak]]` libm functions compiled only when used (~40 ms; a weak default reached
  through `name.weak()` or a hook must still be kept).
- **Allocators** (M, runtime/heap.c2): one function type,
  `typedef void *(*allocator)(void *p, size_t size, size_t align = 0, bool unclear = 0);` (`a(0, n)`
  malloc, `a(p, n)` realloc, `a(p, 0)` free; `size = -1ull` the block's report, `-2ull` the thread's,
  `-3ull` the program's).  Which one, from the narrowest: a container's own (`map(K, V) m
  [[allocator(arena)]]`, kept in its header), a file's or module's (`#pragma allocator(arena)`), the
  program's (`set_allocator(a)`).  `#pragma allocator_debug(callstacks, leaks)` wraps it to record call
  stacks and report leaks at exit.  Out of memory: a 1 MiB reserve freed, then `__on_oom()` (`[[weak]]`).
  `arena_allocator(buffer, size)` for fixed budgets.  **zloc** (github.com/peterigz/zloc) *(MR)* fits:
  a single-header TLSF allocator (O(1), any power-of-two alignment, pools added and removed, a linear
  allocator, remote pools for GPU memory); vendored as runtime/zloc.c2 behind the one signature.  Not the
  default: the system malloc stays the program's allocator.
- **Eval, the rest** (S-M): a call's arguments as expressions (`heal(hero, level * 2)`: today a global, a
  part of one or a literal), locals of a paused frame (the debugger's `C2_local`), `?:`, and `+=`.
- **Crash containment, the rest**: a cheaper `C2_set_debug` (one store per call, the line from the
  return address: ~1.8x today on numeric loops); the Windows path of `C2_guard` run on Windows.
- **Arena, the rest**: a host's own allocator (`C2_set_allocator(c2, alloc, realloc, free, ud)`), and
  `aligned_alloc`.  Fits *Allocators* above.
- **Safe mode** (L): bounds-checked pointers and arrays, null checks, overflow and shift traps,
  inserted by the compiler (2-3x slower).  Start with the cheap ones (null, division, array indexes with
  a known length, `array(T)` indexes against their count).
- **More save formats** (M each) *(MR)*: INI (sections are the top struct's fields), CSV (an array of
  structs, a row each), msgpack (a transport).  Each a writer and a reader over the same tables and the
  `runtime/doc` tree.
- **Overloading, the rest**: interfaces
  (`typedef { load, save } I;`); sets whose receivers all differ still pick
  by the first argument alone (`f(int, double)` and `f(double, int)`: `f(1, 2)` is the first).
- **Reflection, simpler** (M-L) *(MR)*: simplify the `reflect()` API and hide its plumbing types
  (`c2type`, `c2field`, `c2enum`, `c2kind`, `c2global`, `c2func`, `c2param`, `member_next`,
  `enum_name/count/value`, `reflect_path`, `reflect_global`) behind fewer names: likely `any` and a few
  methods (`x.fields()`, `T.fields()`, `f.name`, `f.value`, `x.find("a.b")`), the descriptors staying the
  runtime's own.  Rethink `foreach_field(T, X)` (a macro per field, compile time) at the same time: a
  for-each over a type's fields (`for (auto f : T.fields())`, unrolled at compile time so `x.f` is typed)
  could replace it.  Callers to move: runtime/serial.c2, doc.c2, hash.c2, unittest.c2, eval, the tour's
  demo_43 and the book's chapter 15.

- **A one-page quick reference** (S-M) *(MR)*: the whole of C² on one A4 (DIN) page, as MiniScript's
  ([QuickRef PDF](https://miniscript.org/files/MiniScript-QuickRef.pdf)): dense columns of short
  examples, little prose.  What C² adds to C only (C itself assumed): types and literals, functions
  (defaults, named arguments, overloads, `...`), methods and operators, ownership (`[[destructor]]`,
  `[[copy]]`), strings, `array`/`map`/`set`, for-each and ranges, modules, attributes, reflection,
  `try`/`throw`, coroutines, debug, and the `c2` command line.  Kept in docs/ next to the book (the
  source checked by the book's tests, so its examples stay true), exported to PDF.

### 2. Maybe
- **Ranges as Python's?** (S): today a range is half-open the same way in both directions: `10..0` is
  `0..10` walked back (9 ... 0), and a step counts from there (`10..0..-3`: 9 6 3 0), so `n..0` walks an
  array's indices backwards.  Python's `range(10, 0, -3)` starts at the first end instead (10 7 4 1),
  which reads more directly but makes the backwards walk `n-1..-1` (`n..0` would touch `a[n]`: it would
  want a warning).  Not decided.
- **Sandbox, the rest** (S-M).  `C2_sandbox(c2, 1)` / `c2 -sandbox` is done.  Next:
  - **`C2_sandbox_dir(c2, "saves/")`** *(MR)*: a folder sandboxed scripts may write in.  `fopen` for
    writing, `remove`, `rename` (both ends) and `mkdir` allowed for paths inside it, refused elsewhere.  A
    path is made absolute against the folder, `.` and `..` resolved, refused if it leaves the folder;
    links resolved before the check (`realpath` / `GetFinalPathNameByHandle`).  Several folders: call it
    again.  Saves (`x.save(path)`, `path.tmp` + rename) then work in the sandbox, in that folder only;
  - `assert()` failures unwind to the host as `abort()` does;
  - `-C` output: a sandboxed `c2_rt()` (a flag in the generated `c2_init`);
  - sockets and the network: refused already (outside C²'s table); say so in the docs;
  - reading: limit `fopen` for reading to folders as well, if mods should not read the player's files.
  It stays a guard against mistakes; for hostile code the answer is a separate process.
- **From Replay's feedback** (feedback.md, Nov/2026).  Done: crash containment (`C2_guard`), an arena per
  program, determinism (`-det`), debug hooks, function lists, diagnostics.  Open:
  - **A real sandbox** (L): safe mode + a capped arena + an instruction/time budget (a counter on loop
    back-edges and calls, like Lua's count hook).
  - **Faster code** (L): MIR is about half of `gcc -O2` on some code (ed25519: 12 ms vs 6).  Inlining
    small functions in C² itself (before MIR) is the cheapest lever.
  - **Ahead of time (`c2 -C`)** (S): say in the output's header that `c2_rt.c` needs `-std=c11`
    (`timespec_get`) and coroutines `minicoro.h` on the include path; run the tour both ways in `make test`.
  - **WASM** (M): `-C` output through emscripten, plus minicoro's WASM backend; a demo settles it.
  - **A versioned specification** (M): what each `__C2__` version promises (the book as the spec), and
    maybe `#pragma c2 202611`.
  - **A parse API** (L): the syntax tree with positions (C² compiles in one pass: a second representation).
  - **Editor support** (M-L): a header for clangd spelling the extensions as macros, then a language
    server (diagnostics first).
- **A debugger, the rest**: hooks, breakpoints, frames and locals are done (`C2_set_hook`...).  Open:
  watch expressions (Eval, above); the Debug Adapter Protocol from the host (a small server in c2.c), so
  VS Code or Visual Studio show breakpoints, variables and the stack; native JIT frames for gdb would
  need MIR to emit DWARF/PDB (not soon; `c2 -C` output with `#line` already works in gdb).
- **[[math(fast)]]** (M): faster math functions where there are (SIMD over arrays, approximations with a
  stated error, the CPU's instructions); today it warns and uses the C library's.
- **The runtime inside c2**: one file to ship, the runtime always matching the compiler.  A generated
  `runtime_embed.c` (each `runtime/*.c2` as a string, ~130 KB, committed so `cl c2.c` keeps working); a
  `runtime/` folder on disk wins, else the built-in copy; messages name `<runtime>/string.c2:42`;
  `c2 -runtime-dump dir/`; `C2_runtime_dir(c2, "data/rt")`, `C2_add_module(c2, name, text)`.
- **Reflection, the rest**: loading's messages name the variable (`hero.hp: ...`, needs the argument's
  text in the `any`); a module's exported functions in `functions()`; the host calling by name
  (`C2_eval`); variadic functions; `[[clamp]]` on a global.
- **The benchmarks table**: refreshed by hand with each change that may move it; a weekly run needs CI or
  a scheduled task on the Windows box.
- **Closures** (L) *(MR)*: nested functions that use the enclosing function's variables; `try { }
  catch` blocks *(MR)*, `foreach` bodies as functions, callbacks without `void *arg`, `co_create({
  ... })` would build on it.  The question is lifetime: captures that outlive the frame go to the heap.
  Captures through plain C function pointers need a hidden struct or trampolines.
- **Outside C test suites** (M each) *(MR)*, each a `tests/<name>/` suite with a `.skip` per test we
  can't run: [c-testsuite](https://github.com/c-testsuite/c-testsuite) (single-file tests, easiest
  first); [gcc's torture tests](https://gcc.gnu.org/onlinedocs/gccint/C-Tests.html) (GPL: fetched, not
  vendored; GNU extensions skipped by the hundred);
  [llvm-test-suite](https://github.com/llvm/llvm-test-suite) `SingleSource/`;
  [Fujitsu's](https://github.com/fujitsu/compiler-test-suite) `C/`;
  [CompCert-small-tests](https://github.com/AbsInt/CompCert-small-tests) (`abi/`: compare with c2-abi).

### 3. Postponed
- **Calls over many values, the declared forms** (S-M) *(MR)*.  Done: `f(a, b, c ... x)` at the call
  site.  Designed, not built:
  - **`free(a, b, c)`** by the compiler: one free per argument by its type (`[[destructor]]` →
    `T_free(&a)`, containers → their free, a plain pointer → `free(p)`), each set to NULL after; a
    temporary or something that owns nothing is an error.  Fixes C's `free()` on an `array(T)` crashing.
  - **`print(...)` / `prints(...)`**: each argument printed by its type (numbers and text directly,
    structs, enums and containers through reflection); no newline added; `fprint(stream, ...)`.
  - **The group anywhere, `[a, b ...]`** *(MR)*: `printf("%s\n", ["hello", "world" ...])`, `a.push([1, 2,
    3 ...])`.  Today the group must come first (`f(a, b ... x)`); this is the same thing with its edges
    marked, and `f(a, b ... x)` stays as the shorthand for a leading group.  The `...` inside says it is
    a group of arguments, not a value: each element still picks its own overload (`["x", 1, 2.5 ...]`),
    which no array could hold.  Better than `[1, 2, 3]` alone (reads as an array: `push([1, 2, 3])` on an
    `array(array(int))`, `printf` silently called twice) and than `[1, 2, 3]...` (a list made then
    spread).  To settle: `[x ...]` with one element is an error (it reads as GNU's range `[0 ... 9]`,
    which stays free for ranges later); one group per call (two: zip or product?); `f([[...` lexes as
    an attribute.  It keeps `[ ]` for **array literals** (`array(int) a = [1, 2, 3];`, `test_eq(v,
    [1, 2, 3])`; `{1, 2, 3}` is an error today), and spreading an array variable at run time
    (`b.push(xs...)`: one type, a loop) is a separate idea, after those.
- **Operators, the rest**: `[[operator=]]` from another type (`s = "hi"`): on hold, implicit conversions
  on assignment are where surprises come from; `s.assign("hi")` stays.  `[[operator=]]` as another
  spelling of `[[copy]]` *(MR)*: same signature and meaning, but `[[copy]]` also runs where no `=` is
  written, so the name should say it is the copy.
- **`[[packed]] struct x {};`** (S), on hold: unaligned atomics and some vector instructions fault on
  ARM64, and packed structs by value must match clang on each ABI.  Test on macOS/ARM64 first.
- **`C2_load`, the rest**: headers needing more compiler extensions (inline asm, `__builtin_*`, MSVC
  intrinsics), `long` in MSVC-built libraries (32-bit there: a per-library size and a warning), and
  scoping a plain `.h`'s macros (`windows.h`).
- **Coroutines, the rest**: values through `co_yield(v)` / `co_resume` (minicoro's push/pop storage).
- **`[[pure]]`, the rest** (S-M): writes through a pointer parameter, calls through function pointers;
  then use it: the same pure call twice computed once, hoisted out of loops, `__attribute__((pure))` in
  `-C` output.
- **A Lua-like API** (M-L).
- **Native executables and DLLs** (M with libtcc compiling the `-C` output in-process); other back ends:
  QBE, Cranelift, LLVM (each a large dependency).
- **Modules, the rest**: methods for private types, `__m3_x` showing in some messages, separate
  compilation.
- **`a["b"]` as `a.b`** (M) for constant strings; with a run-time string it is reflection.
- **Local macros scoped to a loop or a function** (L for little gain): file-scoped macros in `.h2`
  give most of the benefit.
- **API polish**: `C2_undef` / `C2_reset_options`, a `C2_run_main` that tells "no main" from a result of
  -1, diagnostics through a callback.

### 4. From the reviews, not picked yet
- **More tests** (postponed): one test per pair of features used together; differential testing against
  gcc with generated programs (Csmith/YARPGen); a fuzzer feeding arbitrary bytes to `C2_compile` under
  ASan (a game compiles text it didn't write).
- **Docs**: say near the top of the README that C² is not a security sandbox; a short limitations box
  (64-bit only, one translation unit, built-in headers, `long` is 64-bit); `C2_load`'s `header` is a
  path.
- **Prelude names**: the always-included headers declare names games use (`y0 y1 j0 j1 jn yn`, `gamma`,
  `index`, `time`...): drop the obscure ones from the `.c2` prelude, and let a file-scope definition
  shadow a prelude declaration the file never uses; a test for `struct stat` and `stat()`.
- **Modes outside `make test`**: run `--modes interp` and `--modes c` over all suites now and then
  (the interpreter's coroutines and two C-mode failures were found that way, Nov/2026).

### 5. Questionable: probably not worth it
- **`0.0d`, `0u`-style untyped literals**: C converts already; new suffixes make code less portable.
- **Tail calls to other functions**: a new MIR instruction in every back end.
- **MIR as a DLL**: smaller `c2.exe` but one more file, no stable ABI between MIR versions, no help on
  iOS/consoles, no effect on script speed.
