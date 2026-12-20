#!/usr/bin/env bash
# Builds HX-Top-<version>-x86_64.AppImage: CMake installs to an AppDir, linuxdeploy with the Qt plugin collects Qt, QML modules and libraries, appimagetool packs it
# Usage: build-aux/appimage/build-appimage.sh [output dir]
# Env:
#   HX_APPIMAGE_WORK         build dir and AppDir; default /tmp/hx-top-appimage/<hash of the source path>, so worktrees never share one
#   HX_APPIMAGE_TOOLS        tool cache, default /tmp/hx-appimage-tools
#   HX_APPIMAGE_UPDATE_INFO  update information to embed (the release workflow passes gh-releases-zsync|...); also writes <AppImage>.zsync
#   QMAKE                    qmake of the Qt to bundle; default qmake6, else qmake
# The AppImage needs a glibc no older than the build machine's
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
WORK=${HX_APPIMAGE_WORK:-/tmp/hx-top-appimage/$(printf %s "$ROOT" | sha1sum | cut -c1-12)}
TOOLS=${HX_APPIMAGE_TOOLS:-/tmp/hx-appimage-tools}
OUT_DIR=$(realpath -m "${1:-$WORK}")
BUILD=$WORK/build
APPDIR=$WORK/AppDir
APP_ID=com.hengxin666.HXTop

mkdir -p "$TOOLS" "$OUT_DIR"
fetch() {
    [ -s "$TOOLS/$1" ] || curl -sSfL -o "$TOOLS/$1" "$2"
    chmod +x "$TOOLS/$1"
}
fetch linuxdeploy-x86_64.AppImage https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
fetch linuxdeploy-plugin-qt-x86_64.AppImage https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
fetch appimagetool-x86_64.AppImage https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage

# A build dir set up from another source tree would package that tree's code
if [ -f "$BUILD/CMakeCache.txt" ] && ! grep -qx "CMAKE_HOME_DIRECTORY:INTERNAL=$ROOT" "$BUILD/CMakeCache.txt"; then
    echo "build dir $BUILD belongs to another source tree; starting it over" >&2
    rm -rf "$BUILD"
fi
cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF >/dev/null
cmake --build "$BUILD"
VERSION=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$BUILD/CMakeCache.txt")

rm -rf "$APPDIR"
DESTDIR=$APPDIR cmake --install "$BUILD" >/dev/null

export PATH=$TOOLS:$PATH
export APPIMAGE_EXTRACT_AND_RUN=1
export NO_STRIP=1
export QMAKE=${QMAKE:-$(command -v qmake6 || command -v qmake)}
# HxUi is a static QML module linked into hx-top: the scanner cannot follow `import HxUi`, so scan its
# sources too, or the Qt modules only it imports (QtQuick.Effects) never reach the AppImage
export QML_SOURCES_PATHS=$ROOT/qml:$BUILD/_deps/hxuiqt-src/src
# Wayland and X11 both; the Wayland platform plugin names differ between Qt versions
QT_PLUGINS=$("$QMAKE" -query QT_INSTALL_PLUGINS)
EXTRA_PLATFORM_PLUGINS=$(cd "$QT_PLUGINS/platforms" && ls libqwayland*.so 2>/dev/null | paste -sd';' || true)
export EXTRA_PLATFORM_PLUGINS
export EXTRA_QT_MODULES="waylandclient;svg"
EXCLUDES=()
for pat in 'libGL*' 'libEGL*' 'libGLX*' 'libGLdispatch*' 'libOpenGL*' 'libvulkan*' 'libnvidia*' 'libcuda*' 'libgbm*' 'libdrm*' 'libwayland-client*' 'libwayland-egl*' 'libwayland-cursor*'; do
    EXCLUDES+=(--exclude-library "$pat")
done
# The Wayland client loads its EGL buffer integration as a plugin; without it Qt Quick gets no
# GL context on Wayland ("Failed to create RHI") and the window never shows
DEPS_ONLY=()
if [ -d "$QT_PLUGINS/wayland-graphics-integration-client" ]; then
    mkdir -p "$APPDIR/usr/plugins"
    cp -r "$QT_PLUGINS/wayland-graphics-integration-client" "$APPDIR/usr/plugins/"
    DEPS_ONLY=(--deploy-deps-only "$APPDIR/usr/plugins/wayland-graphics-integration-client")
fi
cd "$WORK"
"$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" "${DEPS_ONLY[@]}" \
    --executable "$APPDIR/usr/bin/hx-top" \
    --desktop-file "$APPDIR/usr/share/applications/$APP_ID.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/$APP_ID.png" \
    "${EXCLUDES[@]}" --plugin qt

rm -f "$APPDIR/AppRun" "$APPDIR/AppRun.wrapped"
install -m 755 "$HERE/AppRun" "$APPDIR/AppRun"
cp "$APPDIR/usr/share/icons/hicolor/256x256/apps/$APP_ID.png" "$APPDIR/.DirIcon"

OUTPUT=$OUT_DIR/HX-Top-$VERSION-x86_64.AppImage
UPDATE_ARGS=()
if [ -n "${HX_APPIMAGE_UPDATE_INFO-}" ]; then
    UPDATE_ARGS=(-u "$HX_APPIMAGE_UPDATE_INFO")
fi
# appimagetool writes the .zsync into its working directory
cd "$OUT_DIR"
ARCH=x86_64 "$TOOLS/appimagetool-x86_64.AppImage" --no-appstream "${UPDATE_ARGS[@]}" "$APPDIR" "$OUTPUT" >/dev/null
ls -la "$OUTPUT"*
