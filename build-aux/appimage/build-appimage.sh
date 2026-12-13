#!/usr/bin/env bash
# Builds HX-Top-<version>-x86_64.AppImage: meson installs to an AppDir, linuxdeploy with the GTK plugin collects libraries, appimagetool packs it
# Usage: build-aux/appimage/build-appimage.sh [output dir]
# Env:
#   HX_APPIMAGE_WORK         build dir and AppDir; default /tmp/hx-top-appimage/<hash of the source path>, so worktrees never share one
#   HX_APPIMAGE_TOOLS        tool cache, default /tmp/hx-appimage-tools
#   HX_APPIMAGE_UPDATE_INFO  update information to embed (the release workflow passes gh-releases-zsync|...); also writes <AppImage>.zsync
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
fetch linuxdeploy-plugin-gtk.sh https://raw.githubusercontent.com/linuxdeploy/linuxdeploy-plugin-gtk/master/linuxdeploy-plugin-gtk.sh
fetch appimagetool-x86_64.AppImage https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage

# A build dir set up from another source tree would package that tree's code
if [ -f "$BUILD/meson-info/meson-info.json" ]; then
    built_from=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["directories"]["source"])' "$BUILD/meson-info/meson-info.json")
    if [ "$(realpath "$built_from")" != "$ROOT" ]; then
        echo "build dir $BUILD was set up from $built_from, not $ROOT; starting it over" >&2
        rm -rf "$BUILD"
    fi
fi
if [ ! -f "$BUILD/build.ninja" ]; then
    meson setup "$BUILD" "$ROOT" --prefix=/usr --buildtype=release -Dprofile=default
fi
meson compile -C "$BUILD"
VERSION=$(meson introspect --projectinfo "$BUILD" | python3 -c 'import json, sys; print(json.load(sys.stdin)["version"])')

rm -rf "$APPDIR"
DESTDIR=$APPDIR meson install -C "$BUILD" --no-rebuild >/dev/null

# Untouched copies of our own binaries, put back after linuxdeploy (see prune-appdir.py)
rm -rf "$WORK/pristine"
mkdir -p "$WORK/pristine"
cp -a "$APPDIR/usr/bin" "$APPDIR/usr/libexec" "$WORK/pristine/"

export PATH=$TOOLS:$PATH
export APPIMAGE_EXTRACT_AND_RUN=1
export DEPLOY_GTK_VERSION=4
# linuxdeploy's strip cannot read the .relr.dyn sections of Arch libraries
export NO_STRIP=1
EXCLUDES=()
# Same list as HOST_ONLY in prune-appdir.py
for pat in 'libGL*' 'libEGL*' 'libGLX*' 'libGLdispatch*' 'libOpenGL*' 'libvulkan*' 'libnvidia*' 'libcuda*' 'libgbm*' 'libdrm*'; do
    EXCLUDES+=(--exclude-library "$pat")
done
cd "$WORK"
"$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/hx-top" \
    --deploy-deps-only "$APPDIR/usr/libexec/hx-top" \
    --desktop-file "$APPDIR/usr/share/applications/$APP_ID.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/scalable/apps/$APP_ID.svg" \
    "${EXCLUDES[@]}" --plugin gtk

python3 "$HERE/prune-appdir.py" "$APPDIR" "$WORK/pristine"
rm -f "$APPDIR/AppRun" "$APPDIR/AppRun.wrapped"
install -m 755 "$HERE/AppRun" "$APPDIR/AppRun"
rsvg-convert -w 256 -h 256 -o "$APPDIR/.DirIcon" "$APPDIR/usr/share/icons/hicolor/scalable/apps/$APP_ID.svg"

OUTPUT=$OUT_DIR/HX-Top-$VERSION-x86_64.AppImage
# Pack with appimagetool directly: another linuxdeploy pass would patchelf the restored files again
UPDATE_ARGS=()
if [ -n "${HX_APPIMAGE_UPDATE_INFO-}" ]; then
    UPDATE_ARGS=(-u "$HX_APPIMAGE_UPDATE_INFO")
fi
# appimagetool writes the .zsync into its working directory
cd "$OUT_DIR"
ARCH=x86_64 "$TOOLS/appimagetool-x86_64.AppImage" --no-appstream "${UPDATE_ARGS[@]}" "$APPDIR" "$OUTPUT" >/dev/null
ls -la "$OUTPUT"*
