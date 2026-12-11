#!/bin/sh
set -eu

fail() {
    printf 'MakuGramR: %s\n' "$*" >&2
    exit 1
}

release_info() {
    if [ "$os" = Darwin ]; then
        osascript -l JavaScript - "$tmp/releases.json" "$asset" <<'JS'
ObjC.import('Foundation')
function run(args) {
    const data = $.NSData.dataWithContentsOfFile(args[0])
    const releases = JSON.parse($.NSString.alloc.initWithDataEncoding(data, 4).js)
    for (const release of releases) {
        if (release.draft || release.prerelease) continue
        const file = release.assets.find(a => a.name === args[1] && a.state === 'uploaded')
        if (file) return release.tag_name + ' ' + file.name + ' ' + file.digest
    }
    return ''
}
JS
    else
        python3 - "$tmp/releases.json" "$asset" <<'PY'
import json, sys
with open(sys.argv[1], encoding='utf-8') as f:
    for release in json.load(f):
        if release['draft'] or release['prerelease']:
            continue
        for file in release['assets']:
            if file['name'] in (sys.argv[2], 'MakuGramR-linux-x64.tar.xz') and file['state'] == 'uploaded':
                print(release['tag_name'], file['name'], file.get('digest'))
                sys.exit(0)
PY
    fi
}

install_client() {
    os=$(uname -s)
    arch=$(uname -m)
    case "$os/$arch" in
        Linux/x86_64)
            asset=MakuGramR-linux-x64.txz
            command -v python3 >/dev/null || fail "Установите Python 3."
            dest="$HOME/.local/bin"
            client="$dest/makugram"
            legacy="$HOME/.local/share/MakuGramR/Telegram"
            if [ -L "$dest/makugramr" ] && [ "$(readlink -f "$dest/makugramr")" = "$legacy" ]; then
                client="$legacy"
            fi
            ;;
        Darwin/arm64|Darwin/x86_64)
            if [ "$(sysctl -n hw.optional.arm64 2>/dev/null || true)" = 1 ]; then
                arch=arm64
            fi
            asset="MakuGramR-macos-$arch.zip"
            dest="$HOME/Applications"
            ;;
        *) fail "Нет сборки для $os $arch." ;;
    esac

    mkdir -p "$dest"
    stage_parent=$dest
    if [ "$os" = Linux ]; then stage_parent=${client%/*}; fi
    tmp=$(mktemp -d "$stage_parent/.makugram.XXXXXXXX")
    cleanup() {
        if [ -d "$tmp/previous.app" ]; then
            if [ ! -e "$app" ]; then
                mv "$tmp/previous.app" "$app" || return 1
            else
                printf 'Предыдущая копия сохранена в %s/previous.app\n' "$tmp" >&2
                return
            fi
        fi
        rm -rf "$tmp"
    }
    trap cleanup EXIT
    trap 'exit 1' HUP INT TERM
    repo=pon4ikisdonut/MakuGram
    curl -fsSL --retry 3 --proto '=https' "https://api.github.com/repos/$repo/releases?per_page=100" -o "$tmp/releases.json"
    info=$(release_info)
    [ -n "$info" ] || fail "Для $os $arch пока нет опубликованной сборки."
    tag=${info%% *}
    filespec=${info#* }
    asset=${filespec%% *}
    digest=${filespec#* }
    case "$tag" in ''|*[!a-zA-Z0-9._-]*) fail "Некорректный тег релиза." ;; esac
    printf 'Скачиваю MakuGramR %s (%s %s)…\n' "$tag" "$os" "$arch"
    curl -fL --retry 3 --proto '=https' "https://github.com/$repo/releases/download/$tag/$asset" -o "$tmp/$asset"
    if [ "$os" = Darwin ]; then
        hash=$(shasum -a 256 "$tmp/$asset")
    else
        hash=$(sha256sum "$tmp/$asset")
    fi
    [ "$digest" = "sha256:${hash%% *}" ] || fail "Не удалось подтвердить SHA-256 архива."

    if [ "$os" = Darwin ]; then
        ditto -x -k "$tmp/$asset" "$tmp/unpacked"
        app="$dest/MakuGramR.app"
        new="$tmp/unpacked/Telegram.app"
        [ -x "$new/Contents/MacOS/Telegram" ] || fail "В архиве нет Telegram.app."
        if [ -e "$app" ]; then
            [ -x "$app/Contents/MacOS/Telegram" ] || fail "Путь $app уже занят."
            mv "$app" "$tmp/previous.app"
        fi
        mv "$new" "$app"
        rm -rf "$tmp/previous.app"
        printf 'Установлено. Запуск: open "%s"\n' "$app"
    else
        tar -xJOf "$tmp/$asset" Telegram > "$tmp/makugram"
        [ -s "$tmp/makugram" ] || fail "В архиве нет программы."
        chmod 755 "$tmp/makugram"
        mv -fT "$tmp/makugram" "$client"
        if [ "$client" != "$dest/makugram" ] && [ ! -e "$dest/makugram" ]; then
            ln -sfn "$client" "$dest/makugram"
        fi
        apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
        mkdir -p "$apps"
        cat > "$tmp/makugram.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=MakuGramR
Exec="$client" %u
Icon=telegram
Categories=Network;InstantMessaging;
Terminal=false
DESKTOP
        install -m 644 "$tmp/makugram.desktop" "$apps/makugram.desktop"
        printf 'Установлено. Запуск из меню приложений или командой "%s"\n' "$client"
    fi
}

install_client
