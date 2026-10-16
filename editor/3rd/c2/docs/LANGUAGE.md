# The C² language

C² is C with a set of additions that make everyday programming shorter and safer, without leaving C
behind. A C² program is a C program: the same types, the same memory, the same calling convention, the
same libraries. What C² adds is mostly about saying things once: no headers to include for the basics,
no `struct` keyword everywhere, functions that know their defaults, values that clean up after
themselves.

This book teaches the language in order. Each chapter uses only what the chapters before it showed,
plus one new idea, and every complete example in it was compiled and run to produce the output shown
under it. The same progression, one feature per file, is in [tour/](../tour/).

The [README](README.md) covers the rest: how to run `c2`, how to embed it in a program, which parts of
standard C are supported, and how C² is built and tested.

**Contents**

- Part I, C made convenient: [1. A first program](#1-a-first-program) ·
  [2. C23, everywhere](#2-c23-everywhere) · [3. Headers and modules](#3-headers-and-modules) ·
  [4. Types and data](#4-types-and-data) · [5. Blocks and functions](#5-blocks-and-functions)
- Part II, functions and types: [6. Arguments](#6-arguments) · [7. Methods](#7-methods) ·
  [8. Constructors](#8-constructors) · [9. Owning values](#9-owning-values) · [10. Operators](#10-operators)
- Part III, the runtime: [11. Strings](#11-strings) · [12. Arrays, maps and sets](#12-arrays-maps-and-sets) ·
  [13. Coroutines](#13-coroutines) · [14. Errors: try and throw](#14-errors-try-and-throw)
- Part IV, programs: [15. Reflection](#15-reflection) · [16. Debugging](#16-debugging) ·
  [17. C libraries](#17-c-libraries) · [18. Attributes](#18-attributes)
- [Appendix: C and C² side by side](#appendix-c-and-c²-side-by-side)

---

# Part I: C made convenient

## 1. A first program

C² compiles two kinds of files. A `.c` file is plain C: C² compiles it as a C compiler would, so
existing code keeps working. A `.c2` file is C², with everything in this book turned on.

```c
int main() {
    char *s = strdup("no #include needed");
    printf("%s, sqrt(2) = %.3f\n", s, sqrt(2));
    free(s);
}
```

Output:

```text
no #include needed, sqrt(2) = 1.414
```

Two things are missing compared with C, on purpose:

- **No `#include`s for the basics.** A `.c2` file always sees `<stdio.h>`, `<string.h>`,
  `<stdlib.h>`, `<math.h>`, `<stdint.h>` and `<stddef.h>`, and the C functions that POSIX and Windows
  name differently, under both names on both: `mkdir` and `_mkdir`, `getcwd` / `_getcwd`, `chdir`,
  `rmdir`, `unlink`, `access`, `isatty`, `fileno`, `getpid`, `sleep` / `usleep` / `Sleep`,
  `strcasecmp` / `_stricmp`, `strncasecmp` / `_strnicmp`, `popen` / `_popen`, `fseeko` / `_fseeki64`,
  `ftello` / `_ftelli64`, `setenv` / `unsetenv` / `_putenv_s`, `realpath` / `_fullpath`, `strtok_r` /
  `strtok_s`, `localtime_r` / `localtime_s`, `gmtime_r` / `gmtime_s` and `timegm` / `_mkgmtime`. So code
  written for either system runs on both. (C files get them from `<unistd.h>`, `<strings.h>`,
  `<direct.h>` or `<io.h>`: where the system has no such header, C² puts in its own.) Other headers are
  included as usual.
- **`int main()` means what it says.** In C² (as in C23 and C++), an empty parameter list means "no
  parameters", the same as `(void)`. Calling `main(1)` or `answer(1)` below is an error, where C would
  quietly accept it:

```c
int answer() { return 42; }
int main() {
    printf("%d\n", answer());   // answer(1) wouldn't compile
}
```

Output:

```text
42
```

Run a program with `c2 file.c2`. Its `main` runs right away (C² compiles to machine code in memory,
then calls it) and its result is the exit code.

### Trying things out

`c2` with no file is a prompt, like `python`'s or `lua`'s. Type a declaration and it stays; type a
statement and it runs once; type an expression without a `;` and its value is shown, by `.print()`
(chapter 15). A line that leaves a bracket open, a `for (...)` still waiting for its body, or ends
with an operator, continues on the next one:

```text
$ c2
> int hp = 75;
> hp * 2
150
> int heal(int n) { return n + 10; }
> for (int i = 0; i < 3; i++)
..     hp = heal(hp);
> hp
105
> struct Hero { string name; int hp; };
> struct Hero h = {"Ada", hp};
> h
Hero { name = "Ada", hp = 105 }
```

Each input is compiled with the declarations before it and the program reloaded, keeping the
globals' values (chapter 18's `[[persist]]`, for every global typed at the prompt), so an
initializer runs once. Declaring a name again replaces the earlier declaration in its place, as in
Python: a function gets its new body, a global its new value, a struct its new fields (with its
values moved over, field by field). A mistake, or a crash, only costs that line. Ctrl-D (Ctrl-Z,
Enter on Windows) or `exit` ends it; `c2 -g` shows a crash's call stack.

## 2. C23, everywhere

C23 is the latest C standard, and C² has most of it, in `.c` files too. If you learned C before 2023,
these are the new everyday tools:

```c
enum dir : unsigned char { NORTH, EAST, SOUTH, WEST };   // an enum with a fixed type
int main() {
    constexpr int SIZE = 0b1000;            // a named constant (binary literal), usable as an array size
    int grid[SIZE] = {};                    // {} zeroes everything
    auto speed = 2.5;                       // the type comes from the value: double
    typeof(speed) twice = speed * 2;        // the type of an expression
    bool ok = twice == 5.0 && sizeof grid == 32;   // bool, true and false are keywords
    static_assert(sizeof(enum dir) == 1);   // the message is optional
    int *none = nullptr;
    printf("%s %d %d\n", ok ? "true" : "false", 1'000'000, none == NULL);   // ' separates digits
}
```

Output:

```text
true 1000000 1
```

In a `.c2` file, `let` is another name for `auto`: `let speed = 2.5;`, `let *p = &v;`,
`for (let x : items)`. (It is the runtime's `#define let auto`, so a `.c` file, or `c2 -noruntime`, keeps
`let` a plain name, as C has it.)

In a `.c2` file, `const` without a type is `constexpr auto`: `const N = 100;` is a named constant of the
value's type (an `int` here; `const PI = 3.14159;` a `double`), usable as an array's size or a `case`
label. `const int N = 100;` keeps C's meaning, a variable you can't change:

```c
const COLS = 8;
const SCALE = 0.5;
int main() {
    int row[COLS];
    printf("%zu %g\n", countof(row), COLS * SCALE);
}
```

Output:

```text
8 4
```

The preprocessor learned new tricks too: `#embed` pastes a file's bytes into an initializer,
`__VA_OPT__(x)` produces `x` only when a variadic macro got arguments, and `#elifdef` / `#elifndef`
shorten `#elif defined(...)`. A `.c2` (or `.h2`) file has `__C2__` defined, to the language's version
(`202611` now), and the `c2` compiler defines `__C2C__` for C files too, to its own version (`100`:
1.0.0), so a header shared with other compilers can tell them apart:

```c
// file: embed_me.txt
hello from a file
```

```c
#define LOG(fmt, ...) printf(fmt "\n" __VA_OPT__(,) __VA_ARGS__)
#ifndef __C2__
#error "save me as .c2"
#endif
int main() {
    static const char text[] = {
#embed "embed_me.txt"
    , 0 };
    LOG("embedded: %s", text);
    LOG("no arguments: __VA_OPT__ dropped the comma");
#ifdef __C2C__
    LOG("compiled by c2");
#elifdef __GNUC__
    LOG("compiled by gcc");
#endif
}
```

Output:

```text
embedded: hello from a file

no arguments: __VA_OPT__ dropped the comma
compiled by c2
```

**Multi-character constants.** C has always allowed `'ab'`, a character constant with several
characters, but left its value up to each compiler. C² defines it: the characters are packed in source
order, so `'AB'` is `0x4142` everywhere, and a `.c2` file allows up to 8 of them (a `long long`). They
make readable tags, and since they are constants they work as `case` labels:

```c
int main() {
    long long tag = 'SAVEGAME';
    printf("%llx\n", tag);
    switch (tag) { case 'SAVEGAME': puts("a save game"); }
}
```

Output:

```text
5341564547414d45
a save game
```

## 3. Headers and modules

A program soon outgrows one file. C² keeps C's `#include` and makes headers keep their macros to
themselves, and adds modules, which keep their names to themselves.

### Macros that stay home

In C, a header's macros leak into every file that includes it: a header's `MIN` breaks your own `MIN`.
In C², macros defined in an included `.h2` (or `.c2`) file are visible only in that file and in the
expansions of its own macros. `#export NAME` (or `#export define NAME ...`) makes one visible
everywhere:

```c
// file: minmax.h2
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define CLAMP(x, lo, hi) MIN(MAX(x, lo), hi)
#export CLAMP
```

```c
#include "minmax.h2"
int main() {
#ifndef MAX
    printf("%d, and MAX isn't defined here\n", CLAMP(42, 0, 10));
#endif
}
```

Output:

```text
10, and MAX isn't defined here
```

Include guards keep working (a header sees its own guard). Plain `.h` files behave as in C.

### Whose headers

The C standard's headers (`<stdio.h>`, `<string.h>`, `<stdint.h>`...) are C²'s own, built in and
mapped onto its C library: they are never read from disk, whatever `-I` says, and the few it doesn't
have (`<threads.h>`, `<stdatomic.h>`...) are left out quietly. Any other `<header>` is a library's,
read as a C compiler reads it: from the `-I` folders, then the folders in `CPATH` and `C_INCLUDE_PATH`
(and `INCLUDE` on Windows), then the system's (`/usr/local/include`, `/usr/include`...). Not found is an
error. So `#include <SDL3/SDL.h>` or `#include <zlib.h>` works when the library's headers are
installed; a library's `static inline` helpers are compiled only if the program calls them.

### The runtime, without asking

A `.c2` program has the runtime (`#import "runtime"`: strings, arrays, maps and sets, coroutines,
`try`/`throw`, reflection, saving and loading, documents, the call stack) without importing it:
`string`, `array`, `map` and `set` are always there. Writing `#import "runtime"` too is harmless.
`-noruntime` (`C2_runtime(c2, 0)` for a host) leaves it out.

### Several `main()`s

A program may have more than one `main()`: a module can bring its own, to set things up. They all
run, one after the other: the imported modules' first, then the program's own files'; within each,
sorted by the files' absolute paths, then in the order a file has them. Each takes what it wants of
`(int argc, char **argv, char **env)`, and can change `argv` for the next ones. The first that returns
non-zero stops the program with that result (a module whose setup failed); otherwise the last one's
result is the program's.

### `#import`

`#import "dir/name"` brings in `dir/name.c2` once, however many times it is imported (`#import
"dir/name.c2"`, with the extension, is the same). It is searched
next to the importing file, in `-I` folders, and next to `c2`. A module can also be a folder: without a
`dir/name.c2`, C² takes `dir/name/name.c2`, then `dir/name/index.c2`. That is how `#import "runtime"`
finds `runtime/runtime.c2`. In a module, only what is marked
`[[export]]` (a C23 *attribute*: chapter 4 has more) is public: functions, globals, structs, unions, enums and typedefs. Everything else is
private to the module, so two modules can each have a helper called `clamp_` without clashing, and
`static` isn't needed.

```c
// file: lib/greet.c2
static int calls;                                    // private, like everything not exported
const char *greeting(void) { return "hello"; }       // private
[[export]] void greet(const char *who) { calls++; printf("%s, %s (%d)\n", greeting(), who, calls); }
```

```c
#import "lib/greet"
#import g = "lib/greet"                      // imported once: g = only adds a name for it
const char *greeting(void) { return "hi"; }  // ours: the module's private greeting() doesn't clash
int main() {
    greet("plain");
    greet.greet("qualified");                // module.name
    g.greet("aliased");
    printf("%s\n", greeting());
}
```

Output:

```text
hello, plain (1)
hello, qualified (2)
hello, aliased (3)
hi
```

A module's names can be written qualified, `module.name`, with the module's file name or with a name of
your own: `#import g = "lib/greet"`. The name comes first, so a list of imports lines up by what you
type.

Exported names keep their C names, so the host and C code see them unchanged. Prototypes of C
functions stay public. A module's overloads of one name are all exported or all private.

A module's macros stay inside it too, unless `#export`ed, as a header's do.

## 4. Types and data

### Short names for sized types

`i8`, `i16`, `i32`, `i64` and `u8` ... `u64` are `int8_t` ... `uint64_t`; `f32` and `f64` are `float`
and `double`. The longer `int8` ... `uint64`, `flt32` and `flt64` are spelled out the same way. A
program's own `typedef ... i32;` still works.

```c
int main() {
    i8 a = -1; u16 b = 65535; i64 c = 1LL << 40; f32 d = 0.5f;
    printf("%d %u %lld %g\n", a, b, c, d);
}
```

Output:

```text
-1 65535 1099511627776 0.5
```

### Locals start at zero

In C, a local without an initializer holds whatever was in that memory, and reading it is a classic
bug. In C², every local starts zeroed: numbers are 0, pointers NULL, structs and arrays all zeros.

```c
struct Vec { float x, y; };
int main() {
    int n; char *p; Vec v; int a[4];
    printf("%d %d %g %d\n", n, p == NULL, v.y, a[3]);
}
```

Output:

```text
0 1 0 0
```

A `goto` that jumps past such a declaration into its scope gets a warning, since the jump skips the
zeroing.

Zeroing costs time on big buffers you are about to fill anyway. `[[unclear]]` leaves one alone
(`[[indeterminate]]` is the same, under its C++26 name):

```c
int main() {
    [[unclear]] char buf[1 << 16];   // 64 KB, not cleared
    snprintf(buf, sizeof buf, "filled by hand");
    puts(buf);
}
```

Output:

```text
filled by hand
```

That `[[...]]` is a C23 **attribute**, like the `[[export]]` of chapter 3. Two more are useful every day: `[[nodiscard]]` warns when a
call's result is ignored, and `[[deprecated("why")]]` warns at each call. Warnings don't stop the
program. Several attributes can share one list: `[[export, nodiscard]]`.

```c
[[nodiscard]] int must_use(void) { return 1; }
[[deprecated("use new_api")]] void old_api(void) {}
int main() {
    must_use();   // warning: the result is discarded
    old_api();    // warning: deprecated
    puts("still runs");
}
```

Output:

```text
example.c2:4: warning: the result of 'must_use' is discarded ([[nodiscard]]; (void) to ignore it)
example.c2:5: warning: 'old_api' is deprecated: use new_api
still runs
```

`[[unroll]]` before a `for`, `while` or `do` compiles its body several times in a row, so the loop
jumps back once per few iterations instead of every time. `[[unroll(N)]]` makes N copies;
plain `[[unroll]]` copies the body once per iteration when the loop counts between constants (up to 64
times), and 4 times otherwise. The condition is still tested between the copies, so any number of
iterations works, and `break` and `continue` too. It pays on short bodies in hot loops (summing an
array went 25% faster with `[[unroll(4)]]`); on big bodies it only makes the code bigger.

```c
int main() {
    int a[10] = {3, 1, 4, 1, 5, 9, 2, 6, 5, 3}, sum = 0;
    [[unroll(4)]] for (int i = 0; i < 10; i++) sum += a[i];   // 4 copies; 10 isn't a multiple: fine
    int dot = 0;
    [[unroll]] for (int i = 0; i < 3; i++) dot += a[i] * a[i + 3];   // 3 copies, one per iteration
    printf("%d %d\n", sum, dot);
}
```

Output:

```text
39 44
```

A body that is copied can't hold what must exist once: a label, a `static` variable or a function
defined inside it is an error under `[[unroll]]`.

### Arrays that know their length

`countof(a)` is the number of elements of an array (from C2y, the next C standard). Unlike the old
`sizeof a / sizeof a[0]`, it refuses a pointer instead of returning a wrong number:

```c
int main() {
    int primes[] = {2, 3, 5, 7, 11};
    for (int i = 0; i < countof(primes); i++) printf("%d ", primes[i]);
    puts("");
}
```

Output:

```text
2 3 5 7 11 
```

In C, an array parameter like `int v[3]` is just a pointer: any array, or any pointer, can be passed.
In a `.c2` file, `int v[3]` takes exactly an array of 3; another length, or a pointer, is a compile
error. C's `v[static 3]` ("at least 3") keeps its meaning:

```c
int sum3(int v[3]) { return v[0] + v[1] + v[2]; }
int sum_any(int v[static 3]) { return v[0] + v[1] + v[2]; }
int main() {
    int three[3] = {1, 2, 3}, four[4] = {10, 20, 30, 40};
    printf("%d %d\n", sum3(three), sum_any(four));   // sum3(four) wouldn't compile
}
```

Output:

```text
6 60
```

This only applies to declarations written in `.c2` (or `.h2`) files: a plain `.h` header keeps C's
meaning, so C libraries are unaffected.

### Casts written as calls

`int(3.9)`, `float('A')`, `u8(300)`: a type that isn't a struct, then its value in parentheses, is the
cast `(int)(3.9)` (as in C++). A struct type's `T(...)` is its constructor (chapter 8).

```c
int main() {
    printf("%d %g %d %g\n", int(3.9), float('A'), u8(300), double(7) / 2);
}
```

Output:

```text
3 65 44 3.5
```

## 5. Blocks and functions

### Declarations in conditions

`if (auto *p = find(id)) { ... }` declares `p` for the `if` and its `else`, and tests it; `if (int n =
count(); n > 3)` declares, then tests what follows the `;`. A `?:` whose result is stored, `T x = c ?
a : b`, makes both branches `T`s, as a cast of each would: `string s = c ? "fixed" : f"made {n}"`.

```c
int stock = 3;
int *find(int id) { return id == 1 ? &stock : NULL; }
int main() {
    if (auto *p = find(1)) printf("found %d\n", *p); else puts("none");
    if (int *q = find(2)) printf("found %d\n", *q); else puts("none");
    if (int n = stock * 2; n > 4) printf("n = %d\n", n);
}
```

Output:

```text
found 3
none
n = 6
```

### Blocks with a value

`({ ... })` is a block that is also an expression: its value is the value of its last statement. It
comes from GCC and is handy in macros and for computing a value in steps:

```c
int main() {
    int sq = ({ int t = 11; t * t; });
    printf("%d\n", sq);
}
```

Output:

```text
121
```

### Functions inside functions

A function can be defined inside another one, next to where it is used. It is visible in the
enclosing block and can call itself, but it can't use the enclosing function's variables (it is not a
closure):

```c
int main() {
    int square(int x) { return x * x; }
    int fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }
    printf("%d %d\n", square(7), fact(5));
}
```

Output:

```text
49 120
```

### `defer`: cleanup next to the setup

`defer statement;` runs the statement when the enclosing block ends, however it ends: at the closing
brace, a `return`, a `break` or a `continue`. Several defers run in reverse order. The value of a
`return` is computed before the defers run.

```c
int lines(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    defer fclose(f), puts("closed");     // runs at every return below
    int n = 0;
    for (int c; (c = fgetc(f)) != EOF;) n += c == '\n';
    return n;
}
int main() {
    printf("%d lines\n", lines(__FILE__));
}
```

Output:

```text
closed
11 lines
```

The same works in `.c` files as `_Defer` (it is ISO's technical specification for C). It can't be
combined with `goto` in the same function.

### Recursion without a stack

`return f(...)` inside `f` itself is a *tail call*: nothing is left to do after it. C² turns it into
a loop, so tail recursion runs in constant stack at any depth. When it can't (a local's address was
taken, a variable-length array is in scope, the function is variadic or passes structs), it warns and
keeps the call; `[[musttail]]` makes that an error instead:

```c
long sum_to(long n, long acc) {
    if (n == 0) return acc;
    [[musttail]] return sum_to(n - 1, acc + n);
}
int main() {
    printf("%ld\n", sum_to(10000000, 0));   // ten million calls deep, as a loop
}
```

Output:

```text
50000005000000
```

### Overloading

Functions can share a name when their first parameters have different types. The first argument picks
one:

```c
void show(int x) { printf("int %d\n", x); }
void show(const char *s) { printf("text %s\n", s); }
int main() {
    show(42);
    show("hi");
}
```

Output:

```text
int 42
text hi
```

When the first parameters differ, only they count: it is overloading by *receiver* (in chapter 7, the
value a method is called on). The
match is exact (`T`, `T *` and `const T *` are one receiver), or after the integer promotions (a `short`
finds the `int` one). Each function gets a symbol of its own, `<receiver>_<name>`: here `int_show` and
`str_show`. That is the name the host program (`C2_get`) and function pointers use; a bare `show` with
no call is an error that lists them. A C library function keeps its own name next to overloads of it:
`abs(-3)` is C's, `abs(v)` your vector's.

Functions with the same first parameter can share a name too, when the rest of their parameters differ.
Then every argument takes part in the choice:

```c
void say(const char *text) { printf("%s\n", text); }
void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); puts(""); }
void say(int code, const char *text = "error") { printf("%s %d\n", text, code); }
void say(void) { puts("--"); }
int main() {
    say("100% done");          // the text as it is
    say("%d%% done", 50);      // printf's
    say(404);                  // error 404
    say(500, text: "fatal");   // named arguments count too
    say();
}
```

Output:

```text
100% done
50% done
error 404
fatal 500
--
```

Each argument is matched against each candidate: an exact type is best, then the integer promotions,
then a conversion (a number to another number, `0` or `void *` to a pointer, `"hi"` to a `string` through
its constructor); a pointer never fits an integer, nor the reverse. The function that fits every argument
at least as well as the others, and one better, wins; on a tie, the one without `...` and with fewer
defaults left out. If two still fit equally, the call is an error that names them: convert an argument
to pick one. Such a set is named by all its parameters (`say__str`, `say__str__va`, `say__int__str`,
`say__void`), the symbols C callers see; methods work the same way (`s.append("hp %d", hp)` picks
`string_append`'s printf form).

An overloaded name where a function pointer is wanted picks the one of that type: `void (*f)(vec2 *) =
load;` (or `&load`, or passed to a parameter of that type, or returned) takes `load(vec2 *)`. A pointer
type none of them has is an error that lists them. A cast to a function pointer type picks the same way:
`((void (*)(vec2 *))load)(&v)`. Where no type is wanted (`auto f = load;`) the name alone is ambiguous,
and an error too.

---

# Part II: functions and types

## 6. Arguments

### Defaults

A parameter can have a default value, used when a call leaves the argument out. The default is an
expression, evaluated at each such call, and it can use the parameters before it:

```c
int box(int w, int h = 10, int d = w * 2) { return w * h * d; }
int main() {
    printf("%d %d %d\n", box(2), box(2, 3), box(2, 3, 4));
}
```

Output:

```text
80 24 24
```

Once a parameter has a default, the ones after it need one too. A later declaration may repeat a
default but not change it.

### Named arguments

With defaults, you often want to set one parameter and leave the others alone. Name it: `name: value`
(Swift style) or `.name = value` (like a designated initializer), after any positional arguments.

```c
void spawn(const char *what, int x = 0, int y = 0, int count = 1) {
    printf("%d %s at %d,%d\n", count, what, x, y);
}
int main() {
    spawn("orc", y: 7);
    spawn("bat", count: 3, x: 5);
    spawn("slime", .y = 2);
}
```

Output:

```text
1 orc at 0,7
3 bat at 5,0
1 slime at 0,2
```

This makes parameter names part of a function's interface: renaming one breaks the calls that use
it, and C² warns when two declarations of a function disagree on names.

`[[complete]]` turns it around: every call must give every argument, by position or by name, and
one that leaves any to its default is an error. The defaults then only document typical values,
and a call that names everything reads like a settings block:

```c
[[complete]] void open_window(int width = 640, int height = 480, bool fullscreen = false) {
    printf("%dx%d%s\n", width, height, fullscreen ? " fullscreen" : "");
}
int main() {
    open_window(width: 1280, height: 720, fullscreen: false);
    // open_window(width: 1280);   error: 'open_window' is [[complete]]: every call gives every argument, 'height' too
}
```

Output:

```text
1280x720
```

### Defaults on function pointers

A function pointer type can carry defaults of its own, so the same function can be called two ways:

```c
int hit(int damage, int crit) { return damage * crit; }
int main() {
    int (*strike)(int damage, int crit = 3) = hit;
    printf("%d %d\n", strike(10), strike(10, 5));
}
```

Output:

```text
30 50
```

### One call per argument, with `...`

`f(a, b, c ... x, y)` makes three calls, `(f(a, x, y), f(b, x, y), f(c, x, y))`: each argument before
`...` gets a call of its own, with the ones after it. `free(p, q ...)` frees both. Since the arguments
pick an overload (chapter 5), each call can take another one. The value is the last call's. Method calls
(chapter 7) unroll too, on one receiver evaluated once: `a.push(1, 2, 3 ...)` pushes three values,
`s.append("x", "y" ...)` appends both.
The arguments after `...` are evaluated once, before the first call: `f(a, b ... next_id())` calls
`next_id()` a single time and passes its value to both calls (a temporary there, such as an f-string,
is destroyed after the last call).

```c
void show(int x, const char *sep) { printf("%d%s", x, sep); }
void show(const char *s, const char *sep) { printf("'%s'%s", s, sep); }
int main() {
    show(1, 2, "three" ... "; ");
    puts("");
    int n = 0;
    show(10, 20 ... ++n ? " (once)\n" : "");   // ++n runs once: n is 1
    printf("n = %d\n", n);
}
```

Output:

```text
1; 2; 'three'; 
10 (once)
20 (once)
n = 1
```

A comma may end any list, as in an initializer: `f(a, b,)`, and so may a parameter list. A parameter
without a name is fine (`void on_close(void *) { ... }`), and never warned about.

## 7. Methods

`x.f()` calls `T_f(x)`, where `T` is the type of `x`. It is only notation, with no hidden object
model, so it works on any value, literals included: on an `int` it calls `int_f`, on a `double`
`double_f`, on a `char *` `str_f`, on a `Vec` `Vec_f` (the names overloads use, chapter 5). After a
number's `.`, a name that can't continue the number is a method: `21.twice()` is `int_twice(21)`,
`2.5.half()` is `double_half(2.5)`. `21.f()` is the float literal `21.f` followed by `()`, an error;
write `(21).f()`.

```c
int int_twice(int x) { return 2 * x; }
size_t str_chars(const char *s) { return strlen(s); }
int main() {
    printf("%d %zu %d\n", 21.twice(), "hello".chars(), 3.twice().twice());
}
```

Output:

```text
42 5 12
```

With structs, methods become a way to organize code. Two conveniences come first.

### A struct's name is a type

In C, `struct Vec { ... };` is used as `struct Vec v;`, which is why so much C code adds
`typedef struct Vec Vec;`. In C² the name works directly, as in C++ (unless a variable, function or
enumerator has the same name). The same goes for unions and enums:

```c
struct Vec { float x, y; };
enum Dir { NORTH, EAST, SOUTH, WEST };
int main() {
    Vec v = {3, 4};
    Dir d = EAST;
    printf("%g %g %d\n", v.x, v.y, d);
}
```

Output:

```text
3 4 1
```

### `.` on pointers

C has two member operators: `v.x` for a struct, `p->x` for a pointer to one. C² accepts `.` for both,
so moving code between values and pointers doesn't mean changing every access (`->` still works):

```c
struct Vec { float x, y; };
void grow(Vec *p) { p.x *= 2; p.y *= 2; }
int main() {
    Vec v = {3, 4};
    grow(&v);
    printf("%g %g\n", v.x, v.y);
}
```

Output:

```text
6 8
```

### Methods on structs

`x.f(a, b)` calls `T_f(x, a, b)` when `x` has no member called `f`. If `T_f` takes a pointer and `x`
is not one, `&x` is passed, so the method can change `x`:

```c
struct Counter { int n; };
void Counter_add(Counter *c, int k) { c.n += k; }
int main() {
    Counter c = {0};
    c.add(5);
    c.add(2);
    printf("%d\n", c.n);
}
```

Output:

```text
7
```

`c.add(5)` is exactly `Counter_add(&c, 5)`.

### Methods that belong to a type

Many types want a `len()` or a `print()`: because the method's name carries its type, every type can
have its own without their names clashing. On a struct or union `T`, a pointer to one works too:

```c
struct Vec { float x, y; };
float Vec_len(Vec v) { return sqrtf(v.x * v.x + v.y * v.y); }
int main() {
    Vec v = {3, 4};
    printf("%g\n", v.len());   // Vec_len(v)
}
```

Output:

```text
5
```

A member wins over a function: if `x` has a member `len` (a function pointer), `x.len()` calls it,
and C² warns if a `T_len()` also exists.

Overloads (chapter 5) are methods too: with the two `show` functions, `"hi".show()` calls `str_show`.
A plain function is not: with only `int len(const char *s)`, `"hi".len()` is an error ("no member or
function 'len' (nor a T_len)"), so a method call always says which type's function runs. Methods
that every value has are `any_f` (chapter on reflection).

### Functions picked by the type they make

The same naming works the other way round. Where the type a value is for is known (a variable's
initializer, an assignment, a `return`, a function's argument, both branches of a `?:`), a call
`make(...)` with no `make` of its own calls `T_make(...)`, `T` being that type:

```c
struct vec3 { float x, y, z; };
struct quat { float x, y, z, w; };
vec3 vec3_make(const char *s) { vec3 v; sscanf(s, "{%f,%f,%f}", &v.x, &v.y, &v.z); return v; }
quat quat_make(const char *s) { quat q; sscanf(s, "{%f,%f,%f,%f}", &q.x, &q.y, &q.z, &q.w); return q; }
vec3 up(void) { return make("{0,1,0}"); }        // vec3_make: the function returns a vec3
int main() {
    vec3 v = make("{1,2,3}");                    // vec3_make
    quat q = make("{0,0,0,1}");                  // quat_make
    printf("%g %g %g\n", v.z, q.w, up().y);
}
```

Output:

```text
3 1 1
```

In C this takes a macro per type. `T_make` can be overloaded like any function (`vec3_make(x, y, z)` next
to `vec3_make(text)`). With nothing to say which type (`auto v = make(...)`, or a result left unused),
the call is an error that lists the `T_make` there are. A real `make` always wins.

## 8. Constructors

`T(...)` builds a `T` from its fields, in order or by name. Missing fields are zero:

```c
struct vec3 { float x, y, z; };
int main() {
    vec3 a = vec3(1, 2, 3), b = vec3(z: 9), c = vec3();
    printf("%g %g %g | %g %g %g | %g\n", a.x, a.y, a.z, b.x, b.y, b.z, c.x);
}
```

Output:

```text
1 2 3 | 0 0 9 | 0
```

It's the same as C's compound literal `(vec3){1, 2, 3}`, with the named-argument syntax of chapter 6.
`T(...)` works for structs and unions, nested (`rect(vec3(0, 0, 0), hi: vec3(1, 1, 1))`), and through a
typedef's name: after `typedef struct { float x, y, z; } Vec3;`, `Vec3(1, 2, 3)` works too. The
`name: value` form also works in `{ }` initializers: `Vec3 v = {z: 3};`.

When building a `T` needs more than filling fields, write a function named like the type that returns
one. It becomes `T`'s constructor, with defaults and named arguments:

```c
struct vec3 { float x, y, z; };
vec3 vec3(float x = 1, float y = 2, float z = 3) { return (vec3){x, y, z}; }
int main() {
    vec3 v = vec3(z: 30);
    printf("%g %g %g\n", v.x, v.y, v.z);
}
```

Output:

```text
1 2 30
```

`T(x)` where `x` is already a temporary `T` is just `x`, so a constructor can wrap something that
already made a `T`: `string(f"{n} hp")` (chapter 11).

A constructor function also converts: where a `T` is expected and the value isn't one, C² calls
`T(value)`, when the constructor's first parameter takes that value and the others have defaults. That
holds for initializers, arguments and `return`:

```c
struct meters { double v; };
meters meters(double v, double scale = 1) { return (meters){v * scale}; }
double twice(meters m) { return m.v * 2; }
int main() {
    meters m = 3.5;                          // meters(3.5)
    printf("%g %g\n", m.v, twice(10));       // twice(meters(10))
}
```

Output:

```text
3.5 20
```

A value is never converted between a number and a pointer this way, and a struct with no constructor
function isn't converted at all: `vec3 v = 1;` is still an error.

## 9. Owning values

Some values own something: a heap buffer, a file, a texture. In C, freeing them is entirely up to
you, and two classic bugs follow: forgetting to free (a leak) and freeing twice (a crash), usually
because two copies of the value point at the same memory. C² gives a type three tools to handle this,
and the rest of the language uses them: a destructor, a copy function, and the rule that values
clean themselves up, temporaries at the end of their statement and variables at the end of their block.

### Destructors and temporaries

`[[destructor]]` on a function `void T_free(T *)` makes it `T`'s destructor. From then on, a `T`
returned by a function and not kept anywhere is a **temporary**: C² destroys it at the end of the
statement. A `T` kept in a local variable is destroyed where the variable's block ends, unless it is
returned:

```c
struct buf { char *p; };
buf buf(const char *s) { return (buf){strdup(s)}; }
[[destructor]] void buf_free(buf *b) { printf("free %s\n", b.p); free(b.p); b.p = NULL; }
buf make(const char *s) { buf b = buf(s); return b; }   // b is handed out, not destroyed
int main() {
    printf("%s\n", buf("temporary").p);   // printed, then freed right after this line
    buf kept = buf("kept");               // stored in a variable: freed where main's block ends
    {
        buf inner = make("inner");
        printf("%s %s\n", kept.p, inner.p);
    }                                     // free inner
    buf early = buf("early");
    early.free();                         // buf_free(&early) now: a type method (chapter 7)
}                                         // free kept (early is empty: nothing to free)
```

Output:

```text
temporary
free temporary
kept inner
free inner
free early
free kept
```

The precise rules:

- A call returning a `T` by value makes a temporary. It is destroyed at the end of its statement: an
  expression statement, each declarator of a declaration, an `if` / `while` / `for` / `switch`
  condition, a `for` step. Several are destroyed newest first.
- A temporary is **moved**, not destroyed, when it is stored (`T x = f();`, `x = f();`, a member, an
  array element), returned, or is the value of a `({ })`. A `?:` whose two branches are temporaries is
  a temporary; mixing a temporary with a named `T` is an error, since C² couldn't tell which one to
  free.
- Assigning a temporary to a variable destroys the variable's old value first, so `s = s + "!"` doesn't
  leak.
- Passing a temporary to a function *lends* it: the function may use it but must not keep it, because
  it is freed when the statement ends.
- A local variable (not a `static` one) is destroyed where its block ends, on every way out of it:
  falling off the end, `break`, `continue`, `return`. Several are destroyed newest first, in one order
  with the block's `defer`s (a variable declared after a `defer` is destroyed before it runs). `return x` and a `({ ... x; })` ending in `x` hand `x` out instead.
- A destructor leaves the value empty for its scope's end: calling `x.free()` (or `T_free(&x)`) yourself
  is fine, and a value whose bytes are all zero (`T x = {0};`, one freed, one moved out) is not
  destroyed again. So a destructor doesn't need to handle an all-zero `T`, though making it safe is good
  practice.
- An `array(T)`, `map` or `set` local (chapter 12) is freed the same way. It is a pointer, so storing it
  in a member, a global or another such variable *moves* it there: the local is left empty (`h.bag = a;`
  then `a.count()` is 0), and assigning to one frees its old contents first. Starting one as another's
  alias (`array(int) a = h.bag;`) is an error, since both would free the same memory: write
  `h.bag.copy()` for a copy of its own, or `array(int) *a = &h.bag;` to look at it. A plain pointer
  into one (`int *p = a;`) only looks.
- `goto` out of a block and a `throw` past it don't destroy its variables: free them yourself first.
- A global, a `static` local and a member are never destroyed for you (a struct's members are freed by
  its own destructor, below).

### Copies

With destructors alone, `buf b = a;` copies `a` byte by byte: both now point at the same memory, and
freeing both frees it twice. `[[copy]]` on a function `T T_copy(const T *)` tells C² how to copy a `T`
properly, and then storing a *named* `T` calls it:

```c
struct buf { char *p; };
buf buf(const char *s) { return (buf){strdup(s)}; }
[[destructor]] void buf_free(buf *b) { free(b.p); b.p = NULL; }
[[copy]] buf buf_copy(const buf *b) { return buf(b.p); }
int main() {
    buf a = buf("hello");
    buf b = a;                      // a copy, with memory of its own
    b.p[0] = 'j';
    printf("%s %s\n", a.p, b.p);
}                                   // each frees its own
```

Output:

```text
hello jello
```

A type with a destructor and no copy can't be copied: `buf b = a;` would leave two variables
freeing the same memory, so it is an error. Pass a pointer to it, or give the type a `[[copy]]`.

A `T` is copied when a named one (a variable, a member, `*p`, an array element) is:

- used to initialize or assign another (`T b = a;`, `b = a;`; the old `b` is destroyed first, and
  `a = a;` is safe);
- stored in a member or a container (`array_push(v, a)` puts a copy in the array);
- returned when it isn't the function's own local (`return p.name;` hands out a copy, never the member
  itself).

And moved, not copied, when it is a temporary, a fresh `(T){...}` or `T(...)`, the value of a
`({ })` (which is how `array_pop` hands an element out), or the function's own local being returned.

**Why not `operator=`?** In C++, the same job takes two functions, a copy constructor for `T b = a;`
and an `operator=` for `b = a;`, and the second must free the old value and survive `a = a`. In C²,
the compiler does "destroy the old value, then move the copy in" itself, so one plain function covers
both. It also runs where no `=` is written (putting a value in a container, returning a member), and
doesn't run for every `=` (`b = f()` moves). A `[[copy]]` describes what copying a `T` *means*; the
compiler decides where that is needed.

### Structs that own things

Most owning types are built from other owning types: a `player` with a `string` name and an inventory
of items with names. Writing `player_free` and `player_copy` by hand for each of them is tedious and
easy to get wrong. C² writes them for you: a struct whose members have a destructor gets
`T_free`, which frees those members last to first, and, if all of them have a copy, `T_copy`, which
copies them (the other members are copied byte by byte). Nested structs and fixed-size arrays of them
are included:

```c
struct buf { char *p; };
buf buf(const char *s) { return (buf){strdup(s)}; }
[[destructor]] void buf_free(buf *b) { free(b.p); b.p = NULL; }
[[copy]] buf buf_copy(const buf *b) { return buf(b.p); }

struct hero { buf name; buf title; int hp; };    // gets hero_free and hero_copy
int main() {
    hero a = {buf("Ada"), buf("the Bold"), 100};
    hero b = a;                                   // hero_copy: copies both bufs
    b.name.p[0] = 'E';
    printf("%s %s | %s %s\n", a.name.p, a.title.p, b.name.p, b.title.p);
}                                                 // hero_free for each: frees both bufs
```

Output:

```text
Ada the Bold | Eda the Bold
```

A struct that defines its own `T_free` or `T_copy` keeps them. Unions are left alone (C² can't know
which member is in use), as is a struct declared before its members' destructors.

## 10. Operators

`[[operator+]]` on a function makes `+` call it when an operand is a struct or union:

```c
struct vec2 { float x, y; };
[[operator+]] vec2 vec2_add(vec2 a, vec2 b) { return vec2(a.x + b.x, a.y + b.y); }
[[operator*]] vec2 vec2_scale(vec2 a, float k) { return vec2(a.x * k, a.y * k); }
[[operator==]] bool vec2_eq(vec2 a, vec2 b) { return a.x == b.x && a.y == b.y; }
int main() {
    vec2 v = vec2(1, 2) + vec2(3, 4) * 2;
    printf("%g %g %d %d\n", v.x, v.y, v == vec2(7, 10), v != vec2(7, 10));
}
```

Output:

```text
7 10 1 0
```

The operators are `+ - * / % == < <= > >= [] += -= *= /= %=` and unary `-` (an `[[operator-]]` with
one parameter). Some come for free:

- `a != b` is `!(a == b)`.
- Comparisons that aren't declared come from `<`: `a > b` is `b < a`, `a <= b` is `!(b < a)`, `a >= b`
  is `!(a < b)`. One `[[operator<]]` is enough to sort.
- `a += b` without an `[[operator+=]]` is `a = a + b`.

How a function is picked: the struct operand must match its parameter exactly (`T`, `T *` or
`const T *`; a pointer parameter gets `&a`), and the other operand converts as in a call, except that
numbers and pointers never stand in for each other. When two functions fit equally well it's an
error. Parameters after the two operands may have defaults.

A number on the left finds the function written for the number on the right: `2 * v` calls
`vec2_scale(v, 2)`, and the same goes for `+` and `==`. Those operators are commutative for numbers
and vectors. When yours isn't, mark it `[[noncommutative]]`, and `2 * m` becomes an error that says
so (the other way round, `m * 2`, still works):

```c
struct vec2 { float x, y; };
[[operator*]] vec2 vec2_scale(vec2 v, float k) { return vec2(v.x * k, v.y * k); }
[[operator+]] vec2 vec2_offset(vec2 v, float k) { return vec2(v.x + k, v.y + k); }
int main() {
    vec2 v = 2 * vec2(1, 2) + 1;        // vec2_offset(vec2_scale(vec2(1, 2), 2), 1)
    vec2 w = 0.5f + v;
    printf("%g %g | %g %g\n", v.x, v.y, w.x, w.y);
}
```

Output:

```text
3 5 | 3.5 5.5
```

Only a number and a struct swap places this way. Two structs of different types (a matrix and a
vector) never do: `m * v` and `v * m` are different functions.

`[[operator[]]]` returning a pointer makes `v[i]` an lvalue, so `v[i] = x` works:

```c
struct grid { int cells[4]; };
[[operator[]]] int *grid_at(grid *g, int i) { return &g.cells[i & 3]; }
int main() {
    grid g = {};
    g[1] = 5;
    g[6] += 2;          // i & 3: cell 2
    printf("%d %d %d\n", g[1], g[2], g[0]);
}
```

Output:

```text
5 2 0
```

Operators never change what C operators do on other types, and the functions keep their names, so C
code and the host can call them.

---

# Part III: the runtime

The runtime, `runtime/`, is a set of modules written in C²: strings, containers, coroutines and
`try`/`throw`. `#import "runtime"` brings in all of them, or import one: `#import "runtime/string"`. They are
ordinary C² code built on the features of the previous chapters, so they are also examples of how to
write such code. The `c2` command finds `runtime/` next to its executable; a program that embeds C² passes
that folder with `C2_include_dir`.

## 11. Strings

`string` holds text of any length. Up to 23 bytes live inside the `string` itself; longer text moves to
the heap (the *small-string optimization*). A zeroed `string` is empty.

```c
#import "runtime"
int main() {
    string s = "hello";                             // string("hello"): the constructor converts
    s += ", world";
    printf("%s %zu %d %s\n", s.data(), s.len(), s == "hello, world", s.is_long() ? "heap" : "inline");
    s.append(", now long enough for the heap").append(" (%d)", 2026);   // methods chain
    printf("%s %zu %s\n", s.data(), s.len(), s.is_long() ? "heap" : "inline");
    s.free();
}
```

Output:

```text
hello, world 12 1 inline
hello, world, now long enough for the heap (2026) 49 heap
```

The methods: `assign`, `append` (`s.append("text")` adds the text as it is, `s.append("hp %d", hp)`
formats it as printf does: two overloads, picked by the arguments), `append_n` (a `char *` and how many bytes),
`data` (the text, always terminated), `len`, `cap` (bytes, terminator included), `is_long`, `clear`
(keeps the memory), `reserve`, `remove` (every occurrence, in place), `first` and `last` (or `front` and
`back`: a `char`, 0 when empty), `reverse` (in place), `copy`, `equal`, `debug` and
`free`. `string_n("hello", 4)` makes one from the first 4 bytes.

The constructor takes four forms: `string()` is empty, `string("text")` copies it (`string(NULL)` is
empty), `string(f"hp {hp}")` or `string(s)` copies another string, and `string("%s: %d", name, hp)` is
printf-style. A string passes as a `const char *` to a function's argument, `puts(f"hp {hp}")`, since
a temporary lives until the end of the statement; anywhere else (`const char *p = s;`), `s.data()`.

```c
int main() {
    int hp = 7;
    string a = string(), b = string("text"), c = string("%s has %d", "Ada", hp);
    puts(f"hp is {hp}");
    printf("[%s] [%s] [%s]\n", a.data(), b.data(), c.data());
    a.free(); b.free(); c.free();
}
```

Output:

```text
hp is 7
[] [text] [Ada has 7]
```

### Searching, splitting, joining

`match` (`*` any run, `?` one character but not a `.`) and `matchi` (ignoring case), `find` and
`findi` (a byte index, or -1; from an index, too), `rfind`, `pos`, `posi` and `rpos` (the same plus 1,
so 0 is "not there" and a find at the start is true: `if (long at = s.pos("x")) ... s[at - 1]`),
`count(c)`, `lines()`, and `split`:
the pieces between delimiters, a run of them counting as one. Its second argument keeps each run as
a piece too, cut to that many characters. `join` puts an array of strings back together:

```c
int main() {
    string when = "20/12/2026 13:30", odd = "20/:/12/2026 13:30", file = "Photo.PNG";
    array(string) parts = when.split(":/ "), all = odd.split(":/ ", 1);
    string back = parts.join("+");
    printf("%zu %zu %s\n", parts.count(), all.count(), back.data());
    printf("%d %d %ld %zu\n", file.match("*.png"), file.matchi("*.png"), when.find("2026"), when.count('/'));
    parts.free(); all.free(); back.free(); when.free(); odd.free(); file.free();
}
```

Output:

```text
5 9 20+12+2026+13+30
0 1 6 2
```

`parts.free()` frees the strings too: an array whose elements have a destructor destroys them when
they leave it (`free`, `clear`, `erase`, `resize`).

### Characters and glyphs

A `string` is bytes, UTF-8. `len()` and `s[i]` count bytes, and `for (u32 c : s)` walks its
characters (code points). What a reader takes for one character can be several of those: an `e` and a
combining accent, a thumbs-up and its skin tone, a flag (two letters), a family emoji (seven code points
joined). Those are *glyphs* (Unicode's extended grapheme clusters, from its own tables, version 15.1).
`for (string g : s.glyphs())` walks them, each as a string, and `s.glyphs()` elsewhere is an
`array(string)` of them. `s.reverse()` turns the text around in place, by characters, so it stays valid
UTF-8:

```c
int main() {
    string s = "e\u0301👍🏽🇪🇸!";
    printf("%zu bytes, ", s.len());
    int chars = 0;
    for (u32 c : s) chars++;
    int glyphs = 0;
    for (string g : s.glyphs()) glyphs++;
    printf("%d characters, %d glyphs\n", chars, glyphs);
    for (string g : s.glyphs()) printf("[%s]", g.data());
    string w = "añil";
    w.reverse();
    printf(" %s\n", w.data());
}
```

Output:

```text
20 bytes, 7 characters, 4 glyphs
[é][👍🏽][🇪🇸][!] liña
```

A glyph's `string` in the loop is the loop's: keep it with `g.copy()`.

### Operators

```c
#import "runtime"
int main() {
    string hi = "hello";
    string all = hi + " world" + "!";        // hi + " world" in between is a temporary: freed
    printf("%s | %c %c\n", all.data(), all[0], all[-1]);
    printf("%s\n", (all - "l").data());      // removes every "l"
    string a = "apple", b = "banana";
    printf("%d %d %d\n", a < b, b >= a, a < "apricot");
    all += '?';
    string quoted = "<" + all + ">";
    printf("%s\n", quoted.data());
    hi.free(); all.free(); a.free(); b.free(); quoted.free();
}
```

Output:

```text
hello world! | h !
heo word!
1 1 1
<hello world!?>
```

| Operator | Meaning |
|---|---|
| `a + b`, `a + "x"`, `"x" + a` | a new string |
| `a - b`, `a - "x"` | a new string without any occurrence |
| `a += x`, `a -= x` | in place; `+=` also takes a `char` |
| `==`, `!=` | with a string or a `char *` |
| `<`, `>`, `<=`, `>=` | byte by byte, a prefix first |
| `s[i]` | a `char` you can assign; `s[-1]` is the last; out of range aborts |

Strings follow chapter 9: `string_free` is the destructor and `string_copy` the copy, so `a + b`
results are temporaries, `string b = a;` gives `b` its own text, and a struct with string members gets
its own `free` and `copy`.

### f-strings

`f"..."` makes a string with `{expressions}` in it:

```c
#import "runtime"
int main() {
    string name = "Ada";
    int lives = 3; double hp = 87.5; char grade = 'A';
    string hud = f"{name}: {lives} lives, {hp:.1f} hp, {lives * 100} pts, grade {grade}, {{braces}}";
    printf("%s\n", hud.data());
    printf("%s\n", f"[{lives:4}] [{lives:-4}] [{hp:08.3f}] [{255:x}]".data());
    name.free(); hud.free();
}
```

Output:

```text
Ada: 3 lives, 87.5 hp, 300 pts, grade A, {braces}
[   3] [3   ] [0087.500] [ff]
```

`{expr}` picks the conversion from the type: a `string` or `char *` as text, a `char` as a character,
other integers as numbers, floats with `%g`, pointers with `%p`. `{expr:spec}` adds printf's flags,
width, precision and conversion. `{{` and `}}` are literal braces; a `?:` goes in parentheses, and a
string inside is written `\"`. An f-string is a call to `string_fmt` (printf formatting), so it's a
temporary: freed after its statement unless you keep it.

## 12. Arrays, maps and sets

### Arrays

`array(T)` is a plain `T *` with its count and capacity stored just before the elements. So `a[i]`
works, it can be passed to C functions taking a `T *`, and a null pointer is an empty array:

```c
#import "runtime"
int by_value(const void *a, const void *b) { return *(int *)a - *(int *)b; }
int main() {
    array(int) a;
    for (int i = 5; i >= 1; i--) a.push(i * i);
    a.sort(by_value);
    array_foreach(a, it) printf("%d ", *it);
    int top = a.pop();
    printf("| popped %d, %zu left, last %d\n", top, a.count(), a.last());
    a.free();
}
```

Output:

```text
1 4 9 16 25 | popped 25, 4 left, last 16
```

`array_push`, `array_pop`, `array_first` and `array_last` (or C++'s `array_front` and `array_back`;
all four can be assigned: `a.back() += 5`), `array_count`, `array_cap` (or
`array_capacity`), `array_reserve`, `array_resize`, `array_insert`, `array_erase`, `array_clear`,
`array_copy`, `array_find`, `array_has`, `array_sort`, `array_reverse` (in place: the elements move,
nothing is copied or destroyed), `array_foreach`, `array_data`, `array_begin`,
`array_end` and `array_free`. Pushing a named owning value stores a copy (chapter 9); `array_pop`
moves it out. `a[-1]` is the last element (a negative constant index counts from the end, as on a
`string`). `array_copy` copies each element too (a `string` through its `[[copy]]`), and
`array_find(a, v)` gives the index of the first element equal to `v`, or -1; elements compare as map
keys do (below).

They are macros (they work for any `T`, and may move the array when it grows), but they are methods
too, as functions are (chapter 7): `a.push(x)` is `array_push(a, x)`, `a.count()` is `array_count(a)`.
That works because `array(T)` is a type the compiler knows, not only a `T *`. The same holds for maps
and sets below: `ages.set("ana", 31)`, `seen.add(3)`. A name after `.` is never expanded as a macro of
its own, so `.set(` is the method even though `set(K)` is a macro.

### Maps and sets

`map(K, V)` is a hash map that is also a plain pointer, to a dense array of `{ key, value }` entries
(with the hash index stored before them), kept in insertion order. `m[k]` is `m.at(k)`: the value
for key `k`, added zeroed when missing. For a set, `s[k]` is `s.has(k)`, `s += k` adds `k` (once)
and `s -= k` removes it (if it is there):

```c
#import "runtime"
int main() {
    map(string, int) ages;
    ages.set("ana", 31);
    ages["bo"] += 7;                         // added zeroed when missing
    printf("%d %d %zu %d\n", ages["ana"], *ages.get("bo"), ages.count(), ages.has("cy"));
    for (auto *e : ages) printf("%s=%d ", e.key.data(), e.value);
    puts("");

    set(int) seen;
    for (int i : 0..10) seen += i % 3;
    seen -= 1;
    printf("%zu distinct, has 2: %d, has 1: %d\n", seen.count(), seen[2], seen[1]);
}                                            // both free themselves here
```

Output:

```text
31 7 2 0
ana=31 bo=7 
2 distinct, has 2: 1, has 1: 0
```

Two sets of one type combine with operators, each a new set: `A + B` (or `A | B`) has the keys of
both, `A & B` the keys in both, `A - B` those of `A` not in `B`, and `A ^ B` those in one only.
`A += B`, `A &= B`, `A -= B` and `A ^= B` change `A` instead. Maps combine the same way by their keys:
where both have a key, `+` takes the right one's value (as Python's `a | b`, so `defaults + mine`
lets `mine` win), and `&` and `-` keep the left one's. Each operation walks the smaller of the two, and
an operand that is itself a result (`(a + b) - c`) is reused instead of copied.

`char *` keys compare by text and the map keeps its own copy. A key type with `[[operator==]]` and
a `T_hash(T *)` compares and hashes through them, and the map owns its keys (copied in with the
type's `[[copy]]`, freed with its destructor): `string` is one, so `map(string, V)` compares keys by
their text, however long. A struct that owns memory (a `string` or an `array(T)` inside) and has
neither is compared and hashed field by field, each field by its own rules (a `string` by its text, a
float with `-0.0` equal to `0.0`), so two equal keys match wherever their text lives; `x.hash()` gives
the same hash. Other keys compare by their bytes. `map_set` returns 1 when the key is
new, `map_get` a pointer to the value (NULL if missing), `map_at` the value itself, added zeroed when
missing. `map_copy` gives a new map with copies of the keys and values. `set(K)` is a map with keys
only: `set_add`, `set_has`, `set_del`, `set_count`, `set_copy`, `set_foreach`, `set_free`. (In .c2,
`m[i]` is always by key; a loop walks the entries.)

### Hashing

`x.hash()` works on every value: numbers, enums and pointers through a mixer, a `char *` by its text,
a struct field by field (without its `[[skip]]` ones), arrays element by element, maps and sets
whatever their order. A type's own `T_hash(T *)` replaces it (`string` has one). Equal values hash
equal, `0.0` and `-0.0` included. `hash32`, `hash64` and their inverses `unhash32`, `unhash64` are
the mixers alone (a counter becomes a well-spread id, and back), and `memhash(p, n)` and `strhash(s)`
(or `strhash(s, n)`: its first `n` bytes at most) hash bytes and text:

```c
struct Pos { int x, y; };
struct Hero { string name; Pos at; [[skip]] int cache; };
int main() {
    Hero a = {"Ada", {1, 2}, 10}, b = {"Ada", {1, 2}, 20};
    printf("%d %d\n", a.hash() == b.hash(), "Ada".hash() == strhash("Ada"));   // 1 1
    u64 id = hash64(7);
    printf("%llu\n", (unsigned long long)unhash64(id));                       // 7
    a.free(); b.free();
}
```

Output:

```text
1 1
7
```

`intern(text)` keeps one copy of each distinct text and gives the same pointer for equal texts, so
names compare with `==` and hash as pointers (`intern(p, len)` for part of a text, `s.intern()` for a
`string`, `intern_free()` to drop them all).

### One loop for everything

`for (T x : things)` walks whatever `things` is. A range `a..b` counts:
it starts at the first end and never reaches the second, as C's loops do: `0..n` is 0 to n-1
(`for (i = 0; i < n; i++)`) and `n..0` is n down to 1 (`for (i = n; i > 0; i--)`). A third part is the
step, and its sign is the direction (`0..n..2`, `n..0..-2`). `..=` includes the second end: `0..=10`
is 0 to 10 and `10..=0` is 10 down to 0, even where one further wouldn't fit the counter's type
(`0..=255` in a `u8`). An array's indices backwards are
`reversed(0..n)` (n-1 down to 0). Counting down never goes past the second end, so an unsigned counter
stops at it. When both ends are variables and there's no step, the compiler asks for one: the
direction is never guessed while the program runs. Text walks as bytes with a `char`, or as UTF-8
characters with a `u32`. An array, an `array(T)`, a map or a set walks its items: `T x` copies each
one (a copy that owns nothing), `T *x` points at it, so the loop can change it:

```c
#import "runtime"
int main() {
    for (int i : 0..4) printf("%d ", i);
    for (int i : 10..0..-3) printf("%d ", i);       // 10 7 4 1
    puts("");
    string word = string("añil");
    for (u32 c : word) printf("U+%04X ", c);
    puts("");
    array(int) scores;
    for (int i : 1..4) scores.push(i * 10);
    for (int *s : scores) *s += 1;
    int total = 0;
    for (int s : scores) total += s;
    map(const char *, int) ages;
    ages.set("ana", 31);
    ages.set("bo", 7);
    for (auto *e : ages) printf("%s %d, ", e.key, e.value);
    for (int age : ages.values()) total += age;
    printf("total %d\n", total);
    for (int s : reversed(scores)) printf("%d ", s);   // 41 31 21 11
    for (int i : reversed(0..10..4)) printf("%d ", i); // 8 4 0
    puts("");
}
```

Output:

```text
0 1 2 3 10 7 4 1 
U+0061 U+00F1 U+0069 U+006C 
ana 31, bo 7, total 101
31 21 11 8 4 0 
```

A map gives its entries (`e.key`, `e.value`), and `keys()` or `values()` one side; a set its keys.
`reversed(x)`, or `x.reversed()`, walks any of these back to front: a range from its last value
(`reversed(0..10..4)` is 8 4 0), an array or `array(T)` from its end, a map or a set from its newest
entry, text by its bytes (`char`) or its UTF-8 characters (`u32`). It is part of the loop, not a
function: nothing is copied. (`a.reverse()`, by contrast, turns an `array(T)` or a `string` around in
place.) Text also walks by *glyph*, what a reader takes for one character, with `for (string g :
s.glyphs())`: chapter 11.
`break`, `continue` and `defer` work as in any loop. Two more kinds come later: `reflect(T)` walks a
type's fields (chapter 15), and a type of your own walks with a method `bool T_next(T *it, X *out)`,
called until it returns false.

## 13. Coroutines

A coroutine is a function with a stack of its own that can pause in the middle and continue later.
`co_yield()` pauses; the next `co_resume()` continues right after it. Game logic that spans frames (a
cutscene, an enemy's patrol, a dialog) then reads as straight code instead of a state machine:

```c
#import "runtime"
void walk(void *arg) {
    for (int step = 1; step <= 3; step++) { printf("step %d\n", step); co_yield(); }
}
int main() {
    co *c = co_create(walk);
    for (int frame = 1; c.resume(); frame++) printf("frame %d drawn\n", frame);
    c.free();
}
```

Output:

```text
step 1
frame 1 drawn
step 2
frame 2 drawn
step 3
frame 3 drawn
```

`co_resume` returns true while the coroutine can go on. `co_status`, `co_done` and `co_running` tell
where things stand. Each coroutine gets a 1 MB stack, but the system only backs the pages it touches,
so a shallow one costs a few KB; `co_create`'s third argument sets another size. A program that embeds
C² can't hot-reload while a coroutine is paused, since its stack returns into the old code. Coroutines
run on [minicoro](https://github.com/edubart/minicoro): `c2 -C` output needs `3rd/minicoro.h` on its
include path.

## 14. Errors: try and throw

C reports errors through return values, which every caller must check and pass up. That is fine for
one level and painful for five. `try` and `throw` (in `#import "runtime/try"`, part of `runtime`) skip the
levels in between: `try(fn, arg)` runs `fn(arg)` and returns 0, unless something below it calls
`throw(code)`. Then every call in between returns at once, and `try` returns the code.

```c
#import "runtime"
void check(int hp) { if (hp <= 0) throw(1); }
void turn(void *hp) {
    defer puts("end of turn");               // runs on a throw too
    check(*(int *)hp);
    puts("still alive");
}
int main() {
    int hp = 10;
    printf("try: %d\n", try(turn, &hp));
    hp = 0;
    printf("try: %d\n", try(turn, &hp));
}
```

Output:

```text
still alive
end of turn
try: 0
end of turn
try: 1
```

On the way out, every function runs its `defer`s and destroys its temporaries, exactly as a `return`
would, so a throw doesn't leak. How it works: `throw` sets a flag, and the compiler follows each call
that might lead to a `throw()` with a check of that flag (one load and one branch); a set flag returns
from the function. It works out which calls those are from the whole program: a call to a function
that never reaches a `throw()` gets no check, so the demo above has three checks for nearly two
hundred calls. Calls through function pointers and into C get one only when a function that throws
has been used as a value somewhere (passing it to `try()` doesn't count). Programs that never throw
pay nothing.

Some limits:

- C code between the `try` and the `throw` (a `qsort` comparator, say) isn't checked: it carries on
  until it returns to C² code, which then leaves.
- A throw inside a coroutine (chapter 13) ends the coroutine and continues from its `co_resume()`.
- `throw(0)` aborts, since 0 is what `try` returns when nothing was thrown; so does a throw outside of
  any `try`.
- `try` runs a function of no argument, `try(fn)`, one, `try(fn, arg)`, or two, `try(fn, a, b)`.

---

# Part IV: programs

## 15. Reflection

A program sometimes needs to look at its own types: to print a whole struct, save it to a file, or
show it in an editor. In C that means writing, by hand, a list of every field next to every struct,
and keeping it in sync. In C², `reflect(T)` (or `reflect(expr)`, like `sizeof`) gives a description the
compiler builds: a `const c2type *` with the type's name, kind and size, and for a struct its fields
with their exact offsets. It is part of the runtime (`#import "runtime"`).

```c
#import "runtime"
enum Class { WARRIOR, MAGE };
struct Vec { float x, y; };
struct Hero { string name; int hp; Vec pos; Class cls; array(int) items; };
int main() {
    const c2type *t = reflect(Hero);
    printf("%s: %d bytes, %d fields\n", t.name, t.size, t.count);
    for (const c2field *m : reflect(Hero))         // (each_member(Hero, m) too)
        printf("  %-5s %-10s at +%d\n", m.name, m.type.name, m.offset);
    printf("%s\n", enum_name(reflect(Class), MAGE));
}
```

Output:

```text
Hero: 48 bytes, 5 fields
  name  string     at +0
  hp    int        at +24
  pos   Vec        at +28
  cls   Class      at +36
  items array(int) at +40
MAGE
```

Every type is described: numbers, pointers, arrays, structs, unions and enums (with their names and
values), and the runtime's `string`, `array(T)`, `map(K, V)` and `set(K)` as kinds of their own. A
table also points to the type's `[[destructor]]` and `[[copy]]`, so code that walks values can make
and free owned ones. Tables are only built for the types a program reflects, and for what those lead
to.

An enum's names go both ways as the enum's own functions: `Class.name(MAGE)` is `"MAGE"`,
`Class.value("MAGE")` is `MAGE` (a `Class`; when no enumerator has the name, `-1` as one, or the
second argument, `otherwise`: `Class.value(text, WARRIOR)`), and `Class.count()` the number of enumerators. They are
`enum_name`, `enum_value` and `enum_count` given `reflect(Class)`; a `Class_value()` of your own wins.
A value has its name too: `cls.name()`.

An enumerator's name can be text that isn't an identifier: `FullAuto [[name("Full Auto")]]` is called
`"Full Auto"` everywhere a name is used (`name()`, `text()`, `T.value("Full Auto")`, f-strings, saved
files), as a field's `[[name]]` is in saved files:

```c
enum EWeaponMode : uint8 { SemiAuto [[name("Semi-Auto")]], Burst [[name("3-Round Burst")]], FullAuto };
int main() {
    EWeaponMode m = Burst;
    printf("%s, %s\n", m.name(), FullAuto.name());   // 3-Round Burst, FullAuto
}
```

Output:

```text
3-Round Burst, FullAuto
```

On top of the tables, every value has a few methods: `x.print()` prints it (`x.print(stderr)` too),
`x.text()` gives the same as a `string`, and an f-string prints a whole struct, or an enum by name.
They work on any value because of one rule: a parameter of type `any` (a value's type and address)
takes any value, and `x.f()` on a value that has no `f` of its own calls `any_f(x)`. So the functions
named `any_*` in the runtime are methods of everything:

```c
#import "runtime"
enum Class { WARRIOR, MAGE };
struct Vec { float x, y; };
struct Hero { string name; int hp; Vec pos; Class cls; array(int) items; };
int main() {
    Hero h = {"Ada", 75, {3, 4}, MAGE};
    array_push(h.items, 7);
    h.print();
    printf("%s\n", f"{h.pos}, a {h.cls} ({h.cls:d})".data());
    h.free();
}
```

Output:

```text
Hero { name = "Ada", hp = 75, pos = Vec { x = 3, y = 4 }, cls = MAGE, items = [7] }
Vec { x = 3, y = 4 }, a MAGE (1)
```

`print` writes text as `"..."` (a `string`, a `char *`, a `char` array), follows no pointer but a
`char *`, and shows a map as `{key: value, ...}`.

`[[skip]]` leaves things out. On a field, the field stays in the table, marked `C2_SKIP`, and
`each_member`, `print` and saving leave it out: a cache, a pointer back to a parent. On a struct,
union, enum or typedef, reflection knows nothing about the type at all, and `reflect` of it is an
error:

```c
#import "runtime"
struct Enemy { int hp; [[skip]] void *ai_cache; };
int main() {
    Enemy e = {30, &e};
    e.print();
}
```

Output:

```text
Enemy { hp = 30 }
```

A host program gets the same tables from a script (a function returning `reflect(T)`): `c2.h` declares
`c2type`, `c2field` and `c2enum`.

### Saving and loading

The tables are enough to write any value out and read it back. Saving and loading live in their own
module, `#import "runtime/serial"`, which isn't part of `#import "runtime"` (it is big, and would
triple the time every script takes to compile). `x.json5()` makes the text and `x.save(path)`
writes a file, in JSON5: JSON that people can edit, with keys unquoted, trailing commas, comments,
`NaN` and `Infinity`:

```c
#import "runtime"
#import "runtime/serial"
enum Class { WARRIOR, MAGE };
struct Item { string name; int count; };
struct Hero {
    string name;
    [[name("health")]] int hp;
    Class cls;
    array(Item) bag;
    map(const char *, int) skills;
    [[skip]] int frame_cache;
    Hero *ally;
};
int main() {
    Hero h = {"Ada", 75, MAGE};
    h.bag.push(Item("potion", 3));
    h.skills.set("fire", 3);
    printf("%s", h.json5().data());
    if (!h.save("hero.json5")) perror("hero.json5");
    remove("hero.json5");
    h.free();
}
```

Output:

```text
{
  name: "Ada",
  health: 75,
  cls: "MAGE",
  bag: [
    {
      name: "potion",
      count: 3,
    },
  ],
  skills: {
    fire: 3,
  },
}
```

A struct is an object, an array or `array(T)` a list, an enum its name, text a string; a map with
text or enum keys is an object, any other map a list of `[key, value]` pairs, and a set a list.
`[[name("health")]]` saves a field under another name (so the C name can change without breaking
old saves), and `[[skip]]` leaves one out. Pointers aren't followed, so they are left out (a `char *`
is saved as its text), as are unions, whose member in use isn't known. Floats are written with the
fewest digits that read back as the same value.

`save_json5` writes `path.tmp` first and only then puts it in place of `path`, so a crash or a full
disk never leaves half a save behind; it returns `false` (with `errno` set) when it couldn't.

`x.load(path)` reads a file back into `x`, and `x.parse(text)` a text. Fields are found
by name (or by their `[[name]]` name). A field the file doesn't have keeps the value it had, so set
the defaults first; a key `x` doesn't have is ignored, so older and newer saves both load. Owned
values are rebuilt: a `string` through its constructor, an `array(T)` item by item, and the old ones
are freed. What doesn't fit is reported, with its path, and the rest still loads:

```c
#import "runtime"
#import "runtime/serial"
enum Class { WARRIOR, MAGE };
struct Hero { string name; int hp; Class cls; array(int) items; unsigned level : 4; };
int main() {
    Hero h = {};
    h.hp = 100;                                   // a default: the text below has no hp
    string errors = {};
    bool ok = h.parse("{name: 'Ada', cls: 'ROGUE', items: [1, 2, 'x'], level: 20, lives: 3}", &errors);
    printf("ok %d: %s%s", ok, h.json5().data(), errors.data());
    h.free(); errors.free();
}
```

Output:

```text
ok 0: {
  name: "Ada",
  hp: 100,
  cls: "WARRIOR",
  items: [1, 2, 0],
  level: 0,
}
Hero.cls: a Class expected (WARRIOR, ...), not 'ROGUE'
Hero.items[2]: an integer expected, not text
Hero.level: 20 doesn't fit 4 bits
```

XML works the same way: `x.xml()` is the text, and `x.save(path)` and `x.load(path)` use XML for a path
ending in `.xml`; `x.parse(text)` reads XML when the text starts with `<`. A struct is an element with a
child element per field (an attribute of that name is read too), a list's items are `<item>`
elements, and a map's items carry their key as `key="..."`.

### Documents

To read a file without a struct to load it into (a config, a level description from a tool),
`#import "runtime/doc"` parses JSON5 or XML into a tree of nodes, read by path: `doc.parse(text)` (XML
when it starts with `<`) and `doc.open(path)` (XML for a `.xml` path). `T.f(...)` calls a function that
belongs to the type, `T_f(...)`: `doc_parse`, `doc_open`. Paths walk keys with `/`, `.` or `[key]`, and
items with `[2]`; in XML, `@name` is an attribute and an element's text is the element itself (or
`$`). Each getter (`integer`, `number` for reals, `text`, `boolean`) takes the value to give when the path
is missing:

```c
#import "runtime/doc"
int main() {
    doc cfg = doc.parse("window: { width: 1280, title: 'C²' }, levels: [{name: 'cave'}, {name: 'tower'}]");
    printf("%lld x %lld, %s\n", cfg.integer("/window/width"), cfg.integer("/window/height", 720), cfg.text("window.title"));
    for (int i = 0; i < cfg.count("levels"); i++) printf("level %d: %s\n", i, cfg.text(f"levels[{i}].name".data()));
    doc ui = doc.parse("<ui><button id='ok' w='80'>OK</button><button id='no'>Cancel</button></ui>");
    printf("%d buttons, the first '%s' (%s, %lld wide)\n", ui.count("/button"), ui.text("/button"),
           ui.text("/button/@id"), ui.integer("/button/@w"));
    doc bad = doc.parse("{hp: 75, name 'Ada'}");
    printf("%s\n", bad.error);
    cfg.free(); ui.free();
}
```

Output:

```text
1280 x 720, C²
level 0: cave
level 1: tower
2 buttons, the first 'OK' (ok, 80 wide)
line 1: ':' expected after 'name'
```

A document that doesn't parse has its `error` set ("line 1: ':' expected after 'name'") and no nodes.
`count` is the number of items of a list or object, or, for XML's repeated elements, how many there
are; `button[1]` is then the second one. The parsers are rewritten from those in Kit (r-lyeh's
kit.data: JSON5 by Dominik Madarasz and r-lyeh, XML by Tor Andersson, public domain).

### By name, and what a field accepts

A console or an editor reaches values by name. `global("hero.pos.x")` finds the program's global
`hero` and walks to the part: an `any`, with its `type` and its address `p` (`type` is `NULL` when
there is no such thing). Paths are the documents' (`hero/bag[2]`, `scores[Ada]` for a map's key), and
pointers to structs are followed. `x.find("pos.x")` starts from any value, and
`globals()` lists the globals (those of the script's own files, but not a module's private ones,
nor `[[skip]]` ones). `r.text()` gives the value as text, and `r.set(text)`, from
`runtime/serial`, sets it from text, the way loading does.

Two attributes say what a field accepts. `[[clamp(min, max)]]` on a number (or a list of numbers: each
item): loading or `ref_set` keeps the nearest end and reports it. `[[clamp(N)]]` on text: at most `N`
characters (UTF-8 characters, not bytes: a cut never splits one), the rest cut and reported.
`[[comment("...")]]` is written into saves, as `//` in JSON5 and `<!-- -->` in XML:

```c
#import "runtime"
#import "runtime/serial"
struct Hero { [[clamp(8)]] string name; [[clamp(0, 100), comment("0 is dead")]] int hp; };
Hero hero;
int main() {
    hero.name = string("Ada");
    string errors = {};
    global("hero.hp").set("250", &errors);
    global("hero.name").set("Bartholomew", &errors);
    printf("%s%s", errors.data(), hero.json5().data());
    any r = global("hero.hp");
    printf("hero.hp (%s): %s\n", r.type.name, r.text().data());
    hero.name.free(); errors.free();
}
```

Output:

```text
hp: 250 is above the maximum, 100
name: text longer than 8 characters, cut
{
  name: "Bartholo",
  // 0 is dead
  hp: 100,
}
hero.hp (int): 100
```

The host has the same: `C2_reflected(c2, "hero.hp")` (`c2.h`), for a script that imports the
runtime.

### Calling by name, and expressions

A console wants to run functions too. `eval("heal(hero, 20)")`, from `runtime/serial`, calls the
program's function `heal` with the global `hero` and the number 20. Arguments are written as in C²:
by position or by name (`heal(hero, bonus: 0)`), and the missing optional ones take their defaults. An
argument naming a global, or a part of one (`hero.pos`), passes it, or its address to a pointer
parameter; anything else is read as a value, the way loading reads one (`20`, `'Ada'`, `MAGE`,
`{x: 6, y: 8}`). `hero.hit(30)` is a method call: `Hero_hit(&hero, 30)`. The result is appended to a
string, as `print` writes it:

```c
#import "runtime"
#import "runtime/serial"
struct Vec { float x, y; };
struct Hero { int hp; Vec pos; };
Hero hero = {50, {3, 4}};
int heal(Hero *h, int amount = 10, int bonus = amount / 2) { h.hp += amount + bonus; return h.hp; }
int Hero_hit(Hero *h, int damage) { h.hp -= damage; return h.hp; }
float len(Vec v) { return sqrtf(v.x * v.x + v.y * v.y); }
int main() {
    const char *lines[] = {"heal(hero)", "heal(hero, bonus: 0)", "hero.hit(30)", "len(hero.pos)", "heal(hero, 'x')"};
    for (int i = 0; i < countof(lines); i++) {
        string result = {}, errors = {};
        if (eval(lines[i], &result, &errors)) printf("%s = %s\n", lines[i], result.data());
        else printf("%s", errors.data());
        result.free(); errors.free();
    }
}
```

Output:

```text
heal(hero) = 65
heal(hero, bonus: 0) = 75
hero.hit(30) = 45
len(hero.pos) = 5
heal: amount: an integer expected, not text
```

A call is one kind of expression `eval` reads. It takes any expression over the globals and functions,
as typed in a console: numbers, `'text'`, `true` / `false` / `null`, a global or a part of one
(`hero.bag[1]`), calls, `+ - * / %` (`+` joins text), comparisons (an enum against an enumerator's name,
`hero.cls == MAGE`; structs field by field with `==` and `!=`), `! && ||` and parentheses. At the top,
`global = value` sets it, and gives the new value:

```c
#import "runtime"
#import "runtime/serial"
enum Class { WARRIOR, MAGE };
struct Hero { int hp; Class cls; };
Hero hero = {50, MAGE};
int max_hp(Hero *h) { return 120; }
int main() {
    const char *lines[] = {"max_hp(hero) - hero.hp", "hero.hp > 40 && hero.cls == MAGE", "hero.hp = hero.hp * 2", "'hp ' + hero.hp"};
    for (int i = 0; i < countof(lines); i++) {
        string result = {}, errors = {};
        if (eval(lines[i], &result, &errors)) printf("%s = %s\n", lines[i], result.data());
        else printf("%s", errors.data());
    }
}
```

Output:

```text
max_hp(hero) - hero.hp = 70
hero.hp > 40 && hero.cls == MAGE = true
hero.hp = hero.hp * 2 = 100
'hp ' + hero.hp = "hp 100"
```

Nothing is compiled: `eval` reads the same tables as reflection, so it works the same in every build,
`c2 -C` included.

`functions()` lists what can be called: the program's own functions (not a module's), with
their parameters' names, types and whether each is optional.

### Loops over fields, at compile time

Reflection works while the program runs. Some code is better written once for every field and
compiled as if typed out: comparing two values, copying some fields, printing a struct with each
field's own `printf`. `foreach_field(T, X)` expands the macro `X(name)` once per field of `T`, in
order (as reflection sees them: `[[skip]]` fields left out):

```c
#import "runtime"
struct Vec { float x, y, z; };
#define DIFF(f) if (a.f != b.f) printf("%s: %g -> %g\n", #f, a.f, b.f);
#define COUNT(f) n++;
int main() {
    Vec a = {1, 2, 3}, b = {1, 5, 3};
    foreach_field(Vec, DIFF)
    int n = 0;
    foreach_field(Vec, COUNT)
    printf("%d fields\n", n);
}
```

Output:

```text
y: 2 -> 5
3 fields
```

Each expansion is ordinary code, type-checked where it stands: a field that `DIFF` can't compare is
an error at compile time, naming it.

## 16. Debugging

**Call stacks.** `c2 -g` compiles the program so that it keeps track of its own call stack: a crash
then prints where every function was, not just that it crashed. An out-of-range string index, for
instance:

```c
#import "runtime"
void show(string *s, int i) { printf("%c\n", (*s)[i]); }
void scene(string *s) { show(s, 1); show(s, 5); }
int main() { string s = string("ab"); scene(&s); }
```

```text
$ c2 -g crash.c2
string: index 5 out of range [0, 2)
script crashed (SIGABRT, abort()); call stack, innermost first:
  string_at(str = 0x7fffbf468420, i = 5) at runtime/string.c2:166
      n = 2
  show(s = 0x7fffbf468420, i = 5) at crash.c2:2
  scene(s = 0x7fffbf468420) at crash.c2:3
  main() at crash.c2:4
      s = {...}
```

Each frame shows its parameters, and below them the local variables in scope, with their values when
the program crashed: numbers, `true`/`false`, characters, pointers (`NULL` when null). Structs and
arrays show as `{...}` and `[...]`, and a pointer's target is never read (the report must not crash
in turn). A variable whose initializer is the line that crashed shows whatever was in its memory.

(The `b` that `show(s, 1)` printed is lost: the crash came before standard output was flushed.)
A crash inside a coroutine shows the coroutine's frames, then `(a coroutine, resumed from:)` and the
frames that resumed it. The same report comes from a bad pointer (`SIGSEGV`) or a division by zero
(`SIGFPE`, where the processor traps it: x86 does, ARM doesn't).

How it works, and what it costs: each function keeps a small frame (its name, its file, its current
line, where its variables are) linked into a chain, each statement stores its line there, and the
crash handler walks the chain. For the values to be there, `-g` keeps every variable in memory instead
of in a register, and compiles with at most `-O1` so that no store is dropped: about twice as slow for
a program made of tiny calls (`fib`), much less for typical code. Without `-g` nothing is kept and
nothing is paid.

From a program that embeds C²:

- `C2_set_debug(c2, 1)` makes the next compiles keep the call stack.
- `C2_backtrace()` returns it as text, innermost first (`  update() at game.c2:42`, one line per frame),
  say from a host function that a script called and that found something wrong.
- `C2_crash_handler(1)` prints it to stderr when the program crashes (a bad memory access, a division
  by zero, an illegal instruction, a stack overflow on Windows, `abort()`), then lets the crash happen as
  before, so a debugger or the system's crash reporter still sees it. On Windows it uses a vectored
  exception handler, since a crash in JIT-compiled code never reaches the C runtime's `SIGSEGV`; that
  handler runs before any `__try`, so under `-g` a host or a DLL that catches its own access violations
  on purpose would trigger a report too.

To check that it works on a machine, crash on purpose: the `c2-debug` suite of `make test` does exactly
that (`tests/c2-debug/`: an `abort()`, a null pointer, a crash in a coroutine, the variables shown),
and compares the call stack printed with the one expected. `make test` also runs every other test with `-g` (the `debug`
mode), so programs must behave the same with it.

**A real debugger.** `c2 -C program.c2 > program.c` translates the program to C, with `#line`
directives that point back at the `.c2` file. Compile that with debug information and the debugger
shows the original `.c2` lines: breakpoints, stepping, the call stack and the locals all refer to the
`.c2` source. The C runtime that the translation needs comes from `c2 -Crt`, or from C² itself
when the program also embeds it (built with `C2_NO_MAIN`, as a game is): link with that instead.

On Linux or macOS, with gdb (or lldb):

```text
$ c2 -C game.c2 > game.c
$ c2 -Crt > c2_rt.c
$ cc -g -O0 -I 3rd -o game game.c c2_rt.c -lm
$ gdb ./game
(gdb) break game.c2:12
(gdb) run
```

On Windows, with Visual Studio:

```text
> c2 -C game.c2 > game.c
> c2 -Crt > c2_rt.c
> cl /Zi /Od /I 3rd game.c c2_rt.c
> devenv /debugexe game.exe
```

Then open `game.c2` in Visual Studio, put a breakpoint on a line, and press F5: it stops in the `.c2`
source, and F10 / F11 step through it with the locals in view. Code that C² generated itself (no `.c2`
line behind it) shows as `(c2 -C output)`. `-I 3rd` is only needed for coroutines (minicoro).

### Hooks

When a program defines `__on_enter(func, file, line)` or `__on_leave(...)`, every other function
calls them on entry and before each return. That's a profiler, a tracer or a call stack in a few
lines. A program without them pays nothing.

```c
void __on_enter(const char *func, const char *file, int line) { printf("-> %s\n", func); }
int twice(int x) { return 2 * x; }
int main() {
    printf("%d\n", twice(21));
}
```

Output:

```text
-> main
-> twice
42
```

### The call stack, as text

`stacktrace(n)` (runtime/debug) gives the `n` innermost calls of the `-g` call stack, one
`func() at file:line` a line, innermost first; `stacktrace(-n)` outermost first; `stacktrace(n, skip)`
leaves out the innermost `skip`. Without `-g` there is no stack to read, and it gives "".

### Asserts and breakpoints

runtime/debug also has, the same on every platform: `debugging()`, true when a debugger is attached
(Visual Studio, gdb, lldb); `breakpoint()`, which stops in it (and does nothing without one);
`assert(cond)`, `assert(cond, "why")` and `assert(cond, "hp %d at %s", hp, who)` (a printf message,
its arguments evaluated only when the assert fails); and `asserting()`, whether asserts check.
`assert` is a macro, as C's: it shows the condition's text, and with `-DNDEBUG` nothing is evaluated at
all (that is how `asserting()` finds out: an `assert(enabled |= 1)` that runs or not). A failed one
reports to stderr where it was called, with the call stack (`-g`), stops in the debugger if one is
attached, and aborts. The location comes from `__FILE__LINE__`, `"file:line"` where it is written.

Both are hooks: `__on_breakpoint()` and `__on_assert(message, location)` are `[[weak]]` defaults,
so a program can log, count or carry on instead, and still run the default as
`__on_assert.weak(message, location)`:

```c
int fails;
void __on_assert(const char *message, const char *location) {   // replaces the default
    fails++;
    printf("check failed: %s\n", message);                        // "hp >= 0 (hp went negative)"
}
int main() {
    int hp = -3;
    assert(hp >= 0, "hp went negative");
    assert(hp > -2, "hp %d, far too low", hp);
    printf("%d failed\n", fails);
    breakpoint();                       // stops here under a debugger
}
```

Output:

```text
check failed: hp >= 0 (hp went negative)
check failed: hp > -2 (hp -3, far too low)
2 failed
```

### Unit tests

`#import "runtime/unittest"` gives a program `suite()`, `test()` and `test_eq()`. Write the tests in
`main()`s, one per group if you like (a program can have several, chapter 3). Each check prints `.`
or `F`, each suite's line ends with its count, and the program ends with the total:

```c
#import "runtime/unittest"
int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
int main() {
    suite("clamp");
    test(clamp(5, 0, 10) == 5);
    test(clamp(7, 0, 10) < 8, "got %d", clamp(7, 0, 10));   // a message: shown if it fails
    test_eq(clamp(-3, 0, 10), 0);                          // got, expected
}
int main() {
    suite("text");
    string s = "hello";
    test_eq(s.find("lo"), 3);
    test_eq(s, "hello");                                    // a string and a char *: the same text
}
```

Output:

```text
clamp ... 3/3
text .. 2/2

5/5 passed
```

A failure is listed under its suite, with where it is, and for `test_eq` both values, whatever their
type: numbers compare as numbers (`3` and `3.0` are equal, `0.1 + 0.2` and `0.3` aren't), values of
one type field by field, anything else by its text. A failed `assert()` in the code being tested counts
as a failed test too, and the code carries on. With `-g`, a failure inside a function the test called
lists the calls that led there. When any failed, the exit code is the first failure's line, for `make`
and CI (at most 255 on Linux and macOS, where an exit code is a byte):

```text
clamp ..FF 2/4
  example.c2:7: clamp(99, 0, 10): is 10, expected 99
  example.c2:8: clamp(7, 0, 10) > 8 (got 7)

2/4 passed
```

`test()` returns whether it passed, so a test can stop where going on makes no sense: `if
(!test(f)) return;`. `test_passed` and `test_failed` have the counts so far.

## 17. C libraries

A C² program can call any C library. There are two ways to reach one from a script.

**By hand,** with `dlopen` and `dlsym` (`<dlfcn.h>`, which C² provides on Windows too, on top of
`LoadLibrary`). You declare function pointers and fill them yourself. This needs no headers and lets
you decide when, and whether, to load the library: see `tour/demo_55_dlsym_sdl3.c2`.

**Through a header,** as LuaJIT's `ffi.cdef` and `ffi.load` do: `#include` the declarations, then
name the library with `#pragma comment(lib, "name")` (MSVC's spelling). Calls are plain C calls,
resolved from the library when the program is linked:

```c
#include "sdl3.h"                     // the declarations: bool SDL_Init(uint32_t flags); ...
#pragma comment(lib, "SDL3")          // SDL3.dll, libSDL3.dylib or libSDL3.so
int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_Window *w = SDL_CreateWindow("Hello", 640, 360, 0);
    ...
}
```

`#import "SDL3"` names the library once for every platform, without `#if`s: when there is no module
`SDL3.c2`, it is the library, `SDL3.dll`, `libSDL3.so` (or `libSDL3.so.0`), `libSDL3.dylib` (or
`libSDL3.0.dylib`). `#import "SDL3;SDL3-beta;libs/SDL3"` tries each name in order, and the first that
loads wins. A library imported this way whose name has SDL in it also takes over the C functions it
has: `memset` calls `SDL_memset`, `sin` `SDL_sin`, so the program computes the same on every platform
(C's `rand` and `srand` stay C's, as SDL's differ, and so do `malloc`, `calloc`, `realloc`, `free` and
`strdup`, so all memory comes from one allocator).

A name without a dot gets the platform's prefix and extension; a name with one (`"libSDL3.so.0"`) is
that exact file. Either is looked for by the system first, then in the current folder. A program that
embeds C² can do the same for every script with `C2_load(c2, "sdl3.h", "SDL3")`, and the `c2` command
with `-load sdl3.h,SDL3`. A plain `.c` file can do it too, with `#pragma comment(lib, "SDL3")`:
`tour/demo_56_ffi_sdl3.c` opens a window from C that way, with a small header of its own, and
`tour/demo_57_ffi_sdl3.c2` with `#import "SDL3"` and SDL's own header.

The header can be the library's own: `#include <SDL3/SDL.h>` reads SDL's headers from where they are
installed (or from `-I`, chapter 3), and `tour/demo_57_ffi_sdl3.c2` opens the same window with them.

## 18. Attributes

The chapters met attributes one at a time, where each was useful. This one puts them all together.

An attribute is C23's `[[name]]`, or `[[name(arguments)]]`, written before what it applies to: a
declaration (a function, a variable, a struct, a field), or a statement (a loop). Several share one
list, `[[export, nodiscard]]`, or stand side by side, `[[export]] [[nodiscard]]`. C compilers ignore
the ones they don't know, so C code with C² attributes still compiles elsewhere; C² does the same with
other compilers' attributes (`[[gnu::cold]]`), but in a `.c2` file it warns about a name it doesn't
know, since that is usually a typo that would otherwise silently do nothing.

| Attribute | Goes on | What it does | See |
|---|---|---|---|
| `[[export]]` | a function, global, struct, union, enum or typedef | makes a module's name visible to the files that `#import` it (a macro: `#export NAME`) | [3](#3-headers-and-modules) |
| `[[unclear]]`, `[[indeterminate]]` | a local variable | leaves it uncleared (locals start at zero) | [4](#4-types-and-data) |
| `[[nodiscard]]` | a function | warns when a call's result is thrown away | [4](#4-types-and-data) |
| `[[deprecated("why")]]` | a function | warns at each call, with the reason | [4](#4-types-and-data) |
| `[[pure]]`, `[[reproducible]]`, `[[unsequenced]]`, `[[const]]` | a function | says a call only computes its result; a call whose result is thrown away is warned about | below |
| `[[unroll]]`, `[[unroll(N)]]` | a `for`, `while` or `do` | compiles the body several times in a row | [4](#4-types-and-data) |
| `[[musttail]]`, `[[tail]]` | a `return f(...)` in `f` | an error, instead of a warning, when the tail call can't become a loop | [5](#5-blocks-and-functions) |
| `[[complete]]` | a function | every call gives every argument: leaving one to its default is an error | [5](#5-blocks-and-functions) |
| `[[weak]]` | a function | a default: a definition of the same function without it replaces it, and `name.weak()` calls the default | below |
| `[[math(precise)]]`, `[[math(libc)]]`, `[[math(fast)]]` | a function | which `sin`, `pow`... its calls reach: C²'s own (the same bits everywhere), the C library's, or faster ones | below |
| `[[destructor]]` | a `void T_free(T *)` | frees a `T`: temporaries, owned fields, `x.free()` | [9](#9-owning-values) |
| `[[copy]]` | a `T T_copy(const T *)` | copies a `T`, so that two never share what the destructor frees | [9](#9-owning-values) |
| `[[operator+]]` (and `- * / % == < <= > >= [] += -= *= /= %=`) | a function | makes the operator call it for structs | [10](#10-operators) |
| `[[noncommutative]]` | an operator function | `2 * m` no longer means `m * 2` | [10](#10-operators) |
| `[[skip]]` | a struct, an enum, a typedef, a field, a global | leaves it out of reflection: no table, not saved, not listed | [15](#15-reflection) |
| `[[name("hp")]]` | a field | the name saves and paths use for it | [15](#15-reflection) |
| `[[clamp(min, max)]]` | a number field (or a list of numbers) | loading keeps a value between `min` and `max`, and reports it | [15](#15-reflection) |
| `[[clamp(N)]]` | a text field (`string`, `char [N]`) | loading keeps at most `N` characters, and reports it | [15](#15-reflection) |
| `[[comment("...")]]` | a field | written into saves as a comment | [15](#15-reflection) |
| `[[persist]]` | a global | keeps its value when the host reloads the program | below |
| `[[maybe_unused]]`, `[[fallthrough]]`, `[[noreturn]]` | as in C23 | accepted; C² has no warnings for them to silence | |

Attributes may also follow what they apply to: `int f(void) [[nodiscard]] { ... }`, `int score = 0
[[persist]];`, `int hp [[clamp(0, 100)]];`.

### Defaults that a program replaces

A `[[weak]]` function is a default. Defining the same function again, without `[[weak]]`, replaces it
everywhere. The default stays reachable as `name.weak()`: `on_save.weak(file)` runs it, so the
replacement can add to it rather than rewrite it, and the replacement's own name still means itself
(it can recurse). With nothing replacing it, `name.weak()` is the default itself; on a function that
is neither a `[[weak]]` default nor a replacement of one, `.weak()` is an error:

```c
[[weak]] void on_save(const char *file) { printf("saved %s\n", file); }
void on_save(const char *file) { printf("backing up first\n"); on_save.weak(file); }
int main() {
    on_save("game.json5");
}
```

Output:

```text
backing up first
saved game.json5
```

### Pure functions

`[[pure]]` says a function does nothing but compute its result from its arguments and what it reads:
no output, no writes to globals or through pointers. It is C23's `[[reproducible]]` under a shorter
name, and GCC's `__attribute__((pure))`. The stricter C23 `[[unsequenced]]` (GCC's `const`, and
`[[const]]` in C²) also promises not to read anything but the arguments. C² takes them all as a
promise about calls: since such a call does nothing else, throwing its result away is a mistake, and it
says so.

```c
[[pure]] int sq(int x) { return x * x; }
int main() {
    sq(3);                       // warning: nothing happens
    printf("%d\n", sq(4));
}
```

Output:

```text
example.c2:3: warning: the result of 'sq' is discarded ([[pure]]: the call does nothing else)
16
```

C² checks the promise where it can see it: a `[[pure]]` function that writes a global, or calls a
function that isn't pure (C's math and string functions are), gets a warning. Writing its own locals,
and reading anything, is fine. It doesn't optimize on the promise yet.

### Which math functions

The C library's `sin`, `exp` or `pow` may give a different last bit on another system, which is enough
for two copies of a simulation (a lockstep game, a replay) to drift apart. `c2 -det` (deterministic,
`C2_set_deterministic` for a host) gives every program C²'s own math functions instead, from
`runtime/libm.c2`: plain C using only `+ - * /` and `sqrt`, so the same bits everywhere, and within a
fraction of a unit in the last place. They are `[[weak]]`, so a program's own `sin` still replaces
them. `-det` also makes an integer division by zero crash on every machine (ARM's divide gives 0) and
a float converted to an integer the same when it doesn't fit.

One function can choose for itself, with or without `-det`: `[[math(precise)]]` makes its calls reach
C²'s functions, `[[math(libc)]]` the C library's, and `[[math(fast)]]` faster ones where there are (there
are none yet: it warns, and uses the C library's).

### Kept across reloads

A program that embeds C² can compile a script again while it runs (hot reload, in the
[README](README.md)). The new program starts from its own initializers, except for the globals marked
`[[persist]]`, which take the values the old program left:

```c
[[persist]] int score;                // the same name and type: kept as it is
[[persist]] Hero hero;                // Hero gained a field: moved field by field (#import "runtime")
```

When the type changed, a struct moves field by field, matched by name: numbers convert, an enum keeps
its value's name, arrays keep their items, strings move; what can't move starts again from its
initializer, with a warning that names it.

# Appendix: C and C² side by side

| You write in C | In C² (`.c2`) |
|---|---|
| `#include <stdio.h>` ... | nothing, for stdio, string, stdlib, math, stdint, stddef |
| `int f(void)` | `int f()` |
| `typedef struct Vec Vec;` | nothing: `Vec` is a type |
| `p->x` | `p.x` (or `p->x`) |
| `int n = 0;` | `int n;` (zeroed) |
| `sizeof a / sizeof a[0]` | `countof(a)` |
| `cleanup:` labels and `goto` | `defer` |
| `(Vec){1, 2}` | `Vec(1, 2)`, `Vec(y: 2)` |
| `vec_add(a, b)` | `a + b`, with `[[operator+]]` |
| `vec_len(&v)` | `v.len()`, with `Vec_len` |
| `print_int(1); print_str("x");` | `print(1); print("x");` |
| `void f(int a, int b) ... f(1, 0)` | `void f(int a, int b = 0) ... f(1)` |
| headers with `static` helpers and `#undef`s | modules: `#import`, `[[export]]` |
| `free(x)` on every path, by hand | `[[destructor]]`, `[[copy]]`, temporaries |
| `if (err) return err;` at each level | `try` / `throw` |
| `char buf[64]; snprintf(...)` | `string`, `f"..."` |

Things C² keeps from C, unchanged: the types and their sizes (`long` is 64-bit everywhere, Windows
included), memory and pointers, `malloc` and `free` (the host's own, so memory passes freely between a
program and the host that embeds it), the C library, and the platform's calling convention, so C² and C
code call each other directly.
