#  Yolish v2.49 — Makefile
#  Targets: all  test  test-asan  debug  windows  icons  release  clean

CC       ?= gcc
MINGW_CC  = x86_64-w64-mingw32-gcc
WINDRES   = x86_64-w64-mingw32-windres
RSVG      = rsvg-convert
CONVERT   = convert

CFLAGS    = -std=c11 -Wall -O2 -Iinclude
SAN       = -fsanitize=address,undefined -fno-omit-frame-pointer -g

SRCS      = src/core/lexer.c src/core/parser.c src/core/formatter.c src/core/checker.c \
            src/interp/eval.c src/interp/eval_builtins.c src/interp/builtins_json.c \
            src/interp/builtins_tensor.c src/interp/builtins_math_str.c \
            src/interp/builtins_sys.c src/interp/builtins_net.c \
            src/interp/builtins_collections.c \
            src/interp/eval_http.c src/interp/eval_chan.c \
            src/interp/net_runtime.c \
            src/codegen/compiler.c src/codegen/c_emit.c \
            src/codegen/elf_out.c src/codegen/pe_out.c src/codegen/macho_out.c \
            src/vm/bytecode.c src/vm/bcompiler.c src/vm/vm.c \
            src/cli/main.c
HEADERS   = include/yolish.h include/megh.h include/eval_internal.h include/net_runtime.h \
            include/bytecode.h include/bcompiler.h include/vm.h
# NOTE: compiler_net.c is NOT listed above on purpose (v2.34) -- it's
# #include-d directly into compiler.c, not compiled as its own
# translation unit. Adding it here would define every symbol in it
# twice and fail to link.

ICONS_DIR = icons

#  Detect host OS 
ifeq ($(OS),Windows_NT)
    EXE    = ys.exe
    LIBS   = -lws2_32
    CFLAGS += -D_WIN32
else
    UNAME := $(shell uname -s)
    EXE    = ys
    LIBS   = -lm -pthread
endif

#  all: build for host OS 
all: $(EXE)

$(EXE): $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LIBS)
	@echo "Built: ./$(EXE)"

#  test: run the regression suite (tests/run.sh); test-asan runs it on the sanitizer build
test: $(EXE)
	@YS=./$(EXE) sh tests/run.sh

test-asan: debug
	@YS=./ys_debug sh tests/run.sh

#  tls: build with real TLS support (y.net.tls_*), via OpenSSL.
#   Linux/macOS only for now — requires libssl-dev (Debian/Ubuntu:
#   `apt install libssl-dev`, macOS: `brew install openssl`, then you
#   may need to pass -I/-L flags pointing at brew's openssl if it's
#   not on the default search path). This is a separate target, not
#   folded into `all`, specifically so the default build (including
#   Windows CI) keeps working without needing OpenSSL set up.
#   macOS + Homebrew note: if the linker can't find -lssl/-lcrypto,
#   Homebrew's openssl isn't symlinked onto the default search path
#   (common on Apple Silicon). Find it with `brew --prefix openssl`
#   and add e.g.:
#     make tls CFLAGS="$(CFLAGS) -I$(brew --prefix openssl)/include" \
#              LDFLAGS="-L$(brew --prefix openssl)/lib"
tls: $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) -DYS_WITH_TLS $(LDFLAGS) -o $(EXE) $(SRCS) $(LIBS) -lssl -lcrypto
	@echo "Built: ./$(EXE) (with TLS support — y.net.tls_* is live)"

#  debug: address + UB sanitizers 
debug: $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) $(SAN) -o ys_debug $(SRCS) $(LIBS)
	@echo "Debug build: ./ys_debug"

#  fuzz: build and run libFuzzer harness on lexer, parser, C emitter, and bytecode compiler
FUZZ_SRCS = $(filter-out src/cli/main.c,$(SRCS))
fuzz: $(FUZZ_SRCS) fuzz/fuzz_ys.c $(HEADERS)
	clang -std=c11 -O1 -g -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer \
		-Iinclude $(FUZZ_SRCS) fuzz/fuzz_ys.c $(LIBS) -o ys_fuzz
	ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=64 ./ys_fuzz -max_total_time=15 -timeout=5 -max_len=4096 -rss_limit_mb=4096

#  icons: generate PNG sizes + ICO from SVG 
icons: $(ICONS_DIR)/logo.svg
	$(RSVG) -w 16  -h 16  $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_16.png
	$(RSVG) -w 32  -h 32  $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_32.png
	$(RSVG) -w 48  -h 48  $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_48.png
	$(RSVG) -w 64  -h 64  $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_64.png
	$(RSVG) -w 128 -h 128 $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_128.png
	$(RSVG) -w 256 -h 256 $(ICONS_DIR)/logo.svg -o $(ICONS_DIR)/logo_256.png
	$(CONVERT) $(ICONS_DIR)/logo_16.png  $(ICONS_DIR)/logo_32.png  \
	           $(ICONS_DIR)/logo_48.png  $(ICONS_DIR)/logo_64.png  \
	           $(ICONS_DIR)/logo_128.png $(ICONS_DIR)/logo_256.png \
	           -colors 256 $(ICONS_DIR)/ys.ico
	@echo "Icons generated → $(ICONS_DIR)/ys.ico"

#  windows: cross-compile PE32+ .exe (requires MinGW) 
#   Run `make icons` first if icons/ys.ico does not exist yet.
windows: $(ICONS_DIR)/ys.ico ys_icon.o
	$(MINGW_CC) $(CFLAGS) -static -o ys.exe $(SRCS) ys_icon.o -lm -lws2_32
	@echo "Built: ./ys.exe (Windows PE32+)"

ys_icon.o: ys_icon.rc $(ICONS_DIR)/ys.ico
	$(WINDRES) ys_icon.rc -O coff -o ys_icon.o

#  release: build all three platform binaries 
release: all windows
	@echo "--------------------------------------------"
	@echo "Release build complete"
	@echo "  Linux/macOS : ./$(EXE)"
	@echo "  Windows     : ./ys.exe"
	@echo "--------------------------------------------"

#  clean 
clean:
	rm -f ys ys.exe ys_debug ys_fuzz ys_icon.o *.o \
	      $(ICONS_DIR)/logo_*.png $(ICONS_DIR)/ys.ico

.PHONY: all test test-asan fuzz tls debug icons windows release clean