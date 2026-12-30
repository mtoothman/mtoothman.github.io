# Requires clang and wasm-ld (LLVM). Apple's clang has no WebAssembly target:
#   brew install llvm lld && make CLANG="$$(brew --prefix llvm)/bin/clang"
CLANG ?= clang
CFLAGS = --target=wasm32 -O3 -ffreestanding -nostdlib -mbulk-memory -Wall -Wextra
LDFLAGS = -Wl,--no-entry -Wl,--strip-all

sand.wasm: sand.c Makefile
	$(CLANG) $(CFLAGS) $(LDFLAGS) -o $@ $<
	chmod 644 $@ # wasm-ld marks its output executable

.PHONY: test serve
test: sand.wasm
	node test.mjs

serve: sand.wasm
	python3 -m http.server 8000
