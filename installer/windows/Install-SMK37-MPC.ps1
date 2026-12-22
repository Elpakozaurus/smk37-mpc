# SMK37 MPC: установщик профиля для Windows.
# Запускается двойным щелчком по "Install SMK37 MPC.cmd". Ничего не перезапускает
# и не отправляет в интернет.
#
# Для проверки без меню (SMK37_NO_PAUSE=1 отключает вопросы и паузы):
#   -LocalTo ПАПКА      скопировать профиль в папку
#   -Action local       (SMK37_NO_PAUSE=1: без пауз) установить в MPC на этом компьютере (так себя вызывает
#                       повторный запуск с правами администратора)
param(
    [string]$Action = "",
    [string]$LocalTo = ""
)

$ErrorActionPreference = "Stop"
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }

$Here = Split-Path -Parent $PSCommandPath
$Root = Split-Path -Parent $Here
$Name = "SMK37 MPC"
$Src = Join-Path $Root "Profile\$Name"
$Files = @("smk37mpc.ini", "smk37mpc.lua")
$Devices = Join-Path ([Environment]::GetFolderPath("CommonApplicationData")) "Akai\MPC 3\Devices"
$Dry = ($env:SMK37_DRY_RUN -eq "1")
$MinMajor = 3     # профиль рассчитан на MPC OS 3.11 и новее
$MinMinor = 11
$Quiet = ($env:SMK37_NO_PAUSE -eq "1")   # для проверок: без вопросов и пауз

function Say([string]$text = "") { Write-Host $text }
function Wait-Enter([string]$text) { if (-not $Quiet) { Read-Host $text | Out-Null } }
function Rule { Write-Host ""; Write-Host ("-" * 60) }

function Test-Source {
    foreach ($f in $Files) {
        if (-not (Test-Path -LiteralPath (Join-Path $Src $f))) {
            Say "Не найдены файлы профиля в папке:"
            Say "  $Src"
            Say "Распакуйте архив целиком и запустите установщик из его папки Windows."
            return $false
        }
    }
    return $true
}

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Копирует профиль в папку $dest (создаётся при необходимости) и сверяет файлы.
function Copy-Profile([string]$dest) {
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    foreach ($f in $Files) {
        $from = Join-Path $Src $f
        $to = Join-Path $dest $f
        Copy-Item -LiteralPath $from -Destination $to -Force
        if ((Get-FileHash -LiteralPath $from).Hash -ne (Get-FileHash -LiteralPath $to).Hash) {
            throw "Файл $f записался с ошибкой."
        }
    }
}

function Show-ReloadNote {
    Say ""
    Say "Чтобы MPC увидел профиль:"
    Say "  - на компьютере: в MPC меню Tools -> Reload Controller Scripts"
    Say "    (или перезапустите MPC);"
    Say "  - на Live, One, X: сохраните проект и выключите и включите прибор"
    Say "    кнопкой питания. Установщик сам ничего не перезапускает."
}

# ------------------------------------------------------- версия MPC OS

# $true, если версия (например 3.11.0.12) не ниже 3.11 (новее тоже подходит).
function Test-VersionOk([string]$v) {
    if ($v -notmatch '^(\d+)\.(\d+)') { return $false }
    $maj = [int]$Matches[1]; $min = [int]$Matches[2]
    return ($maj -gt $MinMajor) -or ($maj -eq $MinMajor -and $min -ge $MinMinor)
}

# Скрипт передаётся ssh через stdin: так не мешают кавычки Windows.
function Invoke-SshScript([string]$ip, [string]$script, [bool]$batch) {
    $opts = @("-o", "ConnectTimeout=8", "-o", "StrictHostKeyChecking=accept-new")
    if ($batch) { $opts += @("-o", "BatchMode=yes") }
    $out = $script | & ssh.exe @opts "root@$ip" "sh -s" 2>$null
    return ($out | Out-String).Trim()
}

# Версия прибора по SSH без запроса пароля. Пусто, если не вышло.
function Get-DeviceVersion([string]$ip) {
    if ($env:SMK37_FAKE_VERSION) { return $env:SMK37_FAKE_VERSION }
    if (-not (Get-Command ssh.exe -ErrorAction SilentlyContinue)) { return "" }
    $q = [char]39
    $script = 'for f in /usr/bin/MPC /usr/bin/Force /usr/bin/force; do [ -f $f ] && { strings $f | grep -m1 -E ' + $q + '^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+ \([0-9a-f]+\)$' + $q + ' | cut -d' + [char]34 + ' ' + [char]34 + ' -f1; break; }; done #'
    $v = Invoke-SshScript $ip $script $true
    if ($v -match '^\d+\.\d+') { return ($v -split "\s+")[0] }
    return ""
}

