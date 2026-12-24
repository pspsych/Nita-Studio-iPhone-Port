#!/bin/bash
# Descarga y compila las bibliotecas de FFmpeg para iPhone (arm64). Las deja en build/ffmpeg/{include,lib}.
#   ./build-ffmpeg.sh          en una Mac con Xcode
# (TARGET=host y TARGET=check sólo se usan para probar el proyecto en Linux.)
set -e
cd "$(dirname "$0")"; ROOT=$PWD; MIN=${IOS_MIN:-15.0}; TARGET=${TARGET:-ios}; W=${WORK:-$ROOT/build/ffmpeg-$TARGET}; P=$W/out
J=$(sysctl -n hw.ncpu 2>/dev/null || nproc)
mkdir -p "$W" "$P/include" "$P/lib"
get() { # nombre url
  [ -d "$W/$1" ] && return; echo "== descargando $1"; mkdir -p "$W/$1.tmp"; curl -fsSL --retry 5 --retry-delay 3 "$2" -o "$W/$1.tgz"; tar xzf "$W/$1.tgz" -C "$W/$1.tmp" --strip-components=1; mv "$W/$1.tmp" "$W/$1"; }
[ -f "$P/ok" ] && { echo "FFmpeg ya estaba compilado"; exit 0; }
GH=https://codeload.github.com
get ffmpeg $GH/FFmpeg/FFmpeg/tar.gz/refs/tags/n7.1.1
get x264   $GH/mirror/x264/tar.gz/refs/heads/stable
get ogg    $GH/xiph/ogg/tar.gz/refs/tags/v1.3.5
get vorbis $GH/xiph/vorbis/tar.gz/refs/tags/v1.3.7

case $TARGET in
  ios)   SDK=$(xcrun --sdk iphoneos --show-sdk-path); CC="$(xcrun --sdk iphoneos -f clang)"; AR="$(xcrun -f ar)"; RANLIB="$(xcrun -f ranlib)"; NM="$(xcrun -f nm)"
         F="-arch arm64 -isysroot $SDK -miphoneos-version-min=$MIN"; X264="--host=aarch64-apple-darwin"; FF="--enable-cross-compile --target-os=darwin --arch=arm64";;
  check) CC=${CC:?}; AR=${AR:?}; RANLIB=${RANLIB:?}; NM=${NM:-llvm-nm}; F="$CHECKFLAGS"; X264="--host=aarch64-apple-darwin"; FF="--enable-cross-compile --target-os=darwin --arch=arm64";;
  host)  CC=gcc; AR=ar; RANLIB=ranlib; NM=nm; F=""; X264=""; FF="";;
esac
F="$F -O2 -fPIC"

echo "== ogg y vorbis"
cat > "$P/include/ogg_config_types.h" <<'H'
#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__
#include <stdint.h>
typedef int16_t ogg_int16_t; typedef uint16_t ogg_uint16_t; typedef int32_t ogg_int32_t; typedef uint32_t ogg_uint32_t; typedef int64_t ogg_int64_t; typedef uint64_t ogg_uint64_t;
#endif
H
mkdir -p "$P/include/ogg" "$P/include/vorbis" "$W/obj"; cp "$W/ogg/include/ogg/ogg.h" "$W/ogg/include/ogg/os_types.h" "$P/include/ogg/"; mv "$P/include/ogg_config_types.h" "$P/include/ogg/config_types.h"; cp "$W"/vorbis/include/vorbis/*.h "$P/include/vorbis/"
rm -f "$W"/obj/*.o; for f in "$W"/ogg/src/{bitwise,framing}.c; do $CC $F -I"$P/include" -c "$f" -o "$W/obj/ogg_$(basename "$f" .c).o"; done; $AR rcs "$P/lib/libogg.a" "$W"/obj/ogg_*.o
for f in mdct smallft block envelope window lsp lpc analysis synthesis psy info floor1 floor0 res0 mapping0 registry codebook sharedbook lookup bitrate vorbisenc; do $CC $F -w -I"$P/include" -I"$W/vorbis/lib" -c "$W/vorbis/lib/$f.c" -o "$W/obj/vb_$f.o"; done
$AR rcs "$P/lib/libvorbisenc.a" "$W/obj/vb_vorbisenc.o"; rm "$W/obj/vb_vorbisenc.o"; $AR rcs "$P/lib/libvorbis.a" "$W"/obj/vb_*.o; $RANLIB "$P"/lib/*.a

echo "== x264"
( cd "$W/x264"; x() { CC="$CC" AR="$AR" RANLIB="$RANLIB" STRIP=true ./configure $X264 --prefix="$P" --enable-static --enable-pic --disable-cli --disable-opencl --extra-cflags="$F" --extra-asflags="${F% -O2 -fPIC}" --extra-ldflags="${F% -O2 -fPIC}" "$@"; }
  { x && make -j$J && make install; } > "$W/x264.log" 2>&1 || { echo "   sin ensamblador"; make distclean > /dev/null 2>&1 || true; x --disable-asm > "$W/x264.log" 2>&1 && make -j$J >> "$W/x264.log" 2>&1 && make install >> "$W/x264.log" 2>&1; } || { tail -40 "$W/x264.log"; exit 1; } )
mkdir -p "$P/lib/pkgconfig"; for l in ogg vorbis vorbisenc; do r=; [ $l = vorbis ] && r=ogg; [ $l = vorbisenc ] && r="vorbis ogg"; printf 'Name: %s\nDescription: %s\nVersion: 1.3.7\nRequires: %s\nLibs: -L%s/lib -l%s -lm\nCflags: -I%s/include\n' $l $l "$r" "$P" $l "$P" > "$P/lib/pkgconfig/$l.pc"; done

echo "== ffmpeg (tarda unos minutos)"
( cd "$W/ffmpeg"; export PKG_CONFIG_LIBDIR="$P/lib/pkgconfig" PKG_CONFIG_PATH="$P/lib/pkgconfig"; PC=pkg-config; command -v pkg-config > /dev/null || { PC="$W/pkg-config"; cp "$ROOT/tools/pkg-config-min.sh" "$PC"; chmod +x "$PC"; }
  { ./configure $FF --prefix="$P" --cc="$CC" --ar="$AR" --ranlib="$RANLIB" --nm="$NM" --pkg-config="$PC" --pkg-config-flags=--static --extra-cflags="$F -I$P/include" --extra-ldflags="${F% -O2 -fPIC} -L$P/lib" \
      --enable-static --disable-shared --enable-pic --disable-programs --disable-doc --disable-debug --disable-avdevice --disable-postproc --disable-network --disable-autodetect --enable-zlib \
      --enable-gpl --enable-version3 --enable-libx264 --enable-libvorbis $FFEXTRA && make -j$J && make install; } > "$W/ffmpeg.log" 2>&1 || { tail -30 "$W/ffmpeg.log"; tail -40 ffbuild/config.log; exit 1; } )
ls -la "$P/lib"; touch "$P/ok"
