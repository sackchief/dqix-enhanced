# Build the recompiled game (both CPUs) + runtime (Linux / MSYS2 MinGW on Windows).
#   GEN  = generated ARM9 C (recomp/build.py --hle hle.txt)
#   GEN7 = generated ARM7 C (recomp/arm7.py --hle hle7.txt)
#   FRONTEND = sdl (window, input, sound) or none (headless: frame dumps, scripted input)
#   SDL_CFLAGS / SDL_LIBS default to sdl2-config when FRONTEND=sdl
GEN ?= ../build/recomp
GEN7 ?= ../build/recomp7
CC ?= gcc
CFLAGS ?= -O1 -g -w
OBJ ?= obj
FRONTEND ?= none
OUT ?= dqix

# Every CPU must compute exactly what x86 does (sessions mix PCs): plain
# char is signed there but unsigned on ARM64, and ARM64 GCC would otherwise
# fuse a*b+c into one instruction that rounds differently.
PORTABLE ?= -fsigned-char -ffp-contract=off
# macOS hides the (deprecated, still working) ucontext calls the game threads use
ifeq ($(shell uname -s),Darwin)
PORTABLE += -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE
endif

RT = $(wildcard runtime/*.c)
RT := $(filter-out runtime/stub_runtime.c runtime/frontend_%.c runtime/gl_render.c runtime/menu_win32.c runtime/menu_items.c runtime/menu_ingame.c runtime/chat.c runtime/controls.c runtime/discord.c runtime/modstore.c runtime/exe_main.c,$(RT)) runtime/frontend_$(FRONTEND).c

ifeq ($(FRONTEND),sdl)
SDL_CFLAGS ?= $(shell sdl2-config --cflags)
SDL_LIBS ?= $(shell sdl2-config --libs)
RT += runtime/gl_render.c runtime/menu_win32.c runtime/menu_items.c runtime/menu_ingame.c runtime/chat.c runtime/controls.c runtime/discord.c runtime/modstore.c
endif
# macOS: the menu bar in the Mac's own bar (Objective-C)
ifeq ($(FRONTEND)$(shell uname -s),sdlDarwin)
MACOBJ = $(OBJ)/rt/menu_macos.o
SDL_LIBS += -framework Cocoa
endif
MACOBJ ?=

# libslirp (user-mode network stack for the wireless emulation, BSD licence)
SLIRP_SRC = $(wildcard third_party/libslirp/src/*.c) third_party/libslirp/glib/glib.c
SLIRPOBJ = $(patsubst third_party/libslirp/%.c,$(OBJ)/slirp/%.o,$(SLIRP_SRC))
SLIRP_INC = -Ithird_party/libslirp/src -Ithird_party/libslirp/glib
ifeq ($(OS),Windows_NT)
NET_LIBS = -lws2_32 -liphlpapi -lgdi32 -lwinhttp -lcomdlg32 -lshell32 -lole32
endif
ifeq ($(shell uname -s),Darwin)
NET_LIBS = -lresolv     # libslirp asks macOS's resolver for the DNS servers
endif
NET_LIBS ?=
# Linux: before glibc 2.34 threads, dlopen and shm_open/timer_create are in
# libraries of their own (the AppImage's toolchain targets glibc 2.17)
ifeq ($(OS),Windows_NT)
SYS_LIBS =
else ifeq ($(shell uname -s),Linux)
SYS_LIBS = -lpthread -ldl -lrt
endif
SYS_LIBS ?=
# The relay's https (friends far away, joining with a code) needs TLS: WinHTTP on Windows,
# OpenSSL elsewhere. TLS=0 builds without it; the relay is then only reachable over http.
ifneq ($(OS),Windows_NT)
TLS ?= $(shell pkg-config --exists openssl 2>/dev/null && echo 1)
ifeq ($(TLS),1)
NET_LIBS += $(shell pkg-config --libs openssl)
TLS_DEFS = -DDQIX_TLS $(shell pkg-config --cflags openssl)
endif
endif

GENOBJ = $(patsubst $(GEN)/%.c,$(OBJ)/gen/%.o,$(wildcard $(GEN)/*.c))
GEN7OBJ = $(patsubst $(GEN7)/%.c,$(OBJ)/gen7/%.o,$(wildcard $(GEN7)/*.c))
RTOBJ = $(patsubst runtime/%.c,$(OBJ)/rt/%.o,$(RT))

# RES: optional extra objects for the program only, e.g. the Windows icon
# resource the build makes from the ROM (tools/rom_icon.py)
RES ?=
$(OUT): $(GENOBJ) $(GEN7OBJ) $(RTOBJ) $(MACOBJ) $(SLIRPOBJ) $(OBJ)/rt/exe_main.o $(RES)
	$(CC) -o $@ $^ $(SDL_LIBS) -lm $(NET_LIBS) $(SYS_LIBS) $(LDFLAGS)

# The game as a library (CORE=dqixcore.dll / dqixcore.so): in a session the
# other players' DSes run from copies of it on one thread (hosting.c). Same
# objects, without the window; on Linux everything needs PIC=-fPIC.
CORE_RTOBJ = $(patsubst runtime/%.c,$(OBJ)/rt/%.o,$(filter-out runtime/frontend_%.c runtime/gl_render.c runtime/menu_win32.c runtime/menu_items.c runtime/menu_ingame.c runtime/chat.c runtime/controls.c runtime/discord.c runtime/modstore.c,$(RT)) runtime/frontend_none.c)
ifeq ($(OS),Windows_NT)
CORE_LDFLAGS ?= -static-libgcc
else ifeq ($(shell uname -s),Darwin)
# macOS binds a library's own symbols to itself already (two-level namespace)
CORE_LDFLAGS ?= -lpthread
else
CORE_LDFLAGS ?= -Wl,-Bsymbolic -lpthread
endif
core: $(CORE)
$(CORE): $(GENOBJ) $(GEN7OBJ) $(CORE_RTOBJ) $(SLIRPOBJ)
	$(CC) -shared -o $@ $^ -lm $(NET_LIBS) $(SYS_LIBS) $(CORE_LDFLAGS)

$(OBJ)/slirp/%.o: third_party/libslirp/%.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -w $(PIC) $(PORTABLE) -DLIBSLIRP_STATIC_BUILD -DBUILDING_LIBSLIRP -DG_LOG_DOMAIN=\"Slirp\" $(SLIRP_INC) -c $< -o $@

$(OBJ)/rt/net.o: runtime/net.c runtime/nds.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall $(PIC) $(PORTABLE) -DLIBSLIRP_STATIC_BUILD $(DEFS) $(SLIRP_INC) -Iruntime -c $< -o $@

$(OBJ)/gen/%.o: $(GEN)/%.c runtime/cpu.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(PIC) $(PORTABLE) $(DEFS) -Iruntime -I$(GEN) -c $< -o $@

$(OBJ)/gen7/%.o: $(GEN7)/%.c runtime/cpu.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(PIC) $(PORTABLE) $(DEFS) -Iruntime -I$(GEN7) -c $< -o $@

$(OBJ)/rt/gl_render.o: runtime/gl_render.c runtime/gl_render.h runtime/gpu3d.h runtime/nds.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/controls.o: runtime/controls.c runtime/controls.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/modstore.o: runtime/modstore.c runtime/modstore.h runtime/download.h runtime/unzip.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/discord.o: runtime/discord.c runtime/discord.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/menu_win32.o: runtime/menu_win32.c runtime/menu.h runtime/controls.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/menu_macos.o: runtime/menu_macos.m runtime/menu.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter -fobjc-arc $(PIC) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/menu_items.o: runtime/menu_items.c runtime/menu.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/menu_ingame.o: runtime/menu_ingame.c runtime/menu_ingame.h runtime/menu.h runtime/text.h runtime/controls.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/chat.o: runtime/chat.c runtime/chat.h runtime/session.h runtime/text.h runtime/menu_ingame.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

$(OBJ)/rt/frontend_sdl.o: runtime/frontend_sdl.c runtime/nds.h runtime/frontend.h runtime/gl_render.h runtime/menu.h runtime/menu_ingame.h runtime/version.h runtime/session.h runtime/air.h runtime/text.h runtime/controls.h runtime/discord.h runtime/music.h runtime/chat.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wno-unused-parameter $(PIC) $(PORTABLE) $(DETERMINISM) $(SDL_CFLAGS) $(DEFS) -Iruntime -c $< -o $@

# Sessions need every PC to compute exactly the same: no stack garbage in uninitialised variables.
DETERMINISM ?= -ftrivial-auto-var-init=zero
$(OBJ)/rt/relay.o: runtime/relay.h runtime/relay_url.h runtime/relay_tls.h
$(OBJ)/rt/relay_tls.o: runtime/relay_tls.h
$(OBJ)/rt/relay_tls.o: override DEFS += $(TLS_DEFS)
$(OBJ)/rt/music.o: runtime/stb_vorbis.h runtime/dr_flac.h runtime/music.h
$(OBJ)/rt/%.o: runtime/%.c runtime/nds.h runtime/cpu.h runtime/coro.h runtime/frontend.h runtime/version.h runtime/air.h runtime/session.h
	@mkdir -p $(dir $@)
	$(CC) -O2 -g -Wall -Wextra -Wno-unused-parameter $(PIC) $(PORTABLE) $(DETERMINISM) $(DEFS) -Iruntime -I$(GEN) -c $< -o $@

clean:
	rm -rf $(OBJ) $(OUT) $(CORE)

.PHONY: core clean
