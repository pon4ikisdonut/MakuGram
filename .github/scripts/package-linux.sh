#!/usr/bin/env bash
set -euo pipefail

# Reuse the exact binary tested by the portable Linux job.
mkdir -p payload packages
tar -xJf MakuGramR-linux-x64.txz -C payload Telegram
test -x payload/Telegram
export APP_VERSION
APP_VERSION=$(sed -n 's/.*kVersion = "\([^"]*\)";/\1/p' Telegram/SourceFiles/makugram/makugram_updater.h)
[[ $APP_VERSION =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $GITHUB_RUN_NUMBER =~ ^[0-9]+$ ]]
desktop-file-validate .github/packaging/makugramr.desktop

url=https://github.com/goreleaser/nfpm/releases/download/v2.49.2
curl -fsSL --retry 3 "$url/nfpm_2.49.2_Linux_x86_64.tar.gz" -o nfpm.tar.gz
echo '494554fc9105c0bcea5c5e8e6cb9b4ac155ff5b22f27501c9e9e8d8803ca1c15  nfpm.tar.gz' | sha256sum -c -
tar -xzf nfpm.tar.gz nfpm
for format in archlinux deb rpm; do
    ./nfpm package --config .github/packaging/nfpm.yaml --packager "$format" --target packages/
done

mkdir check-arch check-rpm
tar --zstd -xf packages/*.pkg.tar.zst -C check-arch
dpkg-deb -x packages/*.deb check-deb
rpm2cpio packages/*.rpm | (cd check-rpm && cpio -idm)
for root in check-arch check-deb check-rpm; do
    test -x "$root/usr/bin/makugramr"
    cmp payload/Telegram "$root/usr/bin/makugramr"
    test -s "$root/usr/share/icons/hicolor/256x256/apps/makugramr.png"
    desktop-file-validate "$root/usr/share/applications/makugramr.desktop"
done
