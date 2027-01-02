#!/bin/sh
set -e
VERSION=1.0.2
rm -rf nim-deb
mkdir -p nim-deb/DEBIAN nim-deb/usr/bin \
  nim-deb/usr/share/doc/wythoff-nim nim-deb/usr/share/man/man1
gcc -O2 -Wall -o nim-deb/usr/bin/wythoff-nim \
  day-114-wythoff-nim/wythoff_nim.c -lm
strip nim-deb/usr/bin/wythoff-nim
cat > nim-deb/DEBIAN/control <<EOF
Package: wythoff-nim
Version: $VERSION
Section: math
Priority: optional
Architecture: amd64
Depends: libc6
Maintainer: Thoriq Mohammad <thoriq@example.com>
Description: Wythoff Nim solver in C
 Finds a winning move from any position using Beatty
 sequences for the cold positions. Run without arguments
 for self-tests, or with two pile sizes: wythoff-nim a b
EOF
cat > nim-deb/usr/share/doc/wythoff-nim/copyright <<'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: wythoff-nim

Files: *
Copyright: 2027 Thoriq Mohammad
License: MIT
EOF
printf 'wythoff-nim (%s) unstable; urgency=medium\n\n  * Packaged release.\n\n -- Thoriq Mohammad <thoriq@example.com>  %s\n' \
  "$VERSION" "$(date -R)" | gzip -9n > nim-deb/usr/share/doc/wythoff-nim/changelog.gz
cat > nim-deb/usr/share/man/man1/wythoff-nim.1 <<'EOF'
.TH WYTHOFF-NIM 1
.SH NAME
wythoff-nim \- Wythoff Nim solver
.SH SYNOPSIS
.B wythoff-nim
[\fIa\fR \fIb\fR]
.SH DESCRIPTION
Without arguments, runs self-tests. With two pile sizes,
prints a winning move, or reports a losing position.
Cold positions are Beatty sequences of phi and phi squared.
.SH EXAMPLES
wythoff-nim 4 9
EOF
gzip -9n nim-deb/usr/share/man/man1/wythoff-nim.1
find nim-deb -type d -exec chmod 755 {} +
find nim-deb -type f -exec chmod 644 {} +
chmod 755 nim-deb/usr/bin/wythoff-nim
dpkg-deb --root-owner-group --build nim-deb \
  "wythoff-nim_${VERSION}_amd64.deb"
