SDK ?= MacKernelSDK
OUT := build/HDALedFix.kext
SYSROOT := $(shell xcrun --sdk macosx --show-sdk-path)
COMMON := -arch x86_64 -mmacosx-version-min=10.13 -isysroot $(SYSROOT) -I$(SDK)/Headers \
  -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -fno-builtin -fno-common \
  -fno-stack-protector -mkernel -fapple-kext -Os -Wall
all:
	mkdir -p $(OUT)/Contents/MacOS build/obj
	clang++ $(COMMON) -std=c++17 -fno-exceptions -fno-rtti -nostdinc++ -c src/HDALedFix.cpp -o build/obj/HDALedFix.o
	clang $(COMMON) -c src/HDALedFix_info.c -o build/obj/HDALedFix_info.o
	clang++ -arch x86_64 -nostdlib -Xlinker -kext -L$(SDK)/Library/x86_64 \
	  build/obj/HDALedFix.o build/obj/HDALedFix_info.o -lkmodc++ -lkmod -lcc_kext \
	  -o $(OUT)/Contents/MacOS/HDALedFix
	cp Info.plist $(OUT)/Contents/Info.plist
	@echo built $(OUT)
clean:
	rm -rf build
