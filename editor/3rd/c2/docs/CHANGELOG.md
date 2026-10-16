## Changelog

Newest first.  Proposals marked *(MR)* came from MR.

### Dec/2026

**The c2 tool**
- `__C2C__` is the compiler's version *(MR)*: `100` for 1.0.0 (it was 1).  The tour's demo_03 prints it
  and `__C2__`; demo_54 is now `demo_54_weak_functions`.
- `c2` without a file is a REPL *(MR)*, as python's or lua's: a declaration stays, a statement runs
  once, an expression without a `;` shows its value (`.print()`).  Open brackets, a `for (...)`
  waiting for its body or a trailing operator continue on the next line.  Each input recompiles the
  session and reloads it, globals keeping their values (each initializer runs once); declaring a name
  again replaces the earlier declaration in its place (a struct's values move to its new fields).  A
  mistake or a crash costs only that line; `exit` or Ctrl-D ends it.  `c2 -h` shows the usage.
  Tests: `tests/c2/NAME.repl` is typed at the prompt.

**C² language (.c2 files)**
- Ranges counting down start at their first end and never reach the second *(MR)*, as C's loops do: `n..0`
  is n down to 1 (`for (i = n; i > 0; i--)`, it was n-1 down to 0) and `10..0..-3` is 10 7 4 1.  An
  array's indices backwards: `reversed(0..n)`.  An unsigned counter stops at the second end.
- `a..=b` *(MR)* includes its second end, either way, stepped and reversed too: `0..=10`, `10..=0`,
  `0..=10..5`.  It stops by a flag, not by going one past, so `0..=255` works in a `u8` and `3..=0` in an
  unsigned.
- `s.pos()`, `posi()`, `rpos()`, `rposi()` *(MR)*: `find()`'s position plus 1, so 0 means not found and
  `if (long at = s.pos("x"))` is true even for a find at the start.
- `[[complete]]` on a function *(MR)*: every call gives every argument (by position or by name); one left
  to its default is an error.
- `name.weak(...)` *(MR)* calls a `[[weak]]` default: from its replacement, or the default itself when
  nothing replaced it.  It was `name.super(...)`, now an error that says so.
- Glyphs *(MR)*: `for (string g : s.glyphs())` walks what a reader takes for one character (an accent,
  a skin tone, a flag, a family emoji: Unicode 15.1's extended grapheme clusters, from its own tables,
  checked against Perl's `\X` on 70,000 random strings); `s.glyphs()` elsewhere is an `array(string)`.
  The tables (5 KB) are read only by a program that uses them: start-up is unchanged.
- `x.reversed()` *(MR)* is `reversed(x)` in a for-each, and text walks back by its UTF-8 characters
  (`u32`) too, not only its bytes.  `a.reverse()` turns an `array(T)` around in place (the elements move:
  nothing copied or destroyed) and `s.reverse()` a `string`, by characters.
- `a.front()` and `a.back()` *(MR)*, C++'s names for `first()` and `last()`, on an `array(T)` (where they
  can be assigned: `a.back() += 5`) and a `string`.
- A cast to a function pointer type picks an overload *(MR)*: `((void (*)(vec2 *))load)(&v)`.
- Unit tests *(MR)*: `#import "runtime/unittest"`, then `suite("name")`, `test(cond)`, `test(cond, "fmt",
  ...)` and `test_eq(got, expected)` in any `main()`s.  A `.` or `F` per check, a count per suite with
  its failures under it (`test_eq` shows both values: numbers compare as numbers, one type's values
  field by field, others by text), a failed `assert()` in the code tested counted too, the total at the
  end, and when any failed, the exit code is the first failure's line (at most 255 on Linux and macOS).
  With `-g`, a failure inside a helper lists the calls that led there.  Book chapter 16; tour demo_62.
- `#import "dir/name.c2"`, with the extension, is the module `dir/name` (it was looked for as a library,
  and on Windows `LoadLibrary` of the `.c2` file showed a system error box).  A library that fails to
  load (a 32-bit DLL, a file that isn't one) no longer shows that box: `#import` and a script's
  `dlopen` just fail.
- Fix: `printf("%.17g", 0.1 + 0.2)` gave `0.30000000000000005`: past 15 digits, `%e`/`%f`/`%g` are the C
  library's (exact) instead of stb_sprintf's.
- Local variables are destroyed where their block ends *(MR)*: a local of a type with a `[[destructor]]`
  is freed on every way out of its block (its end, `break`, `continue`, `return`), newest first and in
  one order with `defer`s.  `return x` and `({ ... x; })` hand `x` out instead.  A destructor empties
  its value, so an explicit `x.free()` is still fine, and an all-zero value isn't destroyed again.
  `goto` and `throw` past a block don't destroy its variables.  Copying a named value whose type has a
  destructor and no `[[copy]]` (`buf b = a;`) is now an error: two variables would free one buffer.
  The containers' `push`/`insert`/`set`, map keys and the generated `T_copy` move what they store.
- `array(T)`, `map` and `set` locals are freed where their block ends too *(MR)*.  Being pointers,
  storing one in a member, a global or another container variable moves it (the local is left empty),
  assigning to one frees its old contents, and starting one as another's alias (`array(int) a =
  h.bag;`) is an error: `h.bag.copy()` or `array(int) *a = &h.bag`.  A plain `int *p = a` only looks.
- Overloading by the whole signature *(MR)*: functions with the same first parameter can share a name
  when the rest differ (`say(text)`, `say(fmt, ...)`, `say(int code, text = "error")`, `say(void)`).
  Every argument takes part, named ones too: an exact type beats a promotion, which beats a conversion; a
  pointer never fits an integer; on a tie the one without `...` and with fewer defaults wins; else an
  error names both.  Such a set's symbols spell all their parameters (`say__str__va`); sets whose
  receivers all differ keep `int_show` and pick by the receiver as before.
- `s.append("hp %d", hp)` formats and `s.append("100%")` doesn't: `append` is two overloads, and
  `appendf` is gone.  The length form is `append_n(p, len)`.
- Method calls unroll too *(MR)*: `a.push(1, 2, 3 ...)`, `s.append("x", "y" ... )`, `b.add(1, 2 ... 10)` make one
  call per argument before the `...`, on one receiver evaluated once (it was an error).
- C functions named differently on POSIX and Windows answer to both names on both *(MR)*: `mkdir` /
  `_mkdir`, `getcwd` / `_getcwd`, `strcasecmp` / `_stricmp`, `popen` / `_popen`, `setenv` / `_putenv_s`,
  `realpath` / `_fullpath`, `strtok_r` / `strtok_s`, `localtime_r` / `localtime_s`, `sleep` / `Sleep` and
  more (book, chapter 1).  Each OS's own name is called directly; the other's is a small wrapper, compiled
  only when used.  C files get them through `<unistd.h>`, `<strings.h>`, `<direct.h>` or `<io.h>` when
  the system lacks that header (on Windows, always: MSVC's own don't parse).  `c2 -C` output reaches them
  too.  The wrappers are linked by name, so a host's `C2_add_symbol` and the sandbox still override both
  spellings, and a program declaring one with its own parameter names gets no warning.
- Start-up: a module's functions (the runtime's) are compiled only when the program uses them: a hello
  world starts in ~60 ms instead of ~200, and the test suites run in about half the time.  Functions the
  host fetches by name for reloads and `C2_reflected` are kept; `C2_get` of one the script doesn't use is
  NULL.  Also: a long `main()` under `-g` no longer runs out of registers (64K, was 16K).  Only a unit's
  own text is deferred: the generated `T_free`/`T_copy` were read after their text was freed (garbage
  errors in `serial.c2` on Windows), and so were error messages' source lines.
- `eval()` reads expressions *(MR)*: `eval("max_hp(hero) - hero.hp")`, `eval("hero.hp > 40 && hero.cls ==
  MAGE")`, `eval("hero.hp = hero.hp * 2")`: numbers, text, paths into globals, calls, arithmetic (`+`
  joins text), comparisons (enums by name, structs field by field), `! && ||`, and `global = value` at
  the top.  Still no compiler involved: it works in every build, `c2 -C` included.  demo_46 shows it.
- `[[name("...")]]` on an enumerator *(MR)*: `FullAuto [[name("Full Auto")]]` is called "Full Auto" by
  `name()`, `text()`, `T.value()`, f-strings and saved files.  (`[[name("a \"b\"")]]` reads escapes now.)
  The tour's demo_22 shows it.
- `for (x : reversed(e))` *(MR)*: e back to front, as part of the loop (no copy): ranges from their last
  value (`reversed(0..10..4)`: 8 4 0), arrays and `array(T)` from the end, maps and sets newest first
  (`keys()`, `values()` too), text by its bytes.
- Fix: `for (P p : items)` with `P` owning memory (a `string` inside) freed each item's memory at the end of
  every iteration (since locals free themselves): a for-each's variable is a borrowed copy, never freed.
- `let` is `auto` in .c2 files *(MR)*: `let n = 1;`, `let *p = &v;`, `for (let x : items)` (the runtime's
  `#define let auto`).
- Reflection of an opaque struct (`FILE`) gives a size of 0 instead of an error.
- Fix: a script's `atexit(fn)` crashed at exit, `fn` being code the host had already released (c2
  releases the program after `main`).  Each program's handlers now run, newest first, as it is released
  (after `main`, at a reload, at `C2_delete`), and on `exit()`.
- Tour *(MR)*: demo_59 (a hot reload, `[[persist]]` globals carrying over), demo_60 (the sandbox) and
  demo_61 (`c2 -C`, a program as plain C).
- An overloaded name as a function pointer *(MR)*: `void (*f)(vec2 *) = load;` (or `&load`, an argument
  of that type, a `return`) picks the overload of that type; none of that type is an error listing them.
- Map and set keys that own memory *(MR)*: a struct key with a `string` or an `array(T)` inside and no
  `[[operator==]]` / `T_hash` of its own is compared and hashed field by field (it was an error asking
  for both), so equal keys match wherever their text lives, and `x.hash()` agrees.  New in the runtime:
  `value_equal(reflect(T), &a, &b)`, `value_hash`'s partner.
- Calls picked by the type they make *(MR)*: where a value's type is known (an initializer, an assignment,
  a `return`, an argument, both branches of `?:`), `make(...)` with no `make` of its own calls
  `T_make(...)`: `vec3 v = make("{1,2,3}"); quat q = make("{0,0,0,1}");`, no macros.  With no type to go
  by (`auto v = make(...)`) it is an error listing the `T_make` there are.
