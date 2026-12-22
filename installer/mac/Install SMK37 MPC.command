#!/bin/bash
# SMK37 MPC: установщик профиля для macOS.
# Двойной щелчок открывает Терминал и показывает меню. Ничего не перезапускает
# и не отправляет в интернет.
#
# Для проверки без меню:
#   "Install SMK37 MPC.command" --local-to ПАПКА    скопировать профиль в папку
#   SMK37_DRY_RUN=1                                  по сети ничего не записывать
#   "Install SMK37 MPC.command" --ssh IP             только SSH, без меню
#   SMK37_FAKE_VERSION=3.10.1.12 ... --check-version IP   проверка версии с подставной версией

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
NAME="SMK37 MPC"
SRC="$ROOT/Profile/$NAME"
USER_DEVICES="$HOME/Library/Application Support/Akai/MPC 3/Devices"
SYSTEM_DEVICES="/Library/Application Support/Akai/MPC 3/Devices"
DRY="${SMK37_DRY_RUN:-0}"
MIN_MAJOR=3   # профиль рассчитан на MPC OS 3.11 и новее
MIN_MINOR=11

say()  { printf '%s\n' "$*"; }
rule() { printf '\n%s\n' "------------------------------------------------------------"; }
wait_key() { [ -t 0 ] && { printf '\nНажмите Enter, чтобы вернуться в меню... '; read -r _; }; }

urlenc() { # процентное кодирование для адреса //имя:пароль@сервер/общая-папка
    local LC_ALL=C s="$1" i c out=""
    for ((i = 0; i < ${#s}; i++)); do
        c="${s:i:1}"
        case "$c" in
            [a-zA-Z0-9.~_-]) out+="$c" ;;
            *) out+="$(printf '%%%02X' "'$c")" ;;
        esac
    done
    printf '%s' "$out"
}

check_source() {
    if [ ! -f "$SRC/smk37mpc.ini" ] || [ ! -f "$SRC/smk37mpc.lua" ]; then
        say "Не найдены файлы профиля в папке:"
        say "  $SRC"
        say "Распакуйте архив целиком и запустите установщик из его папки Mac."
        return 1
    fi
}

# Копирует профиль в папку $1 (создаётся при необходимости) и сверяет файлы.
copy_profile() {
    local dest="$1" f
    mkdir -p "$dest" || return 1
    for f in smk37mpc.ini smk37mpc.lua; do
        cp -f "$SRC/$f" "$dest/$f" || return 1
        cmp -s "$SRC/$f" "$dest/$f" || { say "Файл $f записался с ошибкой."; return 1; }
    done
}

reload_note() {
    say ""
    say "Чтобы MPC увидел профиль:"
    say "  - на компьютере: в MPC меню Tools -> Reload Controller Scripts"
    say "    (или перезапустите MPC);"
    say "  - на Live, One, X: сохраните проект и выключите и включите прибор"
    say "    кнопкой питания. Установщик сам ничего не перезапускает."
}

# ------------------------------------------------------- версия MPC OS

# 0, если версия $1 (например 3.11.0.12) не ниже 3.11; 1, если ниже; 2, если не число.
version_ok() {
    local rest maj min
    maj="${1%%.*}"; rest="${1#*.}"; min="${rest%%.*}"
    case "$maj$min" in ''|*[!0-9]*) return 2 ;; esac
    [ "$maj" -gt "$MIN_MAJOR" ] && return 0
    [ "$maj" -eq "$MIN_MAJOR" ] && [ "$min" -ge "$MIN_MINOR" ] && return 0
    return 1
}

# Читает версию с прибора по SSH без запроса пароля. Пусто, если не вышло.
device_version() {
    [ -n "${SMK37_FAKE_VERSION:-}" ] && { printf '%s' "$SMK37_FAKE_VERSION"; return; }
    ssh -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new "root@$1" \
        'for f in /usr/bin/MPC /usr/bin/Force /usr/bin/force; do [ -f "$f" ] && { strings "$f" | grep -m1 -E "^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+ \([0-9a-f]+\)$" | cut -d" " -f1; break; }; done' 2>/dev/null
}