function Test-DeviceVersion([string]$ip) {
    $v = Get-DeviceVersion $ip
    if ($v) {
        if (Test-VersionOk $v) {
            Say "Версия на приборе: MPC OS $v. Подходит (нужна 3.11 или новее)."
            return $true
        }
        Say "На приборе MPC OS $v, а профилю нужна 3.11 или новее."
        Say "Обновите прибор (Preferences) и запустите установщик снова."
        return $false
    }
    Say "Версию прибора прочитать не удалось (по SMB её не видно)."
    Say "Посмотрите её на приборе: Preferences, раздел с версией."
    $a = Read-Host "Там 3.11 или новее? [д/Н]"
    if ($a -match '^(д|Д|y|Y)') { return $true }
    Say "Остановился: на версиях ниже 3.11 профиль не поддерживается."
    return $false
}

# ------------------------------------------------------------ этот компьютер

function Install-Local {
    Rule
    Say "Установка в MPC на этом компьютере"
    if (-not (Test-Source)) { return }
    $dest = Join-Path $Devices $Name
    Say "Папка: $dest"
    $akai = Split-Path -Parent (Split-Path -Parent $Devices)
    if (-not (Test-Path -LiteralPath $akai) -and -not (Test-Path -LiteralPath "C:\Program Files\Akai Pro\MPC 3")) {
        Say ""
        Say "MPC 3 на этом компьютере не найден. Установите его, запустите один раз"
        Say "и повторите. Папку для профиля я всё равно создам."
    }
    try {
        Copy-Profile $dest
        Say "Готово: профиль установлен и файлы сверены."
    } catch {
        if (-not (Test-Admin) -and $Action -ne "local") {
            Say "Не хватило прав. Запускаю повторно от имени администратора..."
            $elevated = "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Action local"
            try {
                Start-Process -FilePath "powershell.exe" -ArgumentList $elevated -Verb RunAs -Wait
            } catch {
                Say "Запрос прав администратора отклонён."
            }
            if ((Test-Path -LiteralPath (Join-Path $dest $Files[1]))) {
                Say "Профиль установлен."
            }
        } else {
            Say "Не удалось скопировать профиль: $($_.Exception.Message)"
            return
        }
    }
    Say ""
    Say "Если MPC запущен: Tools -> Reload Controller Scripts. Затем подключите клавиатуру."
}

