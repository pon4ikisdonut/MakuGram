#!/bin/sh
set -eu

package=$1
target=$(readlink -e -- "$2")
[ -f "$target" ] && [ -x "$target" ] || exit 1

# Stage on the installation filesystem so rename is atomic, even for a
# running executable or a profile stored on another mount.
staged=$(mktemp -- "${target%/*}/.makugram-update.XXXXXXXX")
trap 'rm -f -- "$staged"' EXIT
trap 'exit 1' HUP INT TERM
case "$package" in
    *.txz|*.tar.xz|*.tar.gz) tar -xOf "$package" -- Telegram > "$staged" ;;
    *.AppImage) cat -- "$package" > "$staged" ;;
    *) exit 1 ;;
esac

# ELF64, little endian, current ELF version, x86-64 executable or PIE.
header=$(od -An -v -tx1 -N20 -- "$staged" | tr -d '[:space:]')
case "$header" in
    7f454c46020101??????????????????0[23]003e00) ;;
    *) exit 1 ;;
esac
[ "$(stat -c %s -- "$staged")" -ge 64 ]
chmod --reference="$target" -- "$staged"
[ -x "$staged" ]
mv -fT -- "$staged" "$target"