check_version() { # $1 IP; 0 = можно ставить
    local v a
    v="$(device_version "$1")"
    if [ -n "$v" ]; then
        if version_ok "$v"; then
            say "Версия на приборе: MPC OS $v. Подходит (нужна 3.11 или новее)."
            return 0
        fi
        say "На приборе MPC OS $v, а профилю нужна 3.11 или новее."
        say "Обновите прибор (Preferences) и запустите установщик снова."
        return 1
    fi
    say "Версию прибора прочитать не удалось (по SMB её не видно)."
    say "Посмотрите её на приборе: Preferences, раздел с версией."
    printf 'Там 3.11 или новее? [д/Н] '
    read -r a
    case "$a" in д|Д|y|Y) return 0 ;; esac
    say "Остановился: на версиях ниже 3.11 профиль не поддерживается."
    return 1
}

# --------------------------------------------------------------- этот Mac

install_local() {
    rule
    say "Установка в MPC на этом Mac"
    check_source || return 1
    local dest="$USER_DEVICES/$NAME"
    say "Папка: $dest"
    if copy_profile "$dest"; then
        say "Готово: профиль установлен и файлы сверены."
    else
        say "Не удалось скопировать профиль."
        return 1
    fi
    if [ -d "$SYSTEM_DEVICES/$NAME" ]; then
        say ""
        say "ВНИМАНИЕ: старая копия профиля найдена ещё и здесь:"
        say "  $SYSTEM_DEVICES/$NAME"
        say "Две копии мешают друг другу. Удалите вторую (понадобится пароль Mac):"
        say "  sudo rm -rf \"$SYSTEM_DEVICES/$NAME\""
    fi
    if pgrep -x "MPC 3" >/dev/null 2>&1 || pgrep -f "MPC 3.app" >/dev/null 2>&1; then
        say ""
        say "MPC сейчас запущен: выберите в нём Tools -> Reload Controller Scripts."
    else
        say ""
        say "Запустите MPC, затем подключите клавиатуру."
    fi
}

uninstall_local() {
    rule
    local dest="$USER_DEVICES/$NAME"
    if [ ! -d "$dest" ]; then say "Профиль в $dest не найден."; return 0; fi
    printf 'Удалить папку "%s"? [д/Н] ' "$dest"
    read -r a
    case "$a" in
        д|Д|y|Y) rm -rf "$dest" && say "Удалено." ;;
        *) say "Оставил как есть." ;;
    esac
}

# ------------------------------------------------------------ MPC по сети

SSH_OPTS=(-o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new)