- An overload set whose receivers differ falls back to matching every argument when none takes the first
  one's type as is (`vec3_make(4, 5, 6)` with `vec3_make(float, float, float)`).
- Maps combine as sets do *(MR)*: `A + B` (the right one's value where both have a key), `A & B` and
  `A - B` (the left one's), `A ^ B`, and `+=`, `&=`, `-=`, `^=` in place; each walks the smaller map.
- Tour: demo_31 says that passing a value only lends it, demo_48 that a throw with no `try` aborts, and
  the sets and maps demos show their algebra.
- `assert(cond, fmt, ...)` *(MR)*: the message is printf's (`assert(n < 2, "seen at %d", n)`), its
  arguments evaluated only when the assert fails.
- The integer rules of `-det` are the language's own *(MR)*: in C², an integer division by zero crashes
  everywhere, `INT_MIN / -1` is `INT_MIN` (and `% -1` is 0), and a float converted to an integer
  saturates (NaN gives 0), on every machine and back end, without `-det`.  `-det` still gives them to .c
  files, and gives every program runtime/libm.c2's math functions.
- `x.f()` no longer falls back to a plain function `f` *(MR)*: it calls `T_f` for a `T` (`int_f`,
  `double_f`, `str_f` for a `char *`, `Vec_f`: the names overloads use), an overload by receiver, or
  `any_f`.  `int twice(int)` no longer makes `21.twice()`; `int int_twice(int)` does.
- `name.super(args)` reaches the `[[weak]]` default a replacement replaced *(MR)*, instead of `_name()`:
  `void on_oom(size_t n) { log(n); on_oom.super(n); }`.  On a function that replaces nothing it is an
  error.
- Tour *(MR)*: the two method demos are one (demo_27_methods), demo_29 is `destructors`, the runtime
  demos no longer call `.free()`, demo_47 clamps the name to 4 characters; the files from 28 on moved
  down one.

### Nov/2026

**C² language (.c2 files)**
- `__C2__` now says a file is C² (.c2 or .h2), with the language's version, 202611; `__C2C__` (1) says
  the compiler is c2.c, for C files too.  `__C2_EXT__` is gone *(MR)*.
- Attributes *(MR)*: `[[tail]]` is `[[musttail]]`; `const N = 100;` (in .c2, `const` without a type) is `constexpr auto` (it replaces `[[const]] int N`); `[[const]]` is now `[[unsequenced]]`, gcc's `const`, for functions *(MR)*;
  `[[rename("hp")]]` is now `[[name("hp")]]`; attributes may follow a declarator
  (`int f(void) [[nodiscard]] {...}`, `int s = 0 [[persist]];`, `int hp [[clamp(0, 100)]];`); `[[weak]]`
  makes a function a default that a definition without it replaces; `_name()` calls the default (as
  `super`), and the replacement's own name means itself.
- Syntax *(MR)*: `int(3.9)`-style casts for non-struct types; `if (auto *x = get())` and
  `if (int n = f(); n > 3)`; `T x = c ? a : b` converts both branches to `T` (`string s = c ? "a" :
  f"b {n}"` works, and a `string` from a variable is copied); a trailing comma in calls and parameter
  lists; `auto *p = &v`; `array(T) a, b;` declares two arrays (not an array and a `T`);
  `f(a, b, c ... x, y)` calls `f` once per argument before the `...`, with the ones after it, which
  are evaluated only once, before the first call.
- Structs that own things *(MR)*: an `array(T)`, `map` or `set` member is owned too: the
  generated `T_free` frees it (its elements through their destructors) and `T_copy` copies it, so
  `hero.free()` frees `hero.bag`.  The compiler no longer leaks the text of `[[name("...")]]` and
  `[[deprecated("...")]]`.
- `C2_guard(c2, fn, ud)` *(MR, from Replay's feedback)*: host code calling scripts survives their
  crashes (bad memory access, division by zero, stack overflow, illegal instruction, `abort()`): the call
  returns the error with the script call stack, and the program is set aside (`C2_faulted`) until a
  compile succeeds.  POSIX: handlers on an alternate stack and `siglongjmp`; Windows x64: a vectored
  handler putting back the context captured on entry.  `C2_crash_handler` and the guard now keep the
  host's own signal handlers (put back after, called for crashes outside a guard).
- A debugger API *(MR)*: `C2_set_hook` (line, call, return and breakpoint events), `C2_breakpoint`,
  `C2_depth`, `C2_frame`, `C2_local`, `C2_local_text`, `C2_local_set`: pause a `-g` script, read and change
  its variables, as Lua's debug hooks.
- `C2_list_functions` / `C2_functions` *(from Replay's feedback)*: a program's functions with their
  prototypes and a call thunk each, from the host, `.c` files included.  `C2_diagnostics`: the messages
  as records `{file, line, column, severity, message}`.
- `c2` offers its own API (`C2_new`, `C2_compile`, `C2_get`, `C2_guard`...) to the programs it runs, so a
  host program can be tried with `c2 host.c` (tour/demo_59_embedding.c); messages of compiles a program
  makes aren't echoed by `c2` (the program shows them).  `#include "/an/absolute/path.h"` works.  A
  `[[weak]]` default keeps its own parameter names when its replacement renames them (it failed to compile).
  `c2.h` includes `<stddef.h>` (`size_t`).
- `C2_set_arena(c2, 1, max_bytes)` and `C2_arena_used(c2)` *(MR, from Replay's feedback)*: the
  programs' `malloc` & co. (the runtime's containers included) from an arena the instance owns, capped,
  kept across reloads, frozen after a crash `C2_guard` caught.
- runtime/debug *(MR)*: `debugging()` (a debugger attached), `breakpoint()` (stops in it, nothing
  without one), `assert(cond)` / `assert(cond, "why")` (a macro, as C's: it reports the condition's text
  and the caller's line, and with `-DNDEBUG` doesn't evaluate it), `asserting()` (whether it does: an
  `assert(enabled |= 1)` that runs or not), and the `[[weak]]` hooks `__on_breakpoint()` /
  `__on_assert(message, location)`.
  `__FILE__LINE__` is `"file:line"`; as a default value, the caller's.
- From Replay's feedback: `c2 -C` output no longer depends on `-fno-strict-aliasing` (memory is accessed
  through `may_alias` types; gcc and clang at `-O2` give the JIT's output on the whole tour, and the c
  test mode builds with `-O1 -fstrict-aliasing`, which catches it at -O1's cost; a run at `-O2` also
  found stb_sprintf printing `INT_MIN` wrong when built so: patched, see 3rd/README.md); `a[-1]` on an `array(T)` is its last element (it read the hidden
  header); an overload's name (`int_show` for `show(int)`) clashing with a function of the user's own is
  an error that says so, not a bare "redefinition".
- Libraries (`#import "SDL3"`, `#pragma comment(lib)`) are also looked for next to the importing file and
  next to `c2`; when none loads, the message lists the names and folders tried.
- Tour: demo 07 converts enums to strings and back *(MR)*; demo 43, the words the containers share
  (`count()`, `has()`, `find()`, `copy()`, `clear()`, `free()`, `for`), and the demos after it move up one
  *(MR)*.  tests/c2-reload does 100 reloads per mode, with 500 s (Windows took over 240).
- Tour *(MR)*: numbered `demo_01_...` to `demo_57_...` in teaching order (`tour/sort.py` renumbers
  after adding one); the FFI demo from plain C is a `.c` file; `make tour` / `make.bat tour` go back with
  `b` and quit with `q`.  The benchmark table shows the faster time of each row in bold (`tests/bench.py`
  prints it so).
- README: the comparison is now *C, C² and C++*, with FFI, and what C++ has that C² doesn't (templates,
  inheritance, lambdas, references, typed exceptions, threads).
- Containers *(MR)*: `a.copy()` copies each element (a `string` through its `[[copy]]`: it was a
  shallow copy before, so freeing both freed the strings twice); `a.find(v)` (index or -1) and
  `a.has(v)`, comparing as map keys do; `a.first()`, `a.capacity()`, `a.data()`, `a.begin()`/`a.end()`;
  `m.copy()` and `s.copy()` for maps and sets.
- Hashing *(MR)*: `x.hash()` on every value (runtime/hash, part of the runtime): numbers, enums,
  pointers, `char *` by text, structs field by field (not `[[skip]]` ones), arrays, maps and sets in any
  order; a `T_hash` replaces it.  kit.hash.h's `hash32`/`hash64`, `unhash32`/`unhash64`, plus
  `memhash(p, n)` and `strhash(s)`.  `runtime/set.c2` imports the map module (sets live there).
- `printf` and its family *(MR)*: stb_sprintf (3rd/stb_sprintf.h) by default, so output is the same
  on every platform (`%p` without `0x`, `%'d` with thousands separators); `-DC2_NO_STB_SPRINTF` builds
  with the system's.  Wide `%ls`/`%lc` still go to the system's; `%Lf` is `%f` (C²'s long double is a
  double).  `c2 -Crt` output uses it when `stb_sprintf.h` is on the include path.
- `eval("puts(\"hi\")")` reaches all of C²'s built-in C library once a program calls `eval`, not only
  the functions the program itself calls.
- Several `main()`s *(MR)*: all run, the imported modules' first, then the program's own files';
  each group sorted by file path, then as written; each gets what it takes of `(argc, argv, env)`; the
  first that returns non-zero ends the program with that result, else the last one's result is the
  program's.
- Strings *(MR)*: `string()`, `string("text")`, `string(NULL)`, `string(f"...")`, `string(s)` and
  `string("fmt %d", n)` (the old `string(p, len)` is `string_n(p, len)`); a `string` passes as a
  `const char *` in a call's arguments (`puts(f"hp {hp}")`), and is an error elsewhere (`.data()`);
  `split(delims, max_separators = 0)`, `lines()`, `array(string).join(sep)`, `match`/`matchi`
  (kit.string.h's wildcards), `find`/`findi`/`rfind`/`rfindi`, `count(c)`.
- Arrays destroy the elements that leave them (`free`, `clear`, `erase`, `resize`): an
  `array(string)`'s `free()` frees its strings (they leaked).
- `try(fn)`, `try(fn, arg)` and `try(fn, a, b)` *(MR)*.  Overloads on a function pointer's
  signature work now (the receiver key spells its parameters).
- `runtime/debug.c2`: `stacktrace(num, skip = 0)` *(MR)*, the `-g` call stack as text.
- The runtime includes saving/loading and documents (runtime/serial, runtime/doc) *(MR)*, and
  starts in about a third of the time: the c2 tool generates each function at its first call (`-eager`:
  all before `main`), and the compiler's name tables (registers, private names, typedefs, enumerators,
  keywords) are hashed.  A program with the whole runtime starts in ~90 ms here (it was ~65 ms with
  less of it, ~280 ms with serial).
- `eval()` reaches the C library functions a program uses (`eval("puts(\"hello\")")` said "no such
  function"); a deprecated function's warning no longer repeats from generated code.
- `#import "SDL3"` *(MR)*: when there is no module by that name, the library (SDL3.dll,
  libSDL3.so / .so.0, libSDL3.dylib / .0.dylib), from the system's path, then here; `#import "a;b;c"` tries
  each name in order, and the first that loads wins.  A library imported so whose name has SDL in it
  takes over the C functions it has (`memset` is `SDL_memset`), except `rand`/`srand` (SDL's differ) and
  the memory functions (`malloc`, `calloc`, `realloc`, `free`, `strdup`: one allocator for all memory).
- C and C²: `alloca` (and `_alloca`, `__builtin_alloca`) on every platform; `__FUNCSIG__` and
  `__FUNCTION__`; "';' expected" and the like are reported on the line that misses it, not on the next
  token's *(MR)*; on Windows, c2 switches the console to UTF-8 (chcp 65001) *(MR)*.
- README: the whole benchmark table, and a C² / C / C++ feature table *(MR)*.
- The runtime comes without asking *(MR)*: a `.c2` program has `#import "runtime"` (strings,
  arrays, maps, sets, coroutines, try/throw, reflection) when the runtime is there to find; writing it is
  still fine.  `-noruntime`, and `C2_runtime(c2, 0)` for a host, leave it out.  So `string`, `array`,
  `map` and `set` are taken names in .c2 (a function called `set` no longer compiles).
- A library's own headers *(MR)*: `#include <SDL3/SDL.h>` reads SDL's headers, as a C compiler
  would: a `<header>` that isn't the C standard's is looked for in `-I`, then `CPATH` / `C_INCLUDE_PATH`
  (`INCLUDE` on Windows), then the system's folders; not found is an error (it was ignored with a note).
  The standard's headers stay C²'s own, from any `-I`; one C² lacks is left out quietly (`<setjmp.h>` now
  gives `jmp_buf`, and Windows' `<process.h>` `_beginthreadex`).  `tour/demo_57_ffi_sdl3.c2`.  On the
  way, what real headers need:
  - identifiers up to 127 characters (longer than 31 were cut, and two that shared 31 clashed); bigger
    tables (functions, typedefs, structs, enumerators, globals) and hashed lookups for macros, globals,
    functions and the prescan's names; members grown as needed;
  - a header's `static` functions compiled only when used, and its `extern` variables imported only when
    used (Xlib's `_Xdebug`, curses' `acs_map`);
  - `__has_attribute(x)` and friends after macro expansion (glibc's `__glibc_has_attribute`);
  - `sizeof` and `typeof` of an expression at file scope (`sizeof(((T *)0)->field)` in
    `SDL_COMPILE_TIME_ASSERT`);
  - a struct defined twice the same way (C23; two headers each defining `struct timespec`);
  - GCC's type macros (`__SIZE_TYPE__`...), as glibc's headers use them.
  Checked with SDL3's headers (Linux and Windows settings) and glibc's, zlib, Xlib, cairo, curses,
  libpng, expat, fontconfig.
- Fixes found by having the runtime everywhere: overloads were missed once a program had 256 function
  names (the runtime has more), and two modules' private functions of one name were taken for overloads;
  a variable now hides a module alias of its name (`#import g = "..."` broke a `g.name` inside the
  runtime); a prototyped overload defined further down no longer became an import; call-by-name tables
  skip functions taking `int v[3]`.
- `tests/benchmarks`: the unused `#include <unistd.h>` is gone (Windows has none).
- `tests/verify.py` is now `tests/test.py` *(MR)* (`make test` and `tests/test.bat` call it).
- The `sandbox_byname` test asks for `strnlen` (in glibc, macOS's libc and ucrtbase.dll alike, and not in
  C²'s table) instead of `getpid`, which Windows only has as `_getpid`: it failed there.
- Map and set keys that own memory *(MR)*: a key type with `[[operator==]]` and `T_hash(T *)`
  compares and hashes through them, and the map keeps its own copy of each key (the type's `[[copy]]`,
  freed with its destructor).  `string` has `string_hash`, so `map(string, V)` and `set(string)` compare
  keys by their text: long keys no longer duplicate, and a key's temporary no longer dangles.  Missing
  `T_hash` is a compile error (and a key type with a destructor needs both).  Saving and loading use
  them too (`c2type.keyops`, new), and hot reload moves such maps entry by entry.
- `[]` on maps and sets, `+=` / `-=` on sets *(MR)*: `ages["bo"] += 7` is `ages.at("bo")`,
  `seen[k]` is `seen.has(k)`, `seen += k` adds `k` once, `seen -= k` removes it (fine when missing).  In
  .c2, `m[i]` is now always by key (a loop walks the entries); C keeps `m[i]` as the i-th entry.
  Set theory between two sets (`A + B`, `A - B`, `A ^ B` and their `=` forms) is in IDEAS, not done.
- `string s = "text";` and `s = "text";` own the string the constructor made: a long text was freed
  twice before (the temporary was destroyed after the variable took it).
- One loop for everything *(MR)*: `for (T x : things)`.  Ranges `a..b`,
  half-open both ways (`0..n` is 0 to n-1, `n..0` n-1 down to 0), with a signed constant step as a third
  part (`0..n..2`, `n..0..-2`); two variable ends need a step (the direction is never guessed at run
  time).  Text: `char` walks bytes, `u32` UTF-8 characters (`string`, `char [N]`, `const char *`).
  Arrays, `array(T)`, maps, sets: `T x` a copy that owns nothing, `T *x` (or `auto *x`) in place, `const
  T *x` to read; a map's entries, `m.keys()`, `m.values()`; a set's keys.  `reflect(T)` walks a type's
  fields, and a type with `bool T_next(T *it, X *out)` walks itself.  `0..10` lexes as a range in .c2.
  Tour demo 40; the demos after it move up one.
- Reflection and saving, one API: `x.verb(args)` *(MR)*.  `any` is a value and its type
  (`c2ref` before); a parameter of type `any` takes any value (the compiler passes its type and
  address), and `x.f()` on a value with no `f` of its own calls `any_f(x)`, so the runtime's `any_*`
  functions are methods of every value.  Renamed: `dump(x)` → `x.print()` (`x.print(stderr)`),
  `value_text` → `x.text()`, `to_json5(x)` / `to_xml(x)` → `x.json5()` / `x.xml()`, `save_json5(path, x)`
  / `save_xml` → `x.save(path)` (XML for a `.xml` path), `load_json5(path, x, &errors)` / `load_xml` →
  `x.load(path, &errors)`, `from_json5(text, x)` / `from_xml` → `x.parse(text)` (XML when it starts
  with `<`), `reflected(path)` → `global(path)`, `reflected_in(x, path)` → `x.find(path)`,
  `ref_text(r)` / `ref_set(r, text)` → `r.text()` / `r.set(text)`, `reflect_globals()` /
  `reflect_functions()` → `globals()` / `functions()` (the old two remain), `invoke` → `eval`;
  documents: `doc.open(path)` / `doc.parse(text)` (by extension, by first character), `d.real()` →
  `d.number()`.  Loading's messages name the type (`Hero.bag[1].count: ...`).
- `T.f(...)` calls `T_f(...)`, a function that belongs to the type (`doc.open(path)`), also where a
  module of the same name is imported.
- Functions by name *(MR)*: `eval("heal(hero, 20)", &result, &errors)` (runtime/serial) calls
  one of the program's functions from text: arguments by position or by name, defaults for the
  missing ones, globals (or their parts) passed as themselves or by address, other values read as
  loading reads them; `hero.hit(30)` calls `Hero_hit(&hero, 30)`.  `reflect_functions()` lists them
  (`c2func`: name, result, parameters with their names, types and whether optional, and a `call`).
- `foreach_field(T, X)` *(MR)*: a compile-time loop, `X(name)` once per field of `T` (as
  reflection sees them), each expansion compiled where it stands.
- `[[pure]]` checked: a pure function that writes a global or calls one that isn't pure (C's math and
  string functions are; `string`'s getters are marked `[[pure]]`) gets a warning.
- Fixed: `&s.f` on a small struct local (`Vec a; memcmp(&a.x, ...)`) was "cannot take the address":
  its members lived in registers.  `typeof(x.bits)` of a bit-field is its type (so `h.lvl.print()` works).
  A program with more than 2048 MIR items (big ones under `-g`) failed with "too many items": 16384
  now, found by hash.
- `[[pure]]` *(MR)*: C23's `[[reproducible]]` under a shorter name (gcc's `pure`): a call only
  computes its result, so throwing the result away is warned about; `[[reproducible]]` and
  `[[unsequenced]]` (gcc's `const`) do the same.
- An attribute C² doesn't know, in a `.c2` file, is a warning (`unknown attribute [[nodiscrad]],
  ignored`): a typo used to do nothing without a word.  Namespaced ones (`[[gnu::cold]]`) stay quiet.
  `__has_c_attribute` knows C²'s own attributes.
- The book has a chapter on attributes (18): all of them in one table, `[[pure]]`, and `[[persist]]`.
- By name *(MR)*: `reflected("hero.pos.x")` finds a global's part by path (`hero/bag[2]`,
  `scores[Ada]`, through pointers to structs): a `c2ref` with its type and address.  `reflected_in(x,
  path)` starts from any value, `reflect_globals()` lists the globals (a module's private ones and
  `[[skip]]` ones left out), `ref_text(r)` shows one, `ref_set(r, "250")` sets one from text.  The host
  has `C2_reflected(c2, path)`.
- What a field accepts *(MR)*: `[[clamp(min, max)]]` on numbers (and lists of them), `[[clamp(N)]]`
  on text (at most N characters, UTF-8; first named `[[range]]` and `[[maxlen]]`), `[[comment("...")]]`.  Loading and `ref_set` keep the
  nearest end of a range, or cut the text, and report it; saves write comments as `//` (JSON5) and
  `<!-- -->` (XML).  On the wrong kind of field they are errors.  `c2field` gains `comment`, `min`,
  `max`, `maxlen`, and `C2_CLAMP` in its flags.
- Reflection tables and enum names no longer carry over from one compile to the next in the same
  process (a host compiling several scripts, or reloading one, got stale tables).
- Tour demo 45, a console; hooks and SDL3 move to 46-48.
- Loading, and XML *(MR)*: `load_json5(path, x)` / `from_json5(text, x)` read a value back through
  its reflection table; `to_xml`, `save_xml`, `load_xml`, `from_xml` do the same in XML.  Fields match
  by name (or `[[rename]]`); a missing one keeps its value, an unknown one is ignored; owned values are
  rebuilt and the old ones freed; what doesn't fit is reported with its path
  (`hero.bag[1].count: an integer expected, not text`) and the rest still loads.
- Documents *(MR)*: `runtime/doc` parses JSON5 and XML into one tree of nodes, read by path
  (`d.integer("/window/width", 1280)`, `d.text("/button/@id")`, `d.count("levels")`), with a default
  for a missing value; a document that doesn't parse says where and why.  The parsers are rewritten
  from Kit's kit.data (JSON5 by Dominik Madarasz and r-lyeh, XML by Tor Andersson, public domain),
  fixed to return errors instead of stopping, to decode escapes, to read `1e5` as a float, to stop at
  the end of an unterminated string, to check that closing tags match, and to limit nesting.
- `runtime/serial` and `runtime/doc` are imported on their own (`#import "runtime/serial"`): in
  `#import "runtime"` they tripled the time every script took to compile.  `string_truncate(s, n)`.
- A C header included by a module (`<stdarg.h>`) declares its names for everyone, as in C: `va_list`
  was private to the first module that included it.
- Tour demos 43 (saving and loading) and 44 (documents); hooks and SDL3 move to 45-47.
- Saving, part C *(MR)*: `to_json5(x)` and `save_json5(path, x)` (new `runtime/serial`) write any
  value as JSON5 through its reflection table: structs as objects, arrays and `array(T)` as lists, enums
  by name, maps with text or enum keys as objects (others as `[key, value]` pairs), floats with the
  fewest digits that read back the same, `NaN`/`Infinity`.  `[[rename("health")]]` saves a field under
  another name; `[[skip]]` fields, pointers (but `char *`) and unions are left out.  The file is
  written to `path.tmp` and then renamed over `path`: whole, or not at all.  Tour demo 43 (hooks and
  SDL3 move to 44-46).
- `dump`, `to_json5` and `save_json5` free the copy they make (a named value with owned members was
  copied and leaked).  `typeof(Vec(1, 2))` is the type of that value.  A module's private function can
  be declared before it is defined.
- An enum's tag is a type name, as a struct's or a union's: `Dir d;` for `enum Dir d;` *(MR)*.
- Container methods *(MR)*: `a.push(x)`, `a.count()`, `ages.set("ana", 31)`, `ages.at("bo") += 7`,
  `seen.add(3)`, `x.free()`: the runtime's array, map and set macros, called as methods (on locals,
  members, parameters).  In .c2 a function-like macro right after `.` or `->` isn't expanded, so
  `.set(` is the method even though `set(K)` is a macro.  `array_foreach` / `map_foreach` iterators
  are plain element pointers.
- Reflection, part A *(MR)*: `reflect(T)` / `reflect(expr)` gives a `const c2type *` the compiler
  builds (name, kind, size, fields with exact offsets and bit-fields, enum names and values, element
  types, the `[[destructor]]` and `[[copy]]`); `string`, `array(T)`, `map(K, V)` and `set(K)` are kinds
  of their own.  `each_member`, `enum_name`, `dump(x)`, and f-strings print a whole struct, and an
  enum by name (`{e:d}` for its number).  `[[skip]]` on a field leaves it out of `each_member`, `dump`
  and saves; on a struct, union, enum or typedef, reflection knows nothing about the type.  `c2.h`
  declares the tables for hosts.  New `runtime/reflect`, tour demo 42 (hooks and SDL3 move to 43-45).
- `{"text"}` in a brace initializer builds a `string` member through its constructor, and in .c2 an
  array can be initialized from another of the same type (`int b[3] = a;`).
- `string_delete` is now `string_free` (`s.free()`) and `co_destroy` is `co_free` (`c.free()`), like every
  other deallocator *(MR)*.
- The runtime's folder is `runtime/` (was `rt/`) *(MR)*: `#import "runtime"` brings in all of it
  (`runtime/runtime.c2`), `#import "runtime/string"` one module.  `c2 -Cruntime` is another name for
  `c2 -Crt`.
- `#import g = "module"` names a module *(MR)*, in place of `#import "module" as g` (now an
  error that says so): the name first, like C++'s `namespace g = ...`.
- Folder modules *(MR)*: `#import "x"` takes `x.c2`, then `x/x.c2`, then `x/index.c2`.
- A constructor function converts *(MR)*: `string s = "hi";`, `f("hi")` for `f(string)` and
  `return "hi";` call `string("hi")`, as the constructor's first parameter takes a `char *` and the
  others have defaults.
- The tour in a new order *(MR)*: modules and scoped macros right after the preprocessor,
  overloading and arguments with the other function features, struct names and `.` on pointers next
  to methods; renumbered 01-44, each demo using only what the earlier ones showed.
- The book follows the tour's order: headers and modules in chapter 3, overloading with the other
  function features, struct names and `.` on pointers in the Methods chapter, the runtime (strings,
  containers, coroutines, try/throw) before debugging and C libraries, hooks with debugging.  Its
  string examples use `string s = "hello"`.
- Commutative operators *(MR)*: `2 * v`, `1 + v` and `3 == v` use the `v * 2` / `v + 1` / `v == 3`
  function; `[[noncommutative]]` (or `[[nocommutative]]`) on it says no.
- try/throw: only calls that may lead to a `throw()` are followed by a check (a whole-program call graph);
  the try demo went from a check after every call to three.
- Structs that own things *(MR)*: a struct with `string` (or other `[[destructor]]`) members gets
  `T_free` and `T_copy` member by member, nested structs and arrays included.
- `string` *(MR)*: `a < b` (so `> <= >=`, and sorting), `"x" + s`, `s += 'c'`.  Operator lookup no
  longer lets a `char` match a `char *` parameter, or the reverse.
- Copies *(MR)*: `[[copy]] T T_copy(const T *)`; storing or returning a named `T` copies it, so
  `string b = a;` gives `b` its own buffer.  Containers (`array_push`, `map_set`) move what they store.
- try/throw now unwind *(MR)*: every call returns through its `defer`s and destroys its temporaries;
  a flag checked after each call (only in programs that throw) replaced the coroutine pool, so `try` costs
  a call, works in `c2 -C` output and needs no minicoro.  `try`/`throw` moved to `runtime/try`.
- Destructors and temporaries *(MR)*: `[[destructor]] void T_free(T *)`; a call's `T` result is
  destroyed at the end of its statement unless it is stored, assigned or returned.
- f-strings *(MR)*: `f"{name}: {hp:.1f} hp"` makes a `string`, with the conversion picked by type.
- `T(x)` with `x` a temporary `T` is `x` (`string(f"...")`).  A typedef's name is a constructor too: `Vec3(1, 2, 3)`.
- Overloading by receiver: `load(vec2 *)` / `load(vec3 *)`, picked by the first argument, `<receiver>_<name>`
  symbols *(MR)*.  `x.f()` also finds `T_f()` for a typedef'd anonymous struct.
- Operators on structs *(MR)*: `[[operator+]] vec3 vec3_add(vec3, vec3);` for
  `+ - * / % == < <= > >= [] += -= *= /= %=` and unary `-` (`!=` from `==`, the other comparisons from
  `<`); operator functions may have defaulted extra parameters; `string` has `==` and `+=`.
- Hot reload *(MR)*: `[[persist]]` globals keep their values, `__on_reload()` runs after a reload.
- Review fixes *(MR)*: exact array lengths only for `.c2`/`.h2` declarations (plain `.h` keep C's
  meaning); a changed default is an error; a warning when parameter names change between declarations,
  when a `goto` skips a zeroed declaration, and when a member hides a method; `[[musttail]]`; clearer
  errors for `21.f()`, defaults using later parameters and pointers to `v[3]`.
- Constructors: `vec3(1, 2, 3)`, `vec3(z: 9)`, and `vec3 vec3(...)` as a type's own *(MR)*.
- Modules: `#import "dir/name"`, `[[export]]`, everything else private; `runtime/` is now made of modules *(MR)*.
- Type aliases `i8`..`i64`, `int8`..`int64`, `u8`..`u64`, `uint8`..`uint64`, `f32`/`flt32`, `f64`/`flt64` *(MR)*.
- `f()` means `f(void)`, as in C23 and C++ *(MR)*.
- Swift-style named arguments: `box(h: 3)`, the same as `box(.h = 3)` *(MR)*.
- `[[indeterminate]]` (C++26) and its alias `[[unclear]]`: a local that is not zeroed *(MR)*.
- `defer` and `countof` as keywords; `x.f()` on a struct `T` first looks for `T_f()`.
- `21.twice()` is a method call on an `int`; `21.0.twice()` and `21.f.twice()` on floats *(MR)*.
- File-scoped macros: `.h2` headers keep their macros, except what they `#export`.
- Optional parameters that use the earlier ones, defaults on function pointers, named arguments.
- Method calls `x.f(a)`, `p.x` on pointers, struct names as type names, exact array lengths `v[3]`.
- Zeroed locals, the common headers always included, 8-character constants, nested functions.
- Self tail calls run in constant stack (a warning says when they can't).
- Hooks: `__on_enter` / `__on_leave` for profilers and call stacks.

**C and its extensions (.c and .c2)**
- `[[math(precise)]]`, `[[math(libc)]]`, `[[math(fast)]]` on a function *(MR)*: which `sin`, `pow`...
  its calls reach, with or without `-det`: runtime/libm.c2's (included when a file asks for it), the C
  library's (`__c2_libc_sin`, even under `-det`), or faster ones (none yet: a warning, and the C
  library's).  runtime/libm.c2's functions are `__libm_sin`...; `-det` adds the standard names as
  `[[weak]]` wrappers.
- A global array of numbers with a constant initializer is data now, not code run before `main`
  (`-det` compiles 20 ms faster: libm's tables).
- `c2 -det` / `C2_set_deterministic(c2, 1)` *(MR, from Replay's feedback)*: the same results on
  every machine, for lockstep and replays.  An integer division by 0 crashes on ARM too (its divide gives
  0), `INT_MIN / -1` is `INT_MIN` and `INT_MIN % -1` is 0 (x86 crashed), and a float converted to an
  integer is the same out of range (NaN 0, else the nearest end; x86 gave `INT64_MIN`).  Defines
  `__C2_DETERMINISTIC__`.  No measurable cost on the benchmarks.
- runtime/libm.c2 *(MR)*: C²'s own math functions, which `-det` includes in every program (.c too):
  exp, exp2, expm1, log, log2, log10, log1p, pow, sin, cos, tan (Payne-Hanek for any argument), atan,
  atan2, asin, acos, the hyperbolics and their inverses, cbrt, hypot, erf, erfc, tgamma, lgamma, and the
  float versions.  Only `+ - * /` and `sqrt`, each rounded once, so the same bits on every machine;
  measured under 0.52 ulp for most, under 0.81 for the rest but tgamma of a negative (1.8).  Each is
  `[[weak]]`: a program's own `sin` replaces it.  `tests/c2/libm_det.c` checks a hash of thousands of
  results, the same on every platform and mode; tests/libm/ has the generators and the accuracy checks.
- `c2 -C`: a function or global named as the C library's (libm.c2's `sin`), or with a reserved name
  (`__dev_t`, `_X`), is renamed in the output (`c2_u_sin`), after the system headers: the C compiler
  took our `sin` for its builtin (gcc used glibc's), and lacc's `__dev_t` clashed with glibc's.
- Coroutines: a guard page under each stack (overflowing it is a crash report, not a corrupted heap),
  and 8 MB stacks for interpreted programs (MIR's interpreter uses kilobytes a call: `c2 -i` crashed
  on rt_coro.c2's deep recursion).
- A function's parameters stayed visible after its body: a later `typedef int x;` was hidden by an
  earlier parameter `x` (lacc's declarator-abstract.c failed with -det).  `C2_diagnostics` freed a file's
  text with the wrong allocator (a crash after some errors).
- A constant shift is folded as it runs: the count mod 32 for an `int` (`1 << 40` was 0 folded, 256 at
  run time).  A constant float converted to an integer out of range folds as `-det` says, everywhere.
- No fused multiply-add anywhere: `c2 -C` output and its runtime say so to the C compiler (ARM's gcc
  fuses by default), and so does c2 for stb_sprintf, so `printf` prints the same digits on ARM.
- `[[unroll]]` and `[[unroll(N)]]` before a `for`, `while` or `do` *(MR)*: the body is compiled N
  times in a row, with the condition tested between the copies, so one jump back per N iterations (a
  sum over an array: 25% faster with 4).  Plain `[[unroll]]` makes one copy per iteration for a loop
  counting between constants (up to 64), 4 otherwise.  A label, `static` or nested function in the
  body is an error, and the copies' warnings are said once.
- Tour and book: `[[unclear]]` (shorter) instead of `[[indeterminate]]` *(MR)*;
  `demo_43_dlsym_sdl3.c2` and `demo_44_ffi_sdl3.c2`, named by what they show *(MR)*.
- GNU labels as values: `&&label` and `goto *p`, also in `static void *tab[] = {&&a, &&b}` (threaded
  interpreters).  In `c2 -C` output they need GCC or Clang.
- Statement expressions: a label before the last statement (`done: r; })`) keeps `r` as the value;
  `({ ... s; }).x` and `(struct P){1, 2}.y` take postfix operators.
- Incomplete arrays: `extern int a[];` sized later in the file, and tentative `int a[];` (one element).
- GNU zero-length arrays (`char data[0]`), a stray `;` in a struct, `HUGE_VALL`.
- `-T` text mode: NaN and infinity in float data.  `c2 -C`: structs passed to `...` (printf of a struct
  of doubles) follow the ABI.
- The c2m suite passes: the tests meant to be rejected count as passing when C² rejects them, and the
  19 it can't run (c2m's own builtins and the like) are skipped, each with a `.skip` file saying why.
- `char a[] = ("wat");`: a string literal in parentheses initializes an array.
- `c ? NULL : p` has `p`'s type (`NULL` is a null pointer constant), as C requires.
- `__builtin_*_overflow`; `__has_builtin`, `__has_attribute`, `__has_c_attribute` in `#if`.
- Same results on every platform *(MR)*: `%ld` works on Windows too (fixed while compiling),
  gcc's bit-field layout everywhere with `#pragma ms_struct` for MSVC's, structs through `...` to C.
- `[[nodiscard]]` and `[[deprecated("why")]]` warn; the other standard attributes are ignored *(MR)*.
- `defer` (TS 25755) as `_Defer`, `_Countof` (C2y), GNU statement expressions `({ ... })` *(MR)*.
- K&R function definitions, `L"..."` / `L'x'` / `wchar_t` and `<wchar.h>`, `_Pragma`, digraphs, trigraphs.
- C23: `#embed`, `__has_include`, `__has_embed`, `#warning`, `#elifdef`, `__VA_OPT__`, digit separators,
  `bool`/`true`/`false`, enums with a fixed type, `typeof`, `auto`, `constexpr`, `u8'x'`.
- Uninitialized locals in `.c` follow C, with a warning when read before being set.

**Runtime (runtime/)**
- runtime/intern: `intern(s, len = SIZE_MAX)` gives one pointer per distinct text (equal texts compare
  with `==`); `intern(&str)` / `str.intern()` for a `string` (an overload); `intern_count()`,
  `intern_free()` (kit.stable.h's `stable`, `stable_len`, `stable_nuke`).
- `e.name()` on an enum value (`"EAST"`, NULL for no name); `t.first()` / `t.last()` on a string (0 when
  empty); `m.reserve(n)` / `s.reserve(n)` on maps and sets.
- printf prints infinities and NaNs as C does (`inf`, `nan`; stb_sprintf wrote `Inf`, `NaN`), and a NaN
  without its sign, the same on x86 (which makes -nan) and ARM.
- Enums by name, both ways, as the enum's own functions *(MR)*: `Dir.name(EAST)` ("EAST"),
  `Dir.value("EAST")` (a `Dir`; `-1` as a `Dir` when no enumerator has the name, or
  `Dir.value("UP", NORTH)`), `Dir.count()`.  `T.f(...)` on an enum with no `T_f` of its own is
  `enum_f(reflect(T), ...)` (runtime/reflect: `enum_name`, `enum_value`, `enum_count`); a program's own
  `Dir Dir_value(const char *)` wins.  `strhash(s, len = 0)` *(MR)*: with a length, the hash of the text's first `len` bytes at
  most (never past its end).
- try/throw *(MR)*: `try(fn, arg)` returns 0 or the code of a `throw(code)` below it; coroutines
  from a pool underneath.
- `string` *(MR)*: the constructor `string("hi")` (was `string_from`), `a + b`, `a - b` (removes every
  occurrence), `s[-1]`, `+=`/`-=`/`==` with another string, `remove`, `string_fmt`, `appendv`.
- Coroutines *(MR)*: `runtime/coro` on minicoro (`3rd/minicoro.h`): `co_create`, `co_resume`, `co_yield`,
  `co_status`, `co_destroy`; 1 MB stacks; hot reloads are refused while one is suspended.
- `map(K, V)` and `set(K)` in `runtime/map.c2` (part of `#import "runtime"`): dense entries plus a hash index.
- `string`: small-string optimized, 23 bytes inline *(MR: SSO design)*, plus `append`,
  `appendf`, `copy`, `equal`, `clear`, `reserve`, `string()`.
- `array(T)`: a plain `T *` with a hidden header *(MR: based on min.c)*.

**Embedding and tools**
- Hot reload: a persisted map or set whose key or value type changed moves entry by entry.
  `C2_safe_reload(c2, 1)` (off by default) makes the script's functions count themselves in and out,
  and refuses a compile while any runs (a script calling the host, which compiles, would return into
  released code).
- Every `tests/` suite has its LICENSE: ours (c2, c2-abi, c2-debug, c2-errors, c2-reload) are
  public domain (the Unlicense); c2m and benchmarks are MIR's (MIT), as lacc's and andrewchambers_c's
  were already theirs.
- Hot reload, a `[[persist]]` struct whose type changed *(MR)*: it moves field by field, through
  the reflection tables of both programs (when they import the runtime): fields match by name (or
  `[[rename]]`), numbers convert and meet a new `[[clamp]]`, an enum keeps its value's name, arrays keep
  their items (an `array(T)` is rebuilt when `T` changed), strings and containers move, function pointers
  inside move to the new functions; what can't move starts again with a warning naming it
  (`'hero.tag' starts again: its type changed from 'int' to 'string'`), dropped fields are freed.  It
  also catches a struct whose fields changed but whose size didn't (before, it was copied byte for byte).
- Sandboxed `exit()`, `_Exit()`, `quick_exit()` and `abort()` *(MR)* don't end the host: the
  script leaves every function, running their defers and passing any `try`, and the host's call returns;
  `C2_exited(c2, &code)` tells it (and clears it), `C2_run_main` returns exit's code.  `atexit()` is refused.
- `C2_sandbox(c2, on)` and `c2 -sandbox` *(MR)*, off by default: a sandboxed script's `remove`,
  `unlink`, `rename`, `fopen` for writing, `system`, `popen`, `exec*`, `dlopen`, `dlsym`,
  `MoveFileExA`... fail when called (-1, NULL or 0, errno `EPERM`; the runtime's saves return false), and
  nothing else is looked up by name in the C library or the OS (`'getpid' isn't available in the
  sandbox`, at compile time).  The host's symbols and the libraries it loaded still work.  A guard
  against mistakes, not a security boundary.
- `c2 -C -prefix ui_` *(MR)*: what the output defines is renamed `ui_...` (`ui_init`, `ui_main`,
  no C `main`), so several scripts compiled ahead of time link into one program.  The c2-abi suite
  links two, both with the runtime's string.
- Ahead of time without `c2_rt.c` *(MR)*: c2.c defines `c2_rt()`, so `c2 -C` output links with C²
  built as a library (`C2_NO_MAIN`), the way a game that embeds C² already has it, and gets the same C
  library, coroutines and try/throw as the JIT.  `c2 -Crt` stays, for programs without C² in them.
  The c2-abi suite builds and runs one such program.
- `make release` *(MR)*: optimized, no debug symbols (Windows `/DNDEBUG /MT /O2`); plain `make` builds
  with debug symbols (Windows `/DNDEBUG /Zi`, Linux/macOS `-O2 -g`).  `clang` combines with either, in any
  order.  The Makefile rebuilds `./c2` when switching.
- `c2-book`: `make test` runs every example of `docs/LANGUAGE.md` and compares its output with the book's
  *(MR)*.
- Call stacks show which frames resumed a crashed coroutine.
- `-T` (MIR text): `float` globals with an initializer are written `1.5f`, as MIR's reader wants; six lacc
  tests failed on it ("data operand is not of data type").
- Crash reports show each frame's variables *(MR)*: `hit(e = NULL, dmg = 5) at game.c2:5`, and the
  locals in scope below it.  `-g` keeps variables in memory for that (about twice as slow on call-heavy
  code, as `-O1` alone was 20%).  `verify.py` turns off Windows Error Reporting for its runs, so crashing
  tests exit at once.
- Windows: `C2_crash_handler` also installs a vectored exception handler, since an access violation in JIT
  code never reaches the C runtime's `SIGSEGV` (it can't walk frames without unwind data) *(MR)*.
- `-g` compiles at most at `-O1`: `-O2` dropped stores to the call stack's frames, so a crash in a small
  function showed garbage *(MR)*.  New suite `c2-debug` (an `abort()`, a null pointer, a crash in
  a coroutine, each checked against the call stack expected), and `make test` runs the other tests with
  `-g` too (mode `debug`).
- `verify.py` writes the book's examples with `\n` line ends on Windows too (`#embed` saw `\r\n`).
- `math.h`: the remaining `float` variants (`sinhf`, `lgammaf`, `lrintf`, `fmaf`...) and `fpclassify`.
- Debugging *(MR)*: `c2 -g` / `C2_set_debug` keep a script call stack, `C2_backtrace()` returns it and
  `C2_crash_handler(1)` prints it on a crash; `c2 -C` writes `#line` directives, so C debuggers step
  through the `.c2` source.
- `demo_embed.c` is now `example.c` (`make example`), rewritten *(MR)*: host symbols without a signature (`C2_add_symbol`) and with one
  (`C2_declare`, `C2_add_function`, `C2_add_variable`), a script that disagrees with the host, hot reload
  with `[[persist]]` and `__on_reload`.  A `.c2` script declaring a host function with other parameters is
  now an error (it became an overload that could never link).
- `#pragma comment(lib, "SDL3")`: a script binds a C library itself, as LuaJIT's `ffi.load` *(MR)*.
- `demos/` is now `tour/` (suite `c2-tour`, `make tour` runs it all) *(MR)*: new demos for C23, the C23
  preprocessor, qualified and aliased module names, and SDL3 by `dlsym` or by header + library; it replaces
  `demo_tour.c2`, `demo_module.c2` and `demo_sdl3.c2`, in teaching order: related demos sit together (constructors then destructors; string,
  its operators, f-strings; coroutines then try/throw).  A test whose first lines say `make test: skipped` is.
- `make test` runs our suites first (c2, c2-errors, c2-tour, c2-book, c2-abi, c2-reload), then c2m, lacc, andrewchambers_c.
- Typed host symbols: `C2_declare`, `C2_add_function`, `C2_add_variable` *(MR)*.
- `extern int (*fp)(int);` got its own storage instead of the host's variable (the parameter list reset `extern`).
- Hot reload contract in `c2.h`; `C2_keep_previous`, `C2_get_previous`, `C2_release_previous`;
  `tests/c2-reload/` (a host harness, in every mode).
- `C2_get` of a global without an initializer returned a wrong address.
- Lazy generation never worked on Windows: MIR's stub for a function's first call wrote its addresses
  10 bytes off (over its own instructions) and called the generator with a misaligned stack.  Fixed in
  `3rd/mir-x86_64.c` (marked `C²:`), the first changes to the vendored MIR.
- `CMakeLists.txt` moved to `docs/` (`cmake -S docs -B .build-cmake`); `make.bat` builds with `/O2`.
- Folders: MIR's sources in `3rd/` (was `mir/`); our own suites are `c2-*`: `tests/c2-errors/` (was `tests/c2/errors/`),
  `tests/c2-abi/`, `tests/c2-reload/`, and `demos/` runs as `c2-demos`.  `make test` / `make bench` stop early without `c2`.
- Less stack while compiling: argument lists of calls live on the heap (a `/Od` Windows build overflowed
  its 1 MB stack on nested `({ })`); `make.bat` gives `c2.exe` an 8 MB stack, as on Linux.
- Tests for compile errors and warnings: `NAME.expecterr` (`tests/c2-errors/`).
- Renamed to C²: `c2.c` / `c2.h` and the `C2_` API.
- `C2_load` / `C2_unload`: bind a header and a dynamic library, no extension needed.
- `C2_compile` returns the error text; tests run per suite (`make test c2`); `make tour`, `make demo`.
- Demos: `demo_tour.c2` (every feature), `demo_sdl3.c2` (an SDL3 window), `demo_embed.c` (the host side).

**Docs**
- `docs/LANGUAGE.md` *(MR)*: the C² language as a book, in teaching order, with every example run for
  its output; the README keeps a summary.
- `demos/`: one `demo_NN_<feature>.c2` per C² feature, a few lines each, numbered in reading order (each adds
  one idea to the earlier ones); `make test` runs them (suite `c2-demos`) *(MR)*.
- `IDEAS.md` sorted by value for effort; designs for reflection (with Kit's API), operator attributes
  (`[[operator+]]`) and modules (`#import`).
