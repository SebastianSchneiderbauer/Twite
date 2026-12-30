#!/bin/bash
# Builds a standalone Twite.app and replaces the one in the C.L.O.A.K. repository with it.
# The new app is staged there, but not committed.
#
# Usage: tools/install-in-cloak.sh
# CLOAK_DIR and QT_DIR can point to other folders than the ones below.

set -euo pipefail

cd "$(dirname "$0")/.."

CLOAK_DIR="${CLOAK_DIR:-$(cd .. && pwd)/C.L.O.A.K}"
QT_DIR="${QT_DIR:-$HOME/Qt/6.10.3/macos}"
BUILD_DIR="build-cloak"
NEW_APP="$BUILD_DIR/app/TrenchBroom/Twite.app"
TARGET_DIR="project/trenchbroom/macOS"
TARGET_APP="$CLOAK_DIR/$TARGET_DIR/Twite.app"

fail() {
  echo "Error: $*" >&2
  exit 1
}

check_target() {
  if pgrep -f "^$TARGET_APP/Contents/MacOS/" > /dev/null; then
    fail "The Twite in C.L.O.A.K. is running. Quit it first."
  fi
  local changes
  changes="$(git -C "$CLOAK_DIR" status --porcelain --ignored -- "$TARGET_DIR")"
  if [[ -n "$changes" ]]; then
    echo "$changes" >&2
    fail "There are uncommitted changes in $CLOAK_DIR/$TARGET_DIR."
  fi
}

[[ -d "$TARGET_APP" ]] || fail "There is no app at $TARGET_APP."
[[ -d "$QT_DIR" ]] || fail "There is no Qt at $QT_DIR."
check_target

cmake -S . -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$QT_DIR" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DTB_RUN_MACDEPLOYQT=1 -DTB_SIGN_MAC_BUNDLE=0 -DTB_ENABLE_CCACHE=1 -DTB_ENABLE_PCH=0
cmake --build "$BUILD_DIR" --target TrenchBroom TbPaintLibTest TbAppLibTest TbUiLibTest

ctest --test-dir "$BUILD_DIR/lib/TbPaintLib/test" --output-on-failure -j
ctest --test-dir "$BUILD_DIR/lib/TbAppLib/test" --output-on-failure -j
# One after the other, because the windows of these tests take the focus from each other
ctest --test-dir "$BUILD_DIR/lib/TbUiLib/test" --output-on-failure

codesign --verify --deep --strict "$NEW_APP"

# The build takes a while, so check again
check_target

# Copy first, so that the old app is only gone for a moment
COPY="$TARGET_APP.new"
trap 'rm -rf "$COPY"' EXIT
rm -rf "$COPY"
ditto "$NEW_APP" "$COPY"
codesign --verify --deep --strict "$COPY"
rm -rf "$TARGET_APP"
mv "$COPY" "$TARGET_APP"
codesign --verify --deep --strict "$TARGET_APP"

# Ignore rules must not leave out parts of the app
git -C "$CLOAK_DIR" add --all --force -- "$TARGET_DIR/Twite.app"

VERSION="$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$TARGET_APP/Contents/Info.plist")"
echo "Twite $VERSION is in $TARGET_APP. It is staged, but not committed."
