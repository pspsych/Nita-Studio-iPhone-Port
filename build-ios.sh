#!/bin/bash
# Compila la app y crea NitaStudio-iOS.ipa (sin firma de Apple). Necesita una Mac con Xcode.
set -e
cd "$(dirname "$0")"; ROOT=$PWD; MIN=${IOS_MIN:-15.0}; B=$ROOT/build/app; FFM=$ROOT/build/ffmpeg-ios/out
IOS_MIN=$MIN bash build-ffmpeg.sh
SDK=$(xcrun --sdk iphoneos --show-sdk-path); CXX=$(xcrun --sdk iphoneos -f clang++)
F="-arch arm64 -isysroot $SDK -miphoneos-version-min=$MIN -O2 -g -DNDEBUG -DIMGUI_IMPL_OPENGL_ES3 -DGLES_SILENCE_DEPRECATION -I$ROOT/src -I$FFM/include -fvisibility=hidden -Wno-misleading-indentation -Wno-deprecated-declarations"
rm -rf "$B"; mkdir -p "$B/obj"
for f in src/core/*.cpp src/ui/*.cpp src/third_party/*.cpp src/third_party/imgui/*.cpp ios/main.mm; do
  X=; case $f in */audio.cpp) X="-x objective-c++ -fobjc-arc";; *.mm) X="-fobjc-arc";; esac
  echo "$X -c $f -o $B/obj/$(basename "${f%.*}").o"
done | xargs -P "$(sysctl -n hw.ncpu)" -L1 "$CXX" $F -std=c++17
APP=$B/Payload/NitaStudio.app; mkdir -p "$APP"
"$CXX" -arch arm64 -isysroot "$SDK" -miphoneos-version-min=$MIN -Wl,-dead_strip -o "$APP/NitaStudio" "$B"/obj/*.o -L"$FFM/lib" -lavfilter -lavformat -lavcodec -lswresample -lswscale -lavutil -lx264 -lvorbisenc -lvorbis -logg -lz \
  -framework UIKit -framework Foundation -framework CoreFoundation -framework CoreGraphics -framework QuartzCore -framework OpenGLES -framework AudioToolbox -framework CoreAudio -framework AVFoundation -framework PhotosUI -framework UniformTypeIdentifiers
xcrun strip -x "$APP/NitaStudio"
cp ios/Info.plist "$APP/"; cp ios/icons/*.png "$APP/"; cp -R assets "$APP/"; printf 'APPL????' > "$APP/PkgInfo"
P=/usr/libexec/PlistBuddy; $P -c "Set :MinimumOSVersion $MIN" "$APP/Info.plist"; [ -n "$BUILD_NUMBER" ] && $P -c "Set :CFBundleVersion $BUILD_NUMBER" "$APP/Info.plist"
plutil -convert binary1 "$APP/Info.plist"; find "$APP" -name .DS_Store -delete
codesign --force --sign - --timestamp=none "$APP"   # firma vacía: AltStore, SideStore o Sideloadly ponen la tuya al instalar
mkdir -p "$ROOT/salida"; rm -f "$ROOT/salida/NitaStudio-iOS.ipa"; (cd "$B" && zip -qry "$ROOT/salida/NitaStudio-iOS.ipa" Payload)
xcrun lipo -info "$APP/NitaStudio"; xcrun otool -l "$APP/NitaStudio" | grep -A3 LC_BUILD_VERSION; ls -la "$ROOT/salida"