smb_install() {
    local ip="$1" user pw enc listing share mnt found="" dest docs_name
    printf 'Имя пользователя SMB [mpc]: '
    read -r user
    user="${user:-mpc}"
    printf 'Пароль SMB (при вводе не виден): '
    read -r -s pw
    printf '\n'
    enc="$(urlenc "$user"):$(urlenc "$pw")"
    say "Подключаюсь по SMB..."
    listing="$(smbutil view "//$enc@$ip" 2>&1)"
    if printf '%s' "$listing" | grep -qiE 'authentication|permission|denied|logon'; then
        say "Неверное имя или пароль. Их задают в MPC: Preferences -> Enhancements,"
        say "сетевой доступ к файлам (SMB). Попробуйте ещё раз."
        return 1
    fi
    local shares
    shares="$(printf '%s\n' "$listing" | sed -nE 's/^(.*[^ ]) +Disk( .*)?$/\1/p')"
    if [ -z "$shares" ]; then
        say "Не удалось получить список папок прибора:"
        printf '%s\n' "$listing" | sed 's/^/  /'
        return 1
    fi
    say "Общие папки: $(printf '%s' "$shares" | tr '\n' ',' | sed 's/,$//; s/,/, /g')"

    while IFS= read -r share; do
        [ -z "$share" ] && continue
        mnt="$(mktemp -d /tmp/smk37.XXXXXX)"
        if mount_smbfs "//$enc@$ip/$(urlenc "$share")" "$mnt" >/dev/null 2>&1; then
            for docs_name in "MPC Documents" "Force Documents"; do
                [ -d "$mnt/$docs_name" ] && { found="$share"; break; }
            done
            [ -n "$found" ] && break
            umount "$mnt" >/dev/null 2>&1
        fi
        rmdir "$mnt" 2>/dev/null
        mnt=""
    done <<< "$shares"

    if [ -z "$found" ]; then
        say "Папка \"MPC Documents\" (на Force \"Force Documents\") не найдена ни в одной из общих папок."
        say "Откройте MPC хотя бы раз, чтобы она создалась, и повторите."
        return 1
    fi
    dest="$mnt/$docs_name/Devices/$NAME"
    say "Нашёл: $found / $docs_name / Devices"
    if [ "$DRY" = 1 ]; then
        say "[пробный запуск] скопировал бы профиль в $dest"
        umount "$mnt" >/dev/null 2>&1; rmdir "$mnt" 2>/dev/null
        return 0
    fi
    if copy_profile "$dest"; then
        sync
        say "Готово: профиль установлен на прибор, файлы сверены."
        umount "$mnt" >/dev/null 2>&1 || diskutil unmount force "$mnt" >/dev/null 2>&1
        rmdir "$mnt" 2>/dev/null
        return 0
    fi
    umount "$mnt" >/dev/null 2>&1
    rmdir "$mnt" 2>/dev/null
    return 1
}

ssh_install() {
    local ip="$1" base f
    if ! command -v ssh >/dev/null 2>&1; then say "На этом Mac нет ssh."; return 1; fi
    say "Подключаюсь по SSH (если спросит пароль, введите его)..."
    base="$(ssh "${SSH_OPTS[@]}" "root@$ip" 'for r in /nvme /storage /sdcard /media/*; do for n in "MPC Documents" "Force Documents"; do [ -d "$r/$n" ] && { echo "$r/$n"; break 2; }; done; done')"
    if [ -z "$base" ]; then
        say "Не нашёл папку \"MPC Documents\" (на Force \"Force Documents\") на приборе."
        return 1
    fi
    say "Нашёл: $base/Devices"
    if [ "$DRY" = 1 ]; then
        say "[пробный запуск] скопировал бы профиль в $base/Devices/$NAME"
        return 0
    fi
    COPYFILE_DISABLE=1 tar -C "$ROOT/Profile" -cf - "$NAME" |
        ssh "${SSH_OPTS[@]}" "root@$ip" "mkdir -p '$base/Devices' && tar -xf - -C '$base/Devices'" || return 1
    for f in smk37mpc.ini smk37mpc.lua; do
        local mine theirs
        mine="$(md5 -q "$SRC/$f")"
        theirs="$(ssh "${SSH_OPTS[@]}" "root@$ip" "md5sum '$base/Devices/$NAME/$f'" | cut -d' ' -f1)"
        [ "$mine" = "$theirs" ] || { say "Файл $f записался с ошибкой."; return 1; }
    done
    say "Готово: профиль установлен на прибор, файлы сверены."
}