function Uninstall-Local {
    Rule
    $dest = Join-Path $Devices $Name
    if (-not (Test-Path -LiteralPath $dest)) { Say "Профиль в $dest не найден."; return }
    $a = if ($Quiet) { "y" } else { Read-Host "Удалить папку `"$dest`"? [д/Н]" }
    if ($a -match '^(д|Д|y|Y)') {
        try { Remove-Item -LiteralPath $dest -Recurse -Force; Say "Удалено." }
        catch { Say "Не удалось удалить (возможно, нужны права администратора): $($_.Exception.Message)" }
    } else {
        Say "Оставил как есть."
    }
}

# ------------------------------------------------------------- MPC по сети

function Test-Port([string]$ip, [int]$port) {
    $c = New-Object Net.Sockets.TcpClient
    try {
        $a = $c.BeginConnect($ip, $port, $null, $null)
        if ($a.AsyncWaitHandle.WaitOne(4000) -and $c.Connected) { $c.EndConnect($a); return $true }
        return $false
    } catch { return $false } finally { $c.Close() }
}

function Install-Smb([string]$ip) {
    $user = Read-Host "Имя пользователя SMB [mpc]"
    if (-not $user) { $user = "mpc" }
    $secure = Read-Host "Пароль SMB" -AsSecureString
    $pw = [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure))
    $ipc = '\\' + $ip + '\IPC$'
    Say "Подключаюсь по SMB..."
    & net.exe use $ipc /delete /y 2>&1 | Out-Null
    $out = & net.exe use $ipc "/user:$user" $pw 2>&1
    $code = $LASTEXITCODE
    $pw = $null
    if ($code -ne 0) {
        if (($out | Out-String) -match "1326|password|пароль") {
            Say "Неверное имя или пароль. Их задают в MPC: Preferences -> Enhancements,"
            Say "сетевой доступ к файлам (SMB). Попробуйте ещё раз."
        } elseif (($out | Out-String) -match "1219") {
            Say "Windows уже подключён к этому прибору под другим именем. Выполните в"
            Say "командной строке: net use * /delete   и повторите."
        } else {
            Say "Не удалось подключиться:"
            ($out | Out-String).Trim().Split("`n") | ForEach-Object { Say "  $_" }
        }
        return $false
    }
    try {
        $shares = @()
        foreach ($line in (& net.exe view ('\\' + $ip) 2>&1)) {
            if ("$line" -match '^(.+?)\s{2,}(Disk|Диск)\b') { $shares += $Matches[1].Trim() }
        }
        if ($shares.Count -eq 0) { Say "Не удалось получить список папок прибора."; return $false }
        Say ("Общие папки: " + ($shares -join ", "))
        $found = $null
        $docsName = "MPC Documents"
        foreach ($s in $shares) {
            $unc = '\\' + $ip + '\' + $s
            foreach ($n in @("MPC Documents", "Force Documents")) {
                if (Test-Path -LiteralPath (Join-Path $unc $n)) { $found = $unc; $docsName = $n; break }
            }
            if ($found) { break }
        }
        if (-not $found) {
            Say "Папка `"MPC Documents`" (на Force `"Force Documents`") не найдена ни в одной из общих папок."
            Say "Откройте MPC хотя бы раз, чтобы она создалась, и повторите."
            return $false
        }
        $dest = Join-Path $found "$docsName\Devices\$Name"
        Say "Нашёл: $found\$docsName\Devices"
        if ($Dry) { Say "[пробный запуск] скопировал бы профиль в $dest"; return $true }
        Copy-Profile $dest
        Say "Готово: профиль установлен на прибор, файлы сверены."
        return $true
    } catch {
        Say "Ошибка: $($_.Exception.Message)"
        return $false
    } finally {
        & net.exe use $ipc /delete /y 2>&1 | Out-Null
    }
}

function Invoke-Ssh([string]$ip, [string]$command) {
    & ssh.exe -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new "root@$ip" $command
    return $LASTEXITCODE
}

function Install-Ssh([string]$ip) {
    if (-not (Get-Command ssh.exe -ErrorAction SilentlyContinue)) {
        Say "В этой Windows нет ssh. Включите компонент OpenSSH Client"
        Say "(Параметры -> Приложения -> Дополнительные компоненты)."
        return $false
    }
    Say "Подключаюсь по SSH (если спросит пароль, введите его)..."
    $find = 'for r in /nvme /storage /sdcard /media/*; do for n in "MPC Documents" "Force Documents"; do [ -d "$r/$n" ] && { echo "$r/$n"; break 2; }; done; done #'
    $base = Invoke-SshScript $ip $find $false
    if (-not $base -or $base -match "\s{2,}|:") { $base = $null }
    if (-not $base) { Say "Не нашёл папку `"MPC Documents`" (на Force `"Force Documents`") на приборе."; return $false }
    $dir = "$base/Devices/$Name"
    Say "Нашёл: $base/Devices"
    if ($Dry) { Say "[пробный запуск] скопировал бы профиль в $dir"; return $true }
    if ((Invoke-Ssh $ip "rm -rf /tmp/smk37-install && mkdir -p /tmp/smk37-install '$dir'") -ne 0) { return $false }
    foreach ($f in $Files) {
        & scp.exe -o ConnectTimeout=8 (Join-Path $Src $f) "root@${ip}:/tmp/smk37-install/$f"
        if ($LASTEXITCODE -ne 0) { Say "Не удалось передать $f."; return $false }
    }
    if ((Invoke-Ssh $ip "cp -f /tmp/smk37-install/* '$dir/' && rm -rf /tmp/smk37-install") -ne 0) { return $false }
    foreach ($f in $Files) {
        $mine = (Get-FileHash -LiteralPath (Join-Path $Src $f) -Algorithm MD5).Hash.ToLower()
        $theirs = (& ssh.exe -o ConnectTimeout=8 "root@$ip" "md5sum '$dir/$f'") -split ' ' | Select-Object -First 1
        if ($mine -ne $theirs) { Say "Файл $f записался с ошибкой."; return $false }
    }
    Say "Готово: профиль установлен на прибор, файлы сверены."
    return $true
}

