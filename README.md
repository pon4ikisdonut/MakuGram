# MakuGramR (Refresh)

[![Build MakuGram](https://github.com/pon4ikisdonut/MakuGram/actions/workflows/build.yml/badge.svg)](https://github.com/pon4ikisdonut/MakuGram/actions/workflows/build.yml)
[![GitHub Release](https://img.shields.io/github/v/release/pon4ikisdonut/MakuGram?include_prereleases&label=release)](https://github.com/pon4ikisdonut/MakuGram/releases)
**MakuGramR (Refresh)** — форк **MakuGram v1.2.1** и **Telegram Desktop v7.6.0** с расширенными возможностями модерации, приватности, встроенным WebSocket-прокси (TG WS Proxy) и полноценным режимом невидимки (Ghost Mode).

---

## Быстрая установка

Закройте MakuGramR и выполните команду для своей системы. Для обновления повторите ту же команду. Скрипт выбирает последний стабильный релиз с файлом для вашей платформы и проверяет его SHA-256 по данным GitHub. Если в свежем релизе нужного файла нет, скрипт ищет его в предыдущих.

**Linux x86-64 и macOS (Apple Silicon или Intel)**

```sh
curl -fsSL https://raw.githubusercontent.com/pon4ikisdonut/MakuGram/makugram/install.sh | sh
```

На Linux нужны `curl`, Python 3, `tar` с поддержкой xz и `sha256sum`. Запускайте без `sudo`. Клиент появится в меню приложений и в `~/.local/bin/makugram`. На Mac откройте `~/Applications/MakuGramR.app`.

На Linux со сборкой b48 или старше после выхода исправленной сборки один раз повторите команду установки выше. Дальнейшие обновления можно устанавливать кнопкой перезапуска в клиенте.

**Системные пакеты Linux x86-64**

Скачайте один подходящий файл из [релиза](https://github.com/pon4ikisdonut/MakuGram/releases/latest). Выполните команду в каталоге загрузки, где лежит только одна версия пакета.

| Дистрибутив | Установка или обновление |
| --- | --- |
| Arch, Artix, Manjaro, EndeavourOS, CachyOS | `sudo pacman -U ./makugramr-*.pkg.tar.zst` |
| Debian, Ubuntu, Linux Mint, Pop!_OS, Zorin OS | `sudo apt install ./makugramr*.deb` |
| Fedora, Rocky Linux, AlmaLinux | `sudo dnf install ./makugramr*.rpm` |
| openSUSE | `sudo zypper install ./makugramr*.rpm` |

Запускайте клиент из меню приложений или командой `makugramr`. Для обновления скачайте новый пакет и повторите установку. Для других систем с glibc доступен переносимый архив `MakuGramR-linux-x64.txz`.

**macOS**

Для Apple Silicon выбирайте `MakuGramR-macos-arm64.zip`, для Intel — `MakuGramR-macos-x86_64.zip`. Распакуйте архив и перенесите `Telegram.app` в папку приложений под именем `MakuGramR.app`. Сборки подписаны локальной подписью ad hoc и не проходят нотарификацию Apple. При первом запуске macOS может заблокировать приложение.

**Windows x64 · PowerShell**

```powershell
irm https://raw.githubusercontent.com/pon4ikisdonut/MakuGram/makugram/install.ps1 | iex
```

Откроется мастер установки. Если нужной сборки ещё нет, скрипт сообщит об этом.

[Посмотреть install.sh](install.sh) · [Посмотреть install.ps1](install.ps1) · [Скачать вручную](https://github.com/pon4ikisdonut/MakuGram/releases)

---

## 👥 Авторы и Сообщество

* **Автор (Refresh)**: [pon4ikisdonut](https://t.me/pon4ikisdonut)
* **Автор (Original MakuGram)**: [Mark Adderly](https://github.com/MarkAdderly)
* **Личка автора**: [t.me/pon4ikisdonut](https://t.me/pon4ikisdonut)
* **Репозиторий проекта**: [github.com/pon4ikisdonut/MakuGram](https://github.com/pon4ikisdonut/MakuGram)
* **Оригинальный репозиторий MakuGram**: [github.com/MarkAdderly/MakuGram](https://github.com/MarkAdderly/MakuGram)

---

## ✨ Ключевые возможности

### 👻 Ghost Mode (Режим невидимки)
* **Не передавать статус «В сети»**: собеседники всегда видят статус «был(а) недавно», даже если вы активно используете клиент и отправляете сообщения.
* **Не отмечать сообщения прочитанными**: входящие сообщения остаются непрочитанными на сервере, собеседник не видит галочек о прочтении.
* **Скрытие набора текста**: никто не увидит, что вы печатаете текст, записываете голосовое или видеосообщение.
* **Анонимный просмотр историй**: просмотр историй пользователей и каналов без отметки и без попадания в список просмотров.
* **Не отправлять статус прослушивания**: открытие голосовых сообщений и видеокружков не передается серверу.

### 🌐 Встроенный TG WS Proxy (WebSocket MTProto Proxy)
* Полноценно встроенный в клиент локальный WebSocket-прокси для обхода DPI, замедлений и сетевых блокировок Telegram через Cloudflare без использования сторонних VPN.
* Автоматическая загрузка и обновление списка рабочих WebSocket-доменов прямо из GitHub (`Flowseal/tg-ws-proxy`).
* Переключение в один клик в «Настройках прокси и сети» с авто-конфигурацией соединения.
* Автоматический failover между серверами и официальными шлюзами Telegram Web (`venus`, `aurora`, `vesta`, `pluto`, `flora`).

### 📦 Авто-обновления и CI/CD
* **GitHub Releases Auto-Updater**: обновление прямо из релизов GitHub в один клик с бесшовной подменой бинарного файла на лету.
* **Система номеров билдов**: каждый запуск сборки в CI инкрементирует номер билда (Build #N), отображаемый в окне «О клиенте».
* **Готовый установщик Windows**: сборка официального инсталлятора Inno Setup (`MakuGramR-Setup-x64.exe`) прямо в GitHub Actions.

### 🛡️ Модерация и удобство чатов
* **Пересылка без автора**: отправка сообщений без указания исходного источника.
* **Локальный спам-фильтр**: продвинутый фильтр нежелательных слов с поддержкой масок (`*`) и регулярных выражений.
* **Быстрый бан в заявках**: кнопка немедленного бана прямо в окне заявок на вступление.
* **Бейдж «Новичок»**: подсветка участников, вступивших в группу менее 3 месяцев назад.
* **Снятие ограничений на копирование**: возможность копировать текст, медиа и делать скриншоты в защищенных каналах.
* **Массовое удаление**: быстрая очистка своих сообщений за день, неделю, месяц или всё время.

### 🎬 Медиа и внешний вид
* **Отправка медиа в максимальном качестве**: отправка фото и видео без избыточного сжатия по умолчанию.
* **Регулировка громкости колесиком мыши**: быстрое изменение звука при полноэкранном воспроизведении.
* **Конвертер валют**: автоматическое распознавание валют в сообщениях с конвертацией по клику или наведению.
* **Режим стримера**: размытие аватарок и сокрытие конфиденциальных данных для безопасных стримов и записей экрана.
* **Компактный список чатов**: увеличение вместимости списка диалогов в два раза.

---

## 🛠️ Сборка из исходников

Сборка осуществляется через стандартную систему сборки Telegram Desktop с поддержкой CMake и Visual Studio 2022 (MSVC v143 / v144):

Подробные инструкции по сборке:
* [Сборка под Windows](docs/building-win.md)
* [Сборка под Linux](docs/building-linux.md)
* [Сборка под macOS](docs/building-mac.md)

---

## 📄 Лицензия

MakuGramR распространяется под лицензией GNU General Public License v3.0 с исключением OpenSSL (GPLv3 with OpenSSL Exception). Подробности в файле [LICENSE](LICENSE).
