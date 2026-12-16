#!/bin/sh
# Run from the repository root with Zig 0.13 and an unpacked libwebp 1.6.0.
set -eu
: "${ZIG:=zig}"
: "${WEBP:=build/libwebp-1.6.0}"
: "${ZIG_GLOBAL_CACHE_DIR:=$PWD/build/zig-cache}"
export ZIG_GLOBAL_CACHE_DIR
test -f "$WEBP/src/webp/decode.h" || { echo "Set WEBP to the extracted libwebp-1.6.0 directory" >&2; exit 1; }
mkdir -p build dist
set -- "$WEBP"/src/dec/*.c "$WEBP"/src/demux/demux.c
for name in alpha_processing cpu dec dec_clip_tables filters lossless rescaler upsampling yuv; do
  set -- "$@" "$WEBP/src/dsp/$name.c"
  if test -f "$WEBP/src/dsp/${name}_sse2.c"; then set -- "$@" "$WEBP/src/dsp/${name}_sse2.c"; fi
done
for name in bit_reader_utils color_cache_utils filters_utils huffman_utils palette quant_levels_dec_utils random_utils rescaler_utils thread_utils utils; do
  set -- "$@" "$WEBP/src/utils/$name.c"
done
"${RC:-llvm-rc}" /fo build/windows.res windows/resources.rc
"$ZIG" cc -target x86_64-windows-gnu -std=c11 -Oz -s -ffunction-sections -fdata-sections \
  -municode -Wl,--subsystem,windows -DUNICODE -D_UNICODE -DNDEBUG -I"$WEBP" -I"$WEBP/src" \
  windows/main.c windows/folder.c windows/image.c windows/webp.c core/tiny.c "$@" build/windows.res \
  -lcomctl32 -lcomdlg32 -lgdi32 -lshell32 -lshlwapi -lole32 -loleaut32 -luuid -lwindowscodecs \
  -luser32 -ldwmapi -ladvapi32 -o dist/TinyMage.exe
