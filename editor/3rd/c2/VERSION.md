# C² in Replay

C², r-lyeh's JIT C compiler (https://github.com/r-lyeh/c2), vendored as is: 1.0.0, commit 5e883ee3b57e
(Dec/2026). Its own docs: docs/README.md (the compiler), docs/EMBEDDING.md (a host's API),
docs/LANGUAGE.md (the language), docs/CHANGELOG.md. MIR (3rd/, MIT) is its code generator; 3rd/ also has
minicoro and stb_sprintf (c2.c's printf).

How Replay builds it: three small files of its own, so nothing here is edited:
- editor/c2_mir.c and editor/c2_gen.c: MIR's mir.c and mir-gen.c, unoptimized whatever the build's flags (a
  pragma: they take ~1 s each that way, 6-7 s optimized; the code they generate is the same).
- editor/c2_lua.c: c2.c itself, and the `c2` Lua module (kernels and buffers; docs/C2.md).

To update: copy c2.c, c2.h, LICENSE.μ, 3rd/, runtime/ and docs/ from the repository over these, and this file's commit.
c2_lua.c's own kernel arena names its things karena_* / KArena*: c2.c has an Arena of its own (C2_set_arena) since 1.0.0.