install_network() {
    rule
    say "Установка в MPC Live, One, X или Force по сети"
    say ""
    say "Заранее на приборе: Preferences -> Enhancements -> включить Enhancements,"
    say "включить Unverified Controller Scripts и сетевой доступ к файлам (SMB)"
    say "с именем и паролем. Прибор и Mac должны быть в одной сети."
    check_source || return 1
    printf '\nIP-адрес прибора (виден в Preferences -> Wi-Fi или Ethernet): '
    read -r ip
    if ! [[ "$ip" =~ ^[0-9A-Za-z.-]+$ ]]; then say "Адрес выглядит неверно."; return 1; fi
    local smb=0 sshp=0
    nc -z -w 4 "$ip" 445 >/dev/null 2>&1 && smb=1
    nc -z -w 4 "$ip" 22 >/dev/null 2>&1 && sshp=1
    if [ $smb = 0 ] && [ $sshp = 0 ]; then
        say "Прибор $ip не отвечает ни по SMB, ни по SSH."
        say "Проверьте адрес, сеть и что сетевой доступ к файлам включён."
        return 1
    fi
    check_version "$ip" || return 1
    if [ $smb = 1 ]; then
        smb_install "$ip" && { reload_note; return 0; }
        [ $sshp = 1 ] || return 1
        printf '\nПопробовать через SSH? [Д/н] '
        read -r a
        case "$a" in н|Н|n|N) return 1 ;; esac
    else
        say "SMB выключен, использую SSH."
    fi
    ssh_install "$ip" && reload_note
}

# -------------------------------------------------------- прошивка клавиатуры

flash_keyboard() {
    rule
    say "Прошивка клавиатуры SMK-37 Pro"
    say ""
    say "  1. Закройте M-VAVE MIDI Suite: с ним прошивка не записывается."
    say "  2. Если клавиатура подключена к MPC Live, сначала выключите Live."
    say "  3. Подключите клавиатуру к этому Mac кабелем USB."
    say "  4. На открывшейся странице следуйте подсказкам. Нужен Chrome или Edge."
    say ""
    say "Рекомендуем сначала сделать копию текущей прошивки (кнопка на странице):"
    say "возврат на заводскую прошивку мы не проверяли."
    if pgrep -fi "MIDI Suite" >/dev/null 2>&1; then
        say ""
        say "ВНИМАНИЕ: M-VAVE MIDI Suite сейчас запущен. Закройте его."
    fi
    local page app
    page="$(ls "$ROOT"/Firmware/*.html 2>/dev/null | head -n 1)"
    if [ -z "$page" ]; then say "Страница прошивки не найдена в папке Firmware."; return 1; fi
    printf '\nОткрыть страницу прошивки? [Д/н] '
    read -r a
    case "$a" in н|Н|n|N) return 0 ;; esac
    for app in "Google Chrome" "Microsoft Edge" "Brave Browser" "Chromium"; do
        if [ -d "/Applications/$app.app" ] || [ -d "$HOME/Applications/$app.app" ]; then
            open -a "$app" "$page" && return 0
        fi
    done
    say "Не нашёл Chrome или Edge. Установите один из них и откройте файл:"
    say "  $page"
    return 1
}

# ----------------------------------------------------------------------- меню

if [ "${1:-}" = "--local-to" ] && [ -n "${2:-}" ]; then
    check_source && copy_profile "$2/$NAME" && say "Профиль скопирован в $2/$NAME"
    exit $?
fi

if [ "${1:-}" = "--check-version" ] && [ -n "${2:-}" ]; then # проверка: только версия
    check_version "$2"
    exit $?
fi

if [ "${1:-}" = "--ssh" ] && [ -n "${2:-}" ]; then # проверка: только SSH
    check_source && ssh_install "$2"
    exit $?
fi

clear 2>/dev/null
while true; do
    rule
    say " SMK37 MPC, версия 1.0"
    say " Установщик для MPC и клавиатуры M-VAVE SMK-37 Pro"
    rule
    say " 1  Установить профиль в MPC на этом Mac"
    say " 2  Установить профиль в MPC Live, One или X по сети"
    say " 3  Прошить клавиатуру SMK-37 Pro"
    say " 4  Удалить профиль с этого Mac"
    say " 5  Выход"
    printf '\nВыберите пункт [1-5]: '
    read -r choice || exit 0
    case "$choice" in
        1) install_local; wait_key ;;
        2) install_network; wait_key ;;
        3) flash_keyboard; wait_key ;;
        4) uninstall_local; wait_key ;;
        5) exit 0 ;;
        *) say "Нужна цифра от 1 до 5." ;;
    esac
done
