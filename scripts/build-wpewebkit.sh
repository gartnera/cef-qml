#!/bin/sh
# Usage: scripts/build-wpewebkit.sh <prefix> [<workdir>]
#
# Builds WPE WebKit from its release tarball into <prefix> for bundling
# with the WebKitQml module (release tarballs): the WPEPlatform API with
# CPU rendering (shared-memory buffers), no media, no legacy libwpe API,
# no GStreamer, no sandbox. Libraries go to <prefix>/lib, WebKit's processes to
# <prefix>/libexec/wpe-webkit-2.0; all with relative RUNPATHs, so the tree
# can be moved. scripts/wpewebkit/*.patch are applied first (WebKit honours
# WEBKIT_EXEC_PATH in release builds, which the plugin sets to the bundled
# processes).
#
# Takes 1-3 hours on 4 cores. <workdir> (default: a temporary directory)
# keeps the download and the build tree; rerunning with the same one
# rebuilds incrementally. Build dependencies (Ubuntu 24.04):
# .github/apt-packages-wpewebkit.txt.
#
# WPEWEBKIT_VERSION / WPEWEBKIT_SHA256 select another release; JOBS sets
# the parallelism (default: nproc).
set -eu
[ $# -ge 1 ] || { echo "usage: $0 <prefix> [<workdir>]" >&2; exit 2; }
version=${WPEWEBKIT_VERSION:-2.54.4}
sha256=${WPEWEBKIT_SHA256:-1c26f099933666c14a87424907a67b0cb08263e8ea7c7065af644817c05051f7}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"; prefix=$(cd "$1" && pwd)
if [ $# -ge 2 ]; then mkdir -p "$2"; work=$(cd "$2" && pwd)
else work=$(mktemp -d); trap 'rm -rf "$work"' EXIT INT TERM; fi
jobs=${JOBS:-$(nproc)}

tarball=$work/wpewebkit-$version.tar.xz
if ! { [ -f "$tarball" ] && echo "$sha256  $tarball" | sha256sum -c --quiet; }; then
  curl -fL --retry 3 -o "$tarball" "https://wpewebkit.org/releases/wpewebkit-$version.tar.xz"
  echo "$sha256  $tarball" | sha256sum -c --quiet
fi
src=$work/wpewebkit-$version
if [ ! -f "$src/.cefqml-patched" ]; then
  rm -rf "$src"
  tar --no-same-owner -C "$work" -xf "$tarball"
  for p in "$here"/wpewebkit/*.patch; do
    patch -d "$src" -p1 --forward <"$p"
  done
  touch "$src/.cefqml-patched"
fi

enable_off="DOCUMENTATION INTROSPECTION JOURNALD_LOG WPE_PLATFORM_DRM
  WPE_PLATFORM_WAYLAND WPE_LEGACY_API WPE_QT_API VIDEO WEB_AUDIO GAMEPAD
  BUBBLEWRAP_SANDBOX SPEECH_SYNTHESIS WEBDRIVER MINIBROWSER API_TESTS SPELLCHECK
  MEDIA_STREAM MEDIA_RECORDER WEB_CODECS ENCRYPTED_MEDIA"
# GStreamer only serves the media features turned off above; with it on and
# those off, 2.54 does not compile (VideoDecoder.cpp).
use_off="SYSTEM_UNIFDEF GSTREAMER ATK FLITE LIBBACKTRACE LIBHYPHEN JPEGXL AVIF SYSPROF_CAPTURE"
opts=
for o in $enable_off; do opts="$opts -DENABLE_$o=OFF"; done
for o in $use_off; do opts="$opts -DUSE_$o=OFF"; done
# shellcheck disable=SC2086
cmake -S "$src" -B "$work/build" -G Ninja \
  -DPORT=WPE -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_LIBEXECDIR=libexec \
  -DCMAKE_INSTALL_RPATH='$ORIGIN:$ORIGIN/../../lib:$ORIGIN/../..' \
  -DCMAKE_SKIP_INSTALL_RPATH=OFF -DCMAKE_BUILD_WITH_INSTALL_RPATH=OFF \
  -DENABLE_WPE_PLATFORM=ON -DENABLE_WPE_PLATFORM_HEADLESS=ON \
  $opts
ninja -C "$work/build" -j "$jobs"
ninja -C "$work/build" install >/dev/null
# WebKit's own license files (LGPL-2.1 and BSD for WebKit, those of the
# third-party code it builds in), for redistribution with the bundle.
licenses=$prefix/share/licenses/wpewebkit
rm -rf "$licenses"
(cd "$src/Source" && find . \( -iname 'LICENSE*' -o -iname 'COPYING*' \) -type f) |
  while read -r f; do
    mkdir -p "$licenses/$(dirname "$f")"
    cp "$src/Source/$f" "$licenses/$f"
  done
echo "WPE WebKit $version installed into $prefix"
