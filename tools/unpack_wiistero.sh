#!/usr/bin/env bash
set -euo pipefail

# Unpacks the prebuilt Wiistero DS pack from wiistero/ into build/wiistero/.
# The pack is intentionally discovered by glob so replacing the archive in
# wiistero/ works without editing this script or the GitHub Actions workflow.

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PACK_DIR="$REPO_ROOT/wiistero"
OUT_DIR="$REPO_ROOT/build/wiistero"
STAMP="$OUT_DIR/.pack_sha256"

shopt -s nullglob
ARCHIVES=("$PACK_DIR"/wiistero-*.tar.xz)
shopt -u nullglob

if [ "${#ARCHIVES[@]}" -eq 0 ]; then
    echo "ERROR: No wiistero-*.tar.xz pack found in $PACK_DIR" >&2
    exit 1
fi
if [ "${#ARCHIVES[@]}" -gt 1 ]; then
    echo "ERROR: Multiple wiistero-*.tar.xz archives found in $PACK_DIR:" >&2
    printf '  %s\n' "${ARCHIVES[@]}" >&2
    exit 1
fi

ARCHIVE="${ARCHIVES[0]}"
ARCHIVE_NAME="$(basename "$ARCHIVE")"
SHA_FILE="${ARCHIVE%.tar.xz}.sha256"

if [ -f "$SHA_FILE" ]; then
    echo "Verifying SHA-256 of $ARCHIVE_NAME..."
    (cd "$PACK_DIR" && sha256sum -c "$(basename "$SHA_FILE")")
fi

ACTUAL_SHA="$(sha256sum "$ARCHIVE" | awk '{print $1}')"
if [ -f "$STAMP" ] && [ -f "$OUT_DIR/wiistero.mk" ] && [ "$(cat "$STAMP")" = "$ACTUAL_SHA" ]; then
    echo "Wiistero DS pack already unpacked ($ARCHIVE_NAME)."
    exit 0
fi

echo "Unpacking $ARCHIVE_NAME into $OUT_DIR..."
rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR"
tar -xJf "$ARCHIVE" -C "$OUT_DIR"

if [ ! -f "$OUT_DIR/wiistero.mk" ]; then
    echo "ERROR: Unpacked archive does not contain wiistero.mk" >&2
    exit 1
fi

printf '%s\n' "$ACTUAL_SHA" > "$STAMP"
echo "Wiistero DS pack ready: $ARCHIVE_NAME"