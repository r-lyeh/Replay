# Makefile - builds replay (the editor and player) on Linux, macOS and Windows
# with MinGW / MSYS2 / Cygwin's mingw gcc. (Windows with Visual Studio: make.bat.)
#
#   make                    a build (-O2)
#   make debug              -O0 -g
#   make release            -O3, NDEBUG
#   make test               runs every test suite (runtime/tests/run.lua, on a copy;
#                           LUA=luajit picks the interpreter)
#   make tidy               removes what a build made, and the temporaries in
#                           every folder (.workspace.lua, .output.txt, .trash/, saves/*.sav)
#   make SDL_DIR=/opt/sdl3  SDL3 and SDL3_ttf from a folder of your own (its include/ and lib/)
#
# Needs SDL3 (3.2 or newer) and SDL3_ttf (3.2 or newer; the headers used are
# editor/3rd/SDL3's and editor/3rd/SDL3_ttf's): Linux, your distro's libsdl3-dev
# and libsdl3-ttf-dev, or builds of your own; macOS, `brew install sdl3 sdl3_ttf`;
# Windows, editor/3rd/SDL3/x64/SDL3.dll and editor/3rd/SDL3_ttf/x64/SDL3_ttf.dll
# (linked directly, copied beside replay.exe).
# Lua (minilua) and lite are in editor/3rd/, built in.

SRC     = replay.c editor/editor.c editor/c2_lua.c
C2OBJ   = c2_mir.o c2_gen.o                # (MIR, C²'s code generator, editor/3rd/c2: its own flags, below)
CC     ?= cc
OPT    ?= -O2
CFLAGS += -Ieditor/3rd -I. -w
LIBS    = -lm

ifeq ($(OS),Windows_NT)                 # MinGW, MSYS2, Cygwin (x86_64-w64-mingw32-gcc)
  EXE    = replay.exe
  SDL    = editor/3rd/SDL3/x64/SDL3.dll editor/3rd/SDL3_ttf/x64/SDL3_ttf.dll
  LIBS  += -lws2_32
  LDFLAGS += -Wl,--stack,8388608        # (8 MB, as C²'s own build: its compiler recurses deep; Windows gives 1 MB)
  ifeq ($(CC),cc)
    CC   = gcc
  endif
else
  EXE    = replay
  UNAME := $(shell uname -s)
  ifneq ($(SDL_DIR),)
    SDL  = -L$(SDL_DIR)/lib -lSDL3_ttf -lSDL3 -Wl,-rpath,$(SDL_DIR)/lib
  else
    SDL  = $(shell pkg-config --libs sdl3-ttf sdl3 2>/dev/null || echo -lSDL3_ttf -lSDL3)
  endif
  ifeq ($(UNAME),Linux)
    LIBS += -ldl -lpthread
  endif
endif

# MIR, as C²'s Makefile builds it: NDEBUG (one of its checks fails on valid code), a signed char (ARM's is
# unsigned: Linux on arm64, macOS), and with gcc -fno-tree-sra (gcc miscompiles mir.c without it; clang takes neither)
IS_CLANG := $(findstring clang,$(shell $(CC) --version 2>/dev/null))
MIRFLAGS  = -DNDEBUG -fsigned-char $(if $(IS_CLANG),,-fno-tree-sra -Wno-abi)

all: $(EXE)

c2_%.o: editor/c2_%.c $(wildcard editor/3rd/c2/3rd/*.c editor/3rd/c2/3rd/*.h)
	$(CC) $(OPT) $(CFLAGS) $(MIRFLAGS) -c $< -o $@

$(EXE): $(SRC) $(C2OBJ) $(wildcard editor/*.h) $(wildcard editor/3rd/*.h) $(wildcard editor/3rd/lite/*.h) $(wildcard editor/3rd/c2/*.c editor/3rd/c2/*.h)
	$(CC) $(OPT) $(CFLAGS) -fsigned-char $(SRC) $(C2OBJ) -o $@ $(SDL) $(LIBS) $(LDFLAGS)
ifeq ($(OS),Windows_NT)
	cp -f editor/3rd/SDL3/x64/SDL3.dll editor/3rd/SDL3_ttf/x64/SDL3_ttf.dll .
endif

LUA    ?= lua
test: $(EXE)
	$(LUA) runtime/tests/run.lua --exe $(EXE)

debug:
	$(MAKE) OPT="-O0 -g" -B
release:
	$(MAKE) OPT="-O3 -DNDEBUG" -B
tidy:                                   # (and every folder's temporaries: lite's workspaces, logs, the trash, savegames)
	rm -f replay replay.exe play play.exe *.o *.obj *.pdb *.ilk SDL3.dll SDL3_ttf.dll
	find . \( -name '.workspace.lua' -o -name '.lite_workspace.lua' -o -name '.output.txt' -o -name '.log.txt' -o -path '*/saves/*.sav' \) -type f -exec rm -f {} +
	find . -name '.trash' -type d -prune -exec rm -rf {} +

.PHONY: all debug release tidy test