function Install-Network {
    Rule
    Say "Установка в MPC Live, One, X или Force по сети"
    Say ""
    Say "Заранее на приборе: Preferences -> Enhancements -> включить Enhancements,"
    Say "включить Unverified Controller Scripts и сетевой доступ к файлам (SMB)"
    Say "с именем и паролем. Прибор и компьютер должны быть в одной сети."
    if (-not (Test-Source)) { return }
    Say ""
    $ip = (Read-Host "IP-адрес прибора (виден в Preferences -> Wi-Fi или Ethernet)").Trim()
    if ($ip -notmatch '^[0-9A-Za-z.-]+$') { Say "Адрес выглядит неверно."; return }
    $smb = Test-Port $ip 445
    $ssh = Test-Port $ip 22
    if (-not $smb -and -not $ssh) {
        Say "Прибор $ip не отвечает ни по SMB, ни по SSH."
        Say "Проверьте адрес, сеть и что сетевой доступ к файлам включён."
        return
    }
    if (-not (Test-DeviceVersion $ip)) { return }
    if ($smb) {
        if (Install-Smb $ip) { Show-ReloadNote; return }
        if (-not $ssh) { return }
        $a = Read-Host "Попробовать через SSH? [Д/н]"
        if ($a -match '^(н|Н|n|N)') { return }
    } else {
        Say "SMB выключен, использую SSH."
    }
    if (Install-Ssh $ip) { Show-ReloadNote }
}

# -------------------------------------------------------- прошивка клавиатуры

function Start-Flasher {
    Rule
    Say "Прошивка клавиатуры SMK-37 Pro"
    Say ""
    Say "  1. Закройте M-VAVE MIDI Suite: с ним прошивка не записывается."
    Say "  2. Если клавиатура подключена к MPC Live, сначала выключите Live."
    Say "  3. Подключите клавиатуру к этому компьютеру кабелем USB."
    Say "  4. На открывшейся странице следуйте подсказкам. Нужен Edge или Chrome."
    Say ""
    Say "Рекомендуем сначала сделать копию текущей прошивки (кнопка на странице):"
    Say "возврат на заводскую прошивку мы не проверяли."
    if (Get-Process | Where-Object { $_.ProcessName -match 'MIDI.?Suite' }) {
        Say ""
        Say "ВНИМАНИЕ: M-VAVE MIDI Suite сейчас запущен. Закройте его."
    }
    $page = Get-ChildItem -LiteralPath (Join-Path $Root "Firmware") -Filter *.html -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $page) { Say "Страница прошивки не найдена в папке Firmware."; return }
    $a = Read-Host "`nОткрыть страницу прошивки? [Д/н]"
    if ($a -match '^(н|Н|n|N)') { return }
    foreach ($browser in @("msedge.exe", "chrome.exe")) {
        try {
            Start-Process -FilePath $browser -ArgumentList "`"$($page.FullName)`""
            return
        } catch { }
    }
    Say "Не нашёл Edge или Chrome. Установите один из них и откройте файл:"
    Say "  $($page.FullName)"
}

# ----------------------------------------------------------------------- меню

if ($LocalTo) {
    if (Test-Source) { Copy-Profile (Join-Path $LocalTo $Name); Say "Профиль скопирован в $LocalTo\$Name" }
    exit 0
}
if ($Action -eq "local") {
    Install-Local
    Wait-Enter "`nНажмите Enter, чтобы закрыть"
    exit 0
}
if ($Action -eq "uninstall") {
    Uninstall-Local
    exit 0
}

while ($true) {
    Rule
    Say " SMK37 MPC, версия 1.0"
    Say " Установщик для MPC и клавиатуры M-VAVE SMK-37 Pro"
    Rule
    Say " 1  Установить профиль в MPC на этом компьютере"
    Say " 2  Установить профиль в MPC Live, One или X по сети"
    Say " 3  Прошить клавиатуру SMK-37 Pro"
    Say " 4  Удалить профиль с этого компьютера"
    Say " 5  Выход"
    $choice = Read-Host "`nВыберите пункт [1-5]"
    switch ($choice) {
        "1" { Install-Local;   Wait-Enter "`nНажмите Enter, чтобы вернуться в меню" }
        "2" { Install-Network; Wait-Enter "`nНажмите Enter, чтобы вернуться в меню" }
        "3" { Start-Flasher;   Wait-Enter "`nНажмите Enter, чтобы вернуться в меню" }
        "4" { Uninstall-Local; Wait-Enter "`nНажмите Enter, чтобы вернуться в меню" }
        "5" { exit 0 }
        default { Say "Нужна цифра от 1 до 5." }
    }
}
