# =============================================================================
#  Ghost Engine MPV Setup
# =============================================================================
#  Installs mpv with the Ghost Engine configuration: audio-only playlists that
#  switch themselves, and Discord Rich Presence that shows what you are
#  playing.
#
#  This script ships no binaries. mpv, yt-dlp and node are downloaded from the
#  projects that publish them, and yt-dlp is checked against the SHA-256 sum it
#  publishes alongside the release. Nobody has to take our word for what is in
#  an .exe we handed them. The one program of our own, the Ghost Engine app,
#  is built by GitHub from this repository's source when a version is tagged
#  (.github/workflows/release.yml, its log public) and checked against the
#  SHA-256 GitHub records for the file.
#
#  Nothing beyond Windows itself is required: `curl`/`Invoke-WebRequest` to
#  download, `tar.exe` (bsdtar, shipped since Windows 10 1803) to unpack the
#  .7z mpv is released as, and `Get-FileHash` to verify. Measured, not assumed:
#  bsdtar 3.8.4 unpacks shinchiro's mpv archive with exit code 0. Older
#  Windows 10 builds ship a tar without LZMA; there 7-Zip's 7zr.exe is
#  fetched (pinned version and SHA-256) to unpack it instead.
#
#  Undo it with uninstall.bat.
# =============================================================================
[CmdletBinding()]
param(
    [string]$InstallDir = "$env:LOCALAPPDATA\Programs\Ghost Engine",
    [switch]$SkipNode,
    [switch]$SkipRichPresence,
    [switch]$SkipApp,
    [switch]$NoDesktopShortcut,
    # A GhostEngine-win64.zip on disk instead of the release's: for trying a
    # build before its release is published (a draft's files need a login).
    [string]$AppZip,
    [switch]$Unattended,
    # Says what would be installed where, and stops there: for trying the
    # screen (.github/scripts/try-setup-screen.ps1).
    [switch]$PlanOnly
)

$ErrorActionPreference = "Stop"
# Invoke-WebRequest renders a progress bar per chunk on Windows PowerShell,
# which turns a 30 MB download into a multi-minute one. Silencing it is the
# single biggest speed difference in this script.
$ProgressPreference = "SilentlyContinue"

$MPV_RELEASES  = "https://api.github.com/repos/shinchiro/mpv-winbuild-cmake/releases?per_page=1"
$YTDLP_RELEASE = "https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest"
$APP_RELEASES  = "https://api.github.com/repos/TheTakanosu/Ghost-Engine/releases?per_page=20"
$NODE_INDEX    = "https://nodejs.org/dist/index.json"
$DISCORD       = "https://discord.gg/w6cR8JU3qP"

# In the app's language, else Windows' (GHOST_LANG: for trying it).
$Turkish = $(
    $said = $env:GHOST_LANG
    if (-not $said) { $said = try { (Get-ItemProperty "HKCU:\Software\TheTakanosu\Ghost Engine\look" -ErrorAction Stop).language } catch { "" } }
    if (-not $said) { $said = (Get-UICulture).TwoLetterISOLanguageName }
    $said -eq "tr"
)
function L([string]$English, [string]$InTurkish) { if ($Turkish) { $InTurkish } else { $English } }
if ($Turkish) { try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false } catch { } }

function Say([string]$Text, [string]$Colour = "Gray") { Write-Host "  $Text" -ForegroundColor $Colour }
function Rule([string]$Mark = "-", [string]$Colour = "DarkGray") { Write-Host ("  " + $Mark * 68) -ForegroundColor $Colour }
function Title([string]$Text, [string]$Colour) { Write-Host ""; Rule "=" $Colour; Write-Host "   $Text" -ForegroundColor $Colour; Rule "=" $Colour }
function Step([string]$Text) { Write-Host ""; Rule; Write-Host "   $Text" -ForegroundColor Cyan; Rule }
function Read-Answer { Write-Host "   > " -ForegroundColor Cyan -NoNewline; Read-Host }
# A screen of its own for each answer, where there is a screen.
function Clear-Screen { if (-not [Console]::IsOutputRedirected) { Clear-Host } }
function Ask([string]$Question, [bool]$Default = $true) {
    if ($Unattended) { return $Default }
    $hint = if ($Default) { L "[Y/n]" "[E/h]" } else { L "[y/N]" "[e/H]" }
    $answer = Read-Host "  $Question $hint"
    if ([string]::IsNullOrWhiteSpace($answer)) { return $Default }
    return $answer -match '^(y|e|yes|evet)$'
}

# yt-dlp refuses node older than 22 (MIN_SUPPORTED_VERSION in its
# _jsruntime.py). Anything at or above that is left alone: node keeps old code
# working, so a newer one is not worth 100 MB, and an older one is the risk.
$MIN_NODE = 22

# Where things go under the install's folder (1.9.1; app/src/places.h). One
# from before has all of it in one place and gets it so again: the app puts
# it in order itself when it opens (app/src/mover.cpp).
function In-Dir([string]$Dir, [string]$Folder) {
    if ((Test-Path -LiteralPath (Join-Path $Dir "mpv.exe")) -or (Test-Path -LiteralPath (Join-Path $Dir "GhostEngine.exe"))) { return $Dir }
    return Join-Path $Dir $Folder
}

function Find-Node([string]$Dir) {
    foreach ($path in @((Join-Path (In-Dir $Dir "tools\node") "node.exe"),
                        (Get-Command node.exe -ErrorAction SilentlyContinue).Source)) {
        if (-not $path -or -not (Test-Path $path)) { continue }
        try { $v = & $path --version 2>$null } catch { continue }
        if ($LASTEXITCODE -eq 0 -and "$v" -match '^v(\d+)\.') {
            return [pscustomobject]@{ Path = $path; Version = "$v"; Major = [int]$Matches[1] }
        }
    }
    return $null
}

# The newest LTS line rather than the newest release: LTS is the one node
# itself calls stable. Checked against the SHA-256 node publishes with it.
function Install-Node([string]$Target, [string]$Temp) {
    # Optional, so a failure here is said and setup goes on: nodejs.org not
    # resolving stopped the whole install before (Windows Sandbox, 1.5.0
    # test), leaving mpv and yt-dlp without the Ghost layer or the app.
    try {
        Install-NodeFrom $Target $Temp
    } catch {
        Say (L "node was not installed: $($_.Exception.Message)" "node kurulamadı: $($_.Exception.Message)") "Yellow"
        Say (L "Everything else works without it; run install.bat again later to add it." "Geri kalan her şey onsuz çalışır; eklemek için sonra install.bat'ı yeniden çalıştır.") "Yellow"
    }
}

function Install-NodeFrom([string]$Target, [string]$Temp) {
    $index = Invoke-RestMethod -Uri $NODE_INDEX -UseBasicParsing
    $lts = @($index | Where-Object { $_.lts })[0].version
    $base = "https://nodejs.org/dist/$lts"
    $file = Join-Path $Temp "node.exe"
    Fetch "$base/win-x64/node.exe" $file "node $lts (LTS)"
    $sums = Invoke-WebRequest -Uri "$base/SHASUMS256.txt" -UseBasicParsing
    $expected = (("$($sums.Content)" -split "`n") | Where-Object { $_ -match '\swin-x64/node\.exe\s*$' } |
                 Select-Object -First 1) -split '\s+' | Select-Object -First 1
    $actual = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
    if (-not $expected -or $actual -ne $expected.ToLower()) {
        Say (L "node.exe does not match its published checksum - not installed." "node.exe yayınlanan sağlamasıyla tutmadı - kurulmadı.") "Red"
        return
    }
    Say (L "checksum verified" "sağlama doğrulandı") "Green"
    Copy-Item $file $Target -Force
    Say (L "node installed" "node kuruldu") "Green"
}

function Get-Json([string]$Url) {
    $headers = @{
        "Accept"     = "application/vnd.github+json"
        "User-Agent" = "Ghost-Engine-MPV-Setup"
    }
    # Only the release run's test install sets this: a build machine shares
    # its address, and GitHub's 60 nameless questions an hour were used up
    # (1.8.4). Nobody else needs a token.
    if ($env:GHOST_CI_TOKEN -and $Url -like "https://api.github.com/*") {
        $headers["Authorization"] = "Bearer $env:GHOST_CI_TOKEN"
    }
    Invoke-RestMethod -Uri $Url -Headers $headers
}

# A release file, by its usual link and, when that fails, through GitHub's
# API. The usual link went 504 (Gateway Timeout) on every try for
# GhostEngine-win64.zip on 2026-11-05 while the API handed out the same file.
function Save-Asset($Asset, [string]$To) {
    # node and 7zr come by plain link, not as a GitHub release file:
    # handed a string, $Asset.browser_download_url was empty and every one of
    # those downloads failed ("Uri is null"), which stopped setup at node on
    # a PC without it (1.4.0, found in Windows Sandbox for 1.5.0).
    if ($Asset -is [string]) {
        Invoke-WebRequest -Uri $Asset -OutFile $To -UseBasicParsing
        return
    }
    try {
        Invoke-WebRequest -Uri $Asset.browser_download_url -OutFile $To -UseBasicParsing
    } catch {
        if (-not $Asset.url) { throw }
        Invoke-WebRequest -Uri $Asset.url -OutFile $To -UseBasicParsing -Headers @{
            "Accept"     = "application/octet-stream"
            "User-Agent" = "Ghost-Engine-MPV-Setup"
        }
    }
}

function Fetch($Asset, [string]$Path, [string]$Label) {
    Say (L "downloading $Label ..." "$Label indiriliyor ...")
    Save-Asset $Asset $Path
    $mb = [math]::Round((Get-Item $Path).Length / 1MB, 1)
    Say "  $mb MB" "DarkGray"
}

# mpv is released as .7z (LZMA). The tar.exe in Windows 11 unpacks it, but the
# one in older Windows 10 builds says "LZMA codec is unsupported" (a friend's
# PC, 1.3.2). Then 7-Zip's own console 7zr.exe does it: a 7-Zip that is
# already installed, or 7zr.exe from 7-Zip's GitHub release, pinned to one
# version and its SHA-256 so what runs is exactly the file that was checked.
$SEVENZR_URL    = "https://github.com/ip7z/7zip/releases/download/26.05/7zr.exe"
$SEVENZR_SHA256 = "9bf582b894dfa665f852d7e9112b02290a1c303c2d95a21fcdc41ffcb03143b7"

function Expand-7z([string]$Archive, [string]$To, [string]$Temp) {
    & $tar -xf $Archive -C $To
    if ($LASTEXITCODE -eq 0) { return }
    Say (L "(the tar error above is expected on older Windows 10) unpacking with 7-Zip instead" "(yukarıdaki tar hatası eski Windows 10'da olağan) bunun yerine 7-Zip ile açılıyor") "DarkGray"
    Get-ChildItem $To -Force | Remove-Item -Recurse -Force
    $seven = @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $seven) {
        $seven = Join-Path $Temp "7zr.exe"
        Fetch $SEVENZR_URL $seven "7zr.exe (7-Zip)"
        $actual = (Get-FileHash $seven -Algorithm SHA256).Hash.ToLower()
        if ($actual -ne $SEVENZR_SHA256) { throw "7zr.exe does not match its pinned checksum (got $actual)." }
        Say (L "checksum verified" "sağlama doğrulandı") "Green"
    }
    & $seven x -y "-o$To" $Archive | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "7-Zip could not unpack $(Split-Path $Archive -Leaf)." }
}

# The app is built by GitHub from this repository's source when a version is
# tagged (.github/workflows/release.yml) and attached to that release; the
# zip is checked against the SHA-256 GitHub records for it. The release this
# setup came from is the one installed, so the app and the scripts match.
function Install-App([string]$Dir, [string]$Temp, [string]$Version) {
    if ($AppZip) {
        $zip = $AppZip
        Say (L "from $AppZip (not checked: a local file you chose)" "$AppZip dosyasından (denetlenmedi: senin seçtiğin yerel dosya)") "Yellow"
    } else {
        # Stored first: Windows PowerShell hands a JSON array down a pipeline
        # as one object, and every release was filtered out together - the
        # app was never installed ("No release has GhostEngine-win64.zip").
        $all = Get-Json $APP_RELEASES
        $releases = @($all | Where-Object { -not $_.draft })
        $release = $releases | Where-Object { ($_.tag_name -replace '^v', '') -eq $Version } | Select-Object -First 1
        if (-not $release) { $release = $releases | Where-Object { -not $_.prerelease } | Select-Object -First 1 }
        $asset = if ($release) { $release.assets | Where-Object { $_.name -eq "GhostEngine-win64.zip" } | Select-Object -First 1 }
        if (-not $asset) { throw "No release has GhostEngine-win64.zip yet." }

        Say (L "release $($release.tag_name)" "sürüm $($release.tag_name)") "DarkGray"
        $zip = Join-Path $Temp $asset.name
        Fetch $asset $zip "the app"
        $expected = "$($asset.digest)" -replace '^sha256:', ''
        $actual = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
        if (-not $expected -or $actual -ne $expected.ToLower()) {
            throw "GhostEngine-win64.zip does not match the checksum GitHub recorded.`n       expected $expected`n       got      $actual"
        }
        Say (L "checksum verified against GitHub's SHA-256" "GitHub'ın SHA-256 sağlamasıyla doğrulandı") "Green"
    }

    $unpacked = Join-Path $Temp "app"
    Expand-Archive $zip $unpacked -Force
    if (-not (Test-Path (Join-Path $unpacked "GhostEngine.exe"))) { throw "the zip has no GhostEngine.exe" }
    $Dir = In-Dir $Dir "app"
    New-Item -ItemType Directory -Force $Dir | Out-Null
    Copy-Item (Join-Path $unpacked "*") $Dir -Recurse -Force
    Say (L "app installed" "uygulama kuruldu") "Green"

    $exe = Join-Path $Dir "GhostEngine.exe"
    $shell = New-Object -ComObject WScript.Shell
    $places = @([Environment]::GetFolderPath("Programs"))
    if ($plan.Desktop) { $places += [Environment]::GetFolderPath("Desktop") }
    foreach ($place in $places) {
        $link = $shell.CreateShortcut((Join-Path $place "Ghost Engine.lnk"))
        $link.TargetPath = $exe
        $link.WorkingDirectory = $Dir
        $link.Save()
    }
    Say (L "shortcut in the Start menu$(if ($places.Count -gt 1) { ' and on the desktop' })" "kısayol Başlat menüsünde$(if ($places.Count -gt 1) { ' ve masaüstünde' })") "DarkGray"
}

# -- where ---------------------------------------------------------------------
# What is needed there, with room to work in: mpv, node, yt-dlp and the app
# came to 355 MB (1.8.7).
$NEEDED_MB = 600

# A folder is Ghost Engine's when setup has worked in it, also one that was
# stopped half way. Uninstalling deletes the whole folder, so setup never
# goes into one that holds somebody's own files.
$MARKER = ".ghost-engine"
function Test-OurFolder([string]$Dir) {
    foreach ($name in $MARKER, "app\GhostEngine.exe", "player\scripts\ghost.lua", "GhostEngine.exe", "scripts\ghost.lua", "ghost_rpc.py") {
        if (Test-Path -LiteralPath (Join-Path $Dir $name)) { return $true }
    }
    return $false
}

# Where it is installed already, by the Start menu shortcut setup made: run
# again, setup must not put a second copy elsewhere.
function Find-Installed {
    try {
        $link = Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk"
        if (-not (Test-Path -LiteralPath $link)) { return $null }
        $exe = (New-Object -ComObject WScript.Shell).CreateShortcut($link).TargetPath
        if ($exe -and (Split-Path $exe -Leaf) -eq "GhostEngine.exe" -and (Test-Path -LiteralPath $exe)) {
            $dir = Split-Path $exe -Parent
            if ((Split-Path $dir -Leaf) -eq "app" -and (Test-Path -LiteralPath (Join-Path $dir "..\player"))) { $dir = Split-Path $dir -Parent }
            return $dir
        }
    } catch { }
    return $null
}

function Get-Drives {
    @([System.IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.DriveType -in "Fixed", "Removable" })
}

function Format-Room([long]$Bytes) {
    if ($Bytes -ge 1GB) { return (L "{0:N0} GB free" "{0:N0} GB boş") -f [math]::Floor($Bytes / 1GB) }
    return (L "{0:N0} MB free" "{0:N0} MB boş") -f [math]::Floor($Bytes / 1MB)
}

# What was typed, as a full path, or why it can't be used. Nothing is left
# behind by looking. Before this a wrong drive, a bad letter or Program Files
# ended setup, and "games" or "C:mpvx" went into whatever folder was current.
function Resolve-Place([string]$Typed) {
    $no = { param($why) [pscustomobject]@{ Path = $null; Problem = $why; Instead = $null } }
    $text = [Environment]::ExpandEnvironmentVariables($Typed.Trim().Trim('"').Trim()) -replace '/', '\'
    if ($text -match '^([A-Za-z]):?\\*$') { $text = "$($Matches[1].ToUpper()):\Ghost Engine" }   # a drive on its own
    if ($text -match '^\\\\') { return & $no (L "A network folder won't do: pick one on a drive of this PC." "Ağ klasörü olmaz: bu bilgisayarın bir diskinde klasör seç.") }
    if ($text -notmatch '^[A-Za-z]:\\') { return & $no (L "Type the whole path with its drive, such as D:\mpv, or just the drive's letter." "Yolun tamamını diskiyle yaz, örneğin D:\Ghost Engine, ya da yalnız disk harfini.") }
    if ($text.Substring(2) -match '[<>:"|?*\x00-\x1f]') { return & $no (L "A folder's name can't have any of  < > : `" | ? *  in it." "Klasör adında  < > : `" | ? *  olamaz.") }
    foreach ($part in $text.Substring(3).Split('\')) {
        if ($part -match '^(con|prn|aux|nul|com\d|lpt\d)(\.|$)') { return & $no (L "Windows keeps the name `"$part`" for itself." "Windows `"$part`" adını kendine ayırıyor.") }
    }
    try { $path = [System.IO.Path]::GetFullPath($text).TrimEnd('\') } catch { return & $no (L "Windows does not take that as a path." "Windows bunu yol olarak kabul etmiyor.") }
    if ($path.Length -gt 150) { return & $no (L "That path is too long: Windows has trouble with what goes under it." "Bu yol çok uzun: Windows altına girecek dosyalarda zorlanır.") }

    $letter = $path.Substring(0, 1).ToUpper()
    $drive = Get-Drives | Where-Object { $_.Name[0] -eq $letter } | Select-Object -First 1
    if (-not $drive) {
        return & $no (L "There is no drive $($letter): to install to. This PC has $((Get-Drives | ForEach-Object { $_.Name.Substring(0, 2) }) -join ', ')." "Kurulacak bir $($letter): diski yok. Bu bilgisayardaki diskler: $((Get-Drives | ForEach-Object { $_.Name.Substring(0, 2) }) -join ', ').")
    }
    # Setup and every later update work without an administrator.
    foreach ($closed in $env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:ProgramW6432, $env:SystemRoot) {
        if ($closed -and "$path\" -like "$($closed.TrimEnd('\'))\*") {
            return & $no (L "Windows guards $closed and would ask for an administrator at every update. Pick a folder outside it." "Windows $closed klasörünü koruyor ve her güncellemede yönetici izni isterdi. Dışında bir klasör seç.")
        }
    }
    if (Test-Path -LiteralPath $path -PathType Leaf) { return & $no (L "$path is a file, not a folder." "$path bir dosya, klasör değil.") }

    $there = Test-Path -LiteralPath $path
    if ($there -and -not (Test-OurFolder $path) -and @(Get-ChildItem -LiteralPath $path -Force -ErrorAction SilentlyContinue).Count) {
        $other = if (Test-Path -LiteralPath (Join-Path $path "mpv.exe")) { "$path-ghost" } else { "$path\Ghost Engine" }
        return [pscustomobject]@{ Path = $null; Instead = $other
            Problem = (L "$path has files in it that are not Ghost Engine's. It gets a folder of its own, as uninstalling removes the whole folder." "$path içinde Ghost Engine'e ait olmayan dosyalar var. Kaldırma bütün klasörü sildiği için ona ayrı bir klasör açılır.") }
    }
    if (-not ($there -and (Test-OurFolder $path)) -and $drive.AvailableFreeSpace -lt $NEEDED_MB * 1MB) {
        return & $no (L "Drive $($letter): has $(Format-Room $drive.AvailableFreeSpace); about $NEEDED_MB MB is needed." "$($letter): diskinde $(Format-Room $drive.AvailableFreeSpace); yaklaşık $NEEDED_MB MB gerekiyor.")
    }

    # Can a file be made there? Tried, and what was made for it taken away.
    $made = New-Object System.Collections.Generic.List[string]
    try {
        $step = $path
        while (-not (Test-Path -LiteralPath $step)) { $made.Add($step); $step = Split-Path $step -Parent }
        [System.IO.Directory]::CreateDirectory($path) | Out-Null
        $probe = Join-Path $path ("ghost-" + [guid]::NewGuid().ToString("N") + ".tmp")
        [System.IO.File]::WriteAllText($probe, "")
        [System.IO.File]::Delete($probe)
    } catch {
        return & $no (L "Windows does not let you write to $path. Pick another folder." "Windows $path içine yazmana izin vermiyor. Başka bir klasör seç.")
    } finally {
        foreach ($dir in $made) { try { [System.IO.Directory]::Delete($dir) } catch { } }   # only empty ones go
    }
    return [pscustomobject]@{ Path = $path; Problem = $null; Instead = $null }
}

# Asks until there is a folder that will do; Enter keeps the one shown.
function Read-Place([string]$Now) {
    Write-Host ""
    Say (L "Drives on this PC:" "Bu bilgisayardaki diskler:") "Cyan"
    foreach ($d in Get-Drives) {
        $name = if ($d.VolumeLabel) { "  $($d.VolumeLabel)" } else { "" }
        Say ("  {0}  {1}{2}" -f $d.Name.Substring(0, 2), (Format-Room $d.AvailableFreeSpace), $name)
    }
    Say (L "A letter is enough (D is D:\mpv), or type a whole path." "Harf yeter (D, D:\Ghost Engine demek) ya da yolun tamamını yaz.") "DarkGray"
    $offer = $Now
    while ($true) {
        $typed = Read-Host (L "  Install where? [$offer]" "  Nereye kurulsun? [$offer]")
        if ([string]::IsNullOrWhiteSpace($typed)) { $typed = $offer }
        $place = Resolve-Place $typed
        if ($place.Path) { return $place.Path }
        Say $place.Problem "Yellow"
        if ($place.Instead) { $offer = $place.Instead }
    }
}

# -- the one screen --------------------------------------------------------------
function Show-Plan($Plan) {
    $item = { param($name, $what) Write-Host ("   {0}. " -f $script:n) -ForegroundColor Magenta -NoNewline
              Write-Host ("{0,-14}" -f $name) -ForegroundColor White -NoNewline; Write-Host $what -ForegroundColor Gray }
    $more = { param($what) Write-Host ((" " * 20) + $what) -ForegroundColor DarkGray }
    $side = { param($name, $what, $colour) Write-Host ("   {0,-17}" -f $name) -ForegroundColor White -NoNewline
              Write-Host $what -ForegroundColor $colour -NoNewline }
    Title "Ghost Engine $VERSION" "Magenta"
    Write-Host ""
    $script:n = 1; & $item "Ghost Engine" (L "the app: your library, lyrics and videos" "uygulama: kitaplığın, sözler ve videolar")
    $script:n++;   & $item "mpv" (L "the player under it" "altındaki oynatıcı")
    $script:n++;   & $item "yt-dlp" (L "opens what is on YouTube" "YouTube'dakini açar")
    if (-not $SkipNode) {
        $script:n++; & $item "node" (L "yt-dlp needs it" "yt-dlp'ye gerekli")
        & $more $(if ($Plan.Node) { (L "you have $($Plan.Node), so that one is used" "sende $($Plan.Node) var, o kullanılır") } else { (L "kept in Ghost Engine's own folder" "Ghost Engine'in kendi klasöründe durur") })
    }
    if ($Plan.Discord) {
        $script:n++; & $item (L "Discord card" "Discord kartı") (L "shows what you play on your Discord profile" "çaldığını Discord profilinde gösterir")
        & $more (L "turn it off any time in Settings > Discord" "Ayarlar > Discord'dan istediğin an kapat")
    }
    Write-Host ""
    $drive = Get-Drives | Where-Object { $_.Name[0] -eq $Plan.Dir[0] } | Select-Object -First 1
    & $side (L "Folder" "Klasör") $Plan.Dir "Green"
    Write-Host "   $(if ($Plan.Again) { L "over the one that is there" "var olanın üzerine" } elseif ($drive) { Format-Room $drive.AvailableFreeSpace })" -ForegroundColor DarkGray
    & $side (L "Shortcuts" "Kısayollar") $(if ($Plan.Desktop) { (L "Start menu and desktop" "Başlat menüsü ve masaüstü") } else { L "Start menu" "Başlat menüsü" }) "Gray"
    Write-Host ""
    if (-not $Plan.Discord) { & $side (L "Discord card" "Discord kartı") (L "no" "yok") "Gray"; Write-Host "" }
    Write-Host ""
    Write-Host (L "   These are about to be downloaded and installed. Are you sure?" "   Bunlar indirilip kurulacak. Emin misin?") -ForegroundColor Yellow
    Write-Host ""
    Rule
    $key = { param($name, $what) Write-Host ("   {0,-8}" -f $name) -ForegroundColor Cyan -NoNewline; Write-Host $what -ForegroundColor Gray }
    & $key "Enter" (L "yes, install" "evet, kur")
    & $key "C" (L "customise: folder or drive, Discord card, desktop shortcut" "özelleştir: klasör ya da disk, Discord kartı, masaüstü kısayolu")
    & $key "Q" (L "quit, nothing is installed" "çık, hiçbir şey kurulmaz")
    Rule
    Write-Host (L "   No administrator rights needed. uninstall.bat undoes it." "   Yönetici izni gerekmez. uninstall.bat geri alır.") -ForegroundColor DarkGray
}

function Edit-Plan($Plan) {
    $row = { param($n, $name, $what) Write-Host "   $n. " -ForegroundColor Magenta -NoNewline
             Write-Host ("{0,-20}" -f $name) -ForegroundColor White -NoNewline; Write-Host $what -ForegroundColor Green }
    $wrong = $false
    while ($true) {
        Clear-Screen
        Title (L "Customise" "Özelleştir") "Magenta"
        Write-Host ""
        & $row 1 (L "Folder" "Klasör") $Plan.Dir
        & $row 2 (L "Discord card" "Discord kartı") $(if ($Plan.Discord) { L "yes" "evet" } else { L "no" "hayır" })
        & $row 3 (L "Desktop shortcut" "Masaüstü kısayolu") $(if ($Plan.Desktop) { L "yes" "evet" } else { L "no" "hayır" })
        Write-Host ""
        Rule
        Write-Host (L "   A number changes that line. Enter when it is right." "   Numara o satırı değiştirir. Doğruysa Enter.") -ForegroundColor Gray
        Rule
        if ($wrong) { Say (L " 1, 2, 3 or Enter." " 1, 2, 3 ya da Enter.") "Yellow" }
        $wrong = $false
        $pick = "$(Read-Answer)".Trim()
        switch ($pick) {
            ""  { return }
            "1" { $Plan.Dir = Read-Place $Plan.Dir; $Plan.Again = Test-OurFolder $Plan.Dir }
            "2" { $Plan.Discord = -not $Plan.Discord }
            "3" { $Plan.Desktop = -not $Plan.Desktop }
            default { $wrong = $true }
        }
    }
}

# What is open from that folder locks its files. Asked before anything is
# downloaded, not half way through it.
function Close-Open([string]$Dir) {
    $open = @(Get-Process GhostEngine, mpv, yt-dlp -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path -like "$([WildcardPattern]::Escape($Dir))\*" })
    if (-not $open.Count) { return $true }
    if (-not (Ask (L "Ghost Engine is open. Close it to install?" "Ghost Engine açık. Kurmak için kapatılsın mı?") $true)) { return $false }
    $open | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 1
    return $true
}

# -- what we need from Windows ------------------------------------------------
$tar = Join-Path $env:SystemRoot "System32\tar.exe"
if (-not (Test-Path $tar)) {
    Say (L "This needs tar.exe, which Windows has shipped since Windows 10 1803." "Bunun için tar.exe gerekiyor; Windows 10 1803'ten beri Windows'la gelir.") "Red"
    Say (L "On an older Windows, install 7-Zip and unpack mpv by hand instead." "Daha eski Windows'ta 7-Zip kurup mpv'yi elle aç.") "Red"
    exit 1
}

# This script lives in lib/ so that the folder people unpack has two
# things in it they might click and both are .bat files. The payload is
# one level up.
$root = Split-Path $PSScriptRoot -Parent
$payload = Join-Path $root "mpv"
if (-not (Test-Path (Join-Path $payload "mpv.conf"))) {
    Say (L "Could not find the mpv folder next to this script." "Bu betiğin yanında mpv klasörü bulunamadı.") "Red"
    Say (L "Unpack the whole release zip and run install.bat from inside it." "Zip'in tamamını çıkar ve install.bat'ı onun içinden çalıştır.") "Red"
    exit 1
}

$VERSION = (Get-Content (Join-Path $payload "VERSION") -Raw).Trim()

# Windows 11's Smart App Control lets only signed programs run; the app, mpv
# and yt-dlp are not, so with it on the install works but the app may not even
# open (a friend's PC, 2026-12-19) and nothing plays, and Windows has no
# per-file exception (issue #8). Said before anything is
# downloaded, and the choice is the user's.
$sacState = try { (Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy" -ErrorAction Stop).VerifiedAndReputablePolicyState } catch { 0 }
if ($sacState -eq 1) {
    Write-Host ""
    Say (L "Smart App Control is on in Windows Security." "Windows Güvenliği'nde Akıllı Uygulama Denetimi açık.") "Yellow"
    Say (L "It only lets signed programs run, and Ghost Engine, mpv and yt-dlp are" "Yalnız imzalı programları çalıştırır; Ghost Engine, mpv ve yt-dlp imzalı") "Yellow"
    Say (L "not signed: while it is on, the app may not open and nothing will play." "değil: açıkken uygulama açılmayabilir ve hiçbir şey çalmaz.") "Yellow"
    Say (L "Turning it off is in Windows Security > App & browser control, but on" "Kapatmak için: Windows Güvenliği > Uygulama ve tarayıcı denetimi. Ama") "Yellow"
    Say (L "many Windows versions it can't be turned back on without a reset." "birçok Windows sürümünde sıfırlamadan yeniden açılamaz.") "Yellow"
    if (-not (Ask (L "Install anyway?" "Yine de kurulsun mu?") $true)) { exit 0 }
}

if (-not $PSBoundParameters.ContainsKey("InstallDir")) {
    $found = Find-Installed
    if ($found) { $InstallDir = $found }
}
$haveNode = Find-Node $InstallDir
# The app's own switches (Settings > Discord). "no" on this screen turns them
# off: the app shows the card by itself.
$CARD_KEY = "HKCU:\Software\TheTakanosu\Ghost Engine\presence"
$cardWas = $true
try {
    $kept = Get-ItemProperty $CARD_KEY -ErrorAction Stop
    $cardWas = -not ("$($kept.songs)" -eq "false" -and "$($kept.videos)" -eq "false")
} catch { }
$plan = [pscustomobject]@{
    Dir     = $InstallDir
    Again   = Test-OurFolder $InstallDir
    Discord = (-not $SkipRichPresence) -and $cardWas
    Desktop = -not $NoDesktopShortcut
    Node    = $(if ($haveNode -and $haveNode.Major -ge $MIN_NODE) { $haveNode.Version })
}

$place = Resolve-Place $plan.Dir
if ($Unattended) {
    if (-not $place.Path) { Say $place.Problem "Red"; exit 1 }
    $plan.Dir = $place.Path
} else {
    # The usual folder may not do: somebody's own files, a full drive. The next
    # best is shown, and said; only without one is it asked.
    if (-not $place.Path) {
        Write-Host ""
        Say $place.Problem "Yellow"
        $next = if ($place.Instead) { Resolve-Place $place.Instead }
        $plan.Dir = if ($next -and $next.Path) { $next.Path } else { Read-Place $(if ($place.Instead) { $place.Instead } else { $plan.Dir }) }
    } else {
        $plan.Dir = $place.Path
    }
    $plan.Again = Test-OurFolder $plan.Dir
    while ($true) {
        Show-Plan $plan
        $go = "$(Read-Answer)".Trim()
        if ($go -eq "") {
            # Looked at again: a drive can be pulled out while this waits.
            $place = Resolve-Place $plan.Dir
            if ($place.Path) { break }
            Say $place.Problem "Yellow"
            $plan.Dir = Read-Place $plan.Dir
        }
        elseif ($go -match '^(c|customi[sz]e)$') { Edit-Plan $plan; Clear-Screen }
        elseif ($go -match '^(q|quit|exit|n|no)$') { Say (L "Nothing was installed." "Hiçbir şey kurulmadı.") "Yellow"; exit 0 }
        else { Say (L "Enter, C or Q." "Enter, C ya da Q.") "Yellow" }
    }
}
$InstallDir = $plan.Dir
$setCard = -not $Unattended -and $plan.Discord -ne $cardWas
if ($PlanOnly) {
    Write-Host "PLAN dir=$InstallDir discord=$($plan.Discord) desktop=$($plan.Desktop) again=$($plan.Again) setcard=$setCard"
    exit 0
}
if (-not (Close-Open $InstallDir)) { Say (L "Nothing was changed. Close it and run install.bat again." "Bir şey değişmedi. Kapatıp install.bat'ı yeniden çalıştır.") "Yellow"; exit 0 }

Clear-Screen
Title (L "Ghost Engine $VERSION   installing to $InstallDir" "Ghost Engine $VERSION   kuruluyor: $InstallDir") "Magenta"
New-Item -ItemType Directory -Force $InstallDir | Out-Null
$mark = Join-Path $InstallDir $MARKER
if (-not (Test-Path -LiteralPath $mark)) {
    [System.IO.File]::WriteAllText($mark, "Ghost Engine's folder: uninstall.bat removes all of it.`r`n")
    (Get-Item -LiteralPath $mark -Force).Attributes = "Hidden"
}

$temp = Join-Path ([System.IO.Path]::GetTempPath()) ("ghost-mpv-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Force $temp | Out-Null

try {
    $playerDir = In-Dir $InstallDir "player"; $ytDir = In-Dir $InstallDir "tools\yt-dlp"
    $nodeDir = In-Dir $InstallDir "tools\node"; $updateDir = In-Dir $InstallDir "update"
    foreach ($dir in $playerDir, $ytDir, $nodeDir, $updateDir) { New-Item -ItemType Directory -Force $dir | Out-Null }

    # -- mpv ------------------------------------------------------------------
    Step "1/6  mpv"
    $existingMpv = Join-Path $playerDir "mpv.exe"
    if (Test-Path $existingMpv) {
        # An old build is worth replacing: a December 2025 one lost its
        # playlist menu whenever the window was minimised during a song
        # change. So one over a month old is replaced, and a newer one kept.
        $stale = $false
        # try: a refused mpv (Smart App Control) stopped the install here.
        # mpv.com: a window-program mpv.exe (builds since 2026-12-10) prints nothing here.
        $versionExe = [System.IO.Path]::ChangeExtension($existingMpv, "com")
        if (-not (Test-Path $versionExe)) { $versionExe = $existingMpv }
        $line = try { (& $versionExe --version 2>$null | Select-String "built on" | Select-Object -First 1) } catch { $null }
        if ($line -and "$line" -match 'built on (\w{3})\s+(\d{1,2})\s+(\d{4})') {
            $built = [datetime]::ParseExact("$($Matches[1]) $($Matches[2]) $($Matches[3])", "MMM d yyyy",
                                            [System.Globalization.CultureInfo]::InvariantCulture)
            $stale = ((Get-Date) - $built).TotalDays -gt 30
            Say (L "the mpv there was built $($built.ToString('yyyy-MM-dd'))$(if ($stale) { ' - over a month old' })" "oradaki mpv $($built.ToString('yyyy-MM-dd')) derlemesi$(if ($stale) { ' - bir aydan eski' })") "DarkGray"
        }
        if (-not $stale) {
            Say (L "keeping the mpv you have" "sendeki mpv kalıyor") "DarkGray"
            $skipMpv = $true
        }
    }
    if (-not $skipMpv) {
        $release = (Get-Json $MPV_RELEASES)[0]
        $asset = $release.assets |
            # Not the -v3 build (needs AVX2) or the -dev one (libraries only).
            Where-Object { $_.name -match '^mpv-x86_64-\d{8}-git-[0-9a-f]+\.7z$' } |
            Select-Object -First 1
        if (-not $asset) { throw "No x86_64 mpv build in release $($release.tag_name)." }

        Say (L "build $($release.tag_name)" "derleme $($release.tag_name)") "DarkGray"
        $archive = Join-Path $temp $asset.name
        Fetch $asset $archive "mpv"

        Say (L "unpacking ..." "açılıyor ...")
        $unpacked = Join-Path $temp "mpv"
        New-Item -ItemType Directory -Force $unpacked | Out-Null
        Expand-7z $archive $unpacked $temp

        # Its manual and its own installer and updater are of no use here.
        Get-ChildItem $unpacked | Where-Object { $_.Name -eq "mpv" -or $_.Extension -in ".exe", ".com", ".dll" } |
            Copy-Item -Destination $playerDir -Recurse -Force
        Say (L "mpv installed" "mpv kuruldu") "Green"
    }

    # -- yt-dlp ---------------------------------------------------------------
    Step (L "2/6  yt-dlp  (this is what actually resolves YouTube links)" "2/6  yt-dlp  (YouTube bağlantılarını çözen bu)")
    $ytRelease = Get-Json $YTDLP_RELEASE
    Say (L "release $($ytRelease.tag_name)" "sürüm $($ytRelease.tag_name)") "DarkGray"
    # The folder build, not the single yt-dlp.exe. The single file unpacks ~140
    # files into %TEMP% on every run, and Defender scans all of them again each
    # time: a second of CPU per song. The folder build is scanned once.
    $ytAsset = $ytRelease.assets | Where-Object { $_.name -eq "yt-dlp_win.zip" } | Select-Object -First 1
    $sumAsset = $ytRelease.assets | Where-Object { $_.name -eq "SHA2-256SUMS" } | Select-Object -First 1
    if (-not $ytAsset) { throw "yt-dlp_win.zip is missing from release $($ytRelease.tag_name)." }

    $ytTemp = Join-Path $temp "yt-dlp_win.zip"
    Fetch $ytAsset $ytTemp "yt-dlp"

    if ($sumAsset) {
        $sumFile = Join-Path $temp "SHA2-256SUMS"
        Save-Asset $sumAsset $sumFile
        $expected = (Get-Content $sumFile |
            Where-Object { $_ -match '\s+yt-dlp_win\.zip$' } |
            Select-Object -First 1) -split '\s+' | Select-Object -First 1
        $actual = (Get-FileHash $ytTemp -Algorithm SHA256).Hash.ToLower()
        if ($expected -and $actual -eq $expected.ToLower()) {
            Say (L "checksum verified against the published SHA-256" "yayınlanan SHA-256 ile doğrulandı") "Green"
        } else {
            # A mismatch means the file is not the one yt-dlp released. It does
            # not get installed, and the reason is printed rather than guessed.
            throw "yt-dlp_win.zip does not match its published checksum.`n       expected $expected`n       got      $actual"
        }
    } else {
        Say (L "no SHA2-256SUMS in this release, so nothing to verify against" "bu sürümde SHA2-256SUMS yok, doğrulanacak bir şey yok") "Yellow"
    }
    $ytUnpacked = Join-Path $temp "yt-dlp"
    New-Item -ItemType Directory -Force $ytUnpacked | Out-Null
    & $tar -xf $ytTemp -C $ytUnpacked
    if ($LASTEXITCODE -ne 0) { throw "tar could not unpack yt-dlp_win.zip." }
    $ytInternal = Join-Path $ytDir "_internal"
    if (Test-Path $ytInternal) { Remove-Item $ytInternal -Recurse -Force }
    Copy-Item (Join-Path $ytUnpacked "*") $ytDir -Recurse -Force
    Say (L "yt-dlp installed" "yt-dlp kuruldu") "Green"

    # -- node -----------------------------------------------------------------
    Step (L "3/6  node  (YouTube asks the player to run JavaScript)" "3/6  node  (YouTube oynatıcıdan JavaScript çalıştırmasını istiyor)")
    # yt-dlp finds node beside it or on PATH, so either one already there
    # saves a 100 MB download, as long as yt-dlp accepts it.
    $node = Find-Node $InstallDir
    if ($SkipNode) {
        Say (L "skipped" "atlandı") "DarkGray"
    } elseif ($node -and $node.Major -ge $MIN_NODE) {
        Say (L "node $($node.Version) at $($node.Path) is used" "$($node.Path) konumundaki node $($node.Version) kullanılır") "DarkGray"
    } else {
        if ($node) { Say (L "node $($node.Version) is too old for yt-dlp (needs $MIN_NODE or newer): yours stays, Ghost Engine gets its own." "node $($node.Version) yt-dlp için eski ($MIN_NODE ya da yenisi gerekir): seninki kalır, Ghost Engine kendininkini alır.") "DarkGray" }
        Install-Node (Join-Path $nodeDir "node.exe") $temp
    }

    # -- the Ghost Engine layer ----------------------------------------------
    Step (L "4/6  Ghost Engine configuration" "4/6  Ghost Engine ayarları")
    # mpv.conf goes through the merge, so running the installer again keeps
    # what someone changed in it (volume=20 stays 20).
    $ofUpdate = "update.ps1", "update.bat", "uninstall.ps1", "conf-merge.ps1", "VERSION"
    foreach ($item in Get-ChildItem $payload | Where-Object { $_.Name -ne "mpv.conf" }) {
        Copy-Item $item.FullName $(if ($item.Name -in $ofUpdate) { $updateDir } else { $playerDir }) -Recurse -Force
    }
    . (Join-Path $payload "conf-merge.ps1")
    $confNote = Install-MpvConf (Join-Path $payload "mpv.conf") $playerDir
    if ($confNote) { Say $confNote "Yellow" }
    Say "mpv.conf, scripts\*.lua, ghost_rpc.py" "DarkGray"
    Say (L "configuration installed" "ayarlar kuruldu") "Green"

    # -- the app --------------------------------------------------------------
    Step (L "5/6  Ghost Engine app  (your library, lyrics, videos)" "5/6  Ghost Engine uygulaması  (kitaplığın, sözler, videolar)")
    if ($SkipApp) {
        Say (L "skipped" "atlandı") "DarkGray"
    } else {
        try {
            Install-App $InstallDir $temp $VERSION
        } catch {
            # The player and the scripts work without it; say why and go on.
            Say (L "The app was not installed: $($_.Exception.Message)" "Uygulama kurulamadı: $($_.Exception.Message)") "Yellow"
            Say (L "mpv still plays .m3u files on its own; run install.bat again later." "mpv .m3u dosyalarını tek başına da çalar; sonra install.bat'ı yeniden çalıştır.") "Yellow"
        }
    }

    # -- Rich Presence --------------------------------------------------------
    Step (L "6/6  Discord card" "6/6  Discord kartı")
    if ($setCard) {
        if (-not (Test-Path $CARD_KEY)) { New-Item $CARD_KEY -Force | Out-Null }
        foreach ($kind in "songs", "videos") { Set-ItemProperty $CARD_KEY $kind "$($plan.Discord)".ToLower() }
    }
    # Also without a Discord on the PC: one installed later needs no setup.
    if ($plan.Discord) {
        # The app shows it by itself since 1.8.8; Python, once most of setup's
        # time, is no longer fetched.
        Say (L "on: it comes while Discord is open and something plays" "açık: Discord açıkken ve bir şey çalarken görünür")
    } else {
        Say (L "off. To have it later: Settings > Discord in the app." "kapalı. Sonra istersen: uygulamada Ayarlar > Discord.") "DarkGray"
    }

} finally {
    Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue
}

$size = [math]::Round((Get-ChildItem $InstallDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB, 0)

Title (L "Ghost Engine $VERSION is ready   $InstallDir  ($size MB)" "Ghost Engine $VERSION hazır   $InstallDir  ($size MB)") "Green"
Write-Host ""
if (Test-Path (Join-Path (In-Dir $InstallDir "app") "GhostEngine.exe")) {
    Say (L "Open Ghost Engine from the Start menu: import your playlists from" "Ghost Engine'i Başlat menüsünden aç: listelerini Spotify'dan aktar")
    Say (L "Spotify, or search for a song and start a list of your own." "ya da bir şarkı arayıp kendi listeni başlat.")
} else {
    Say (L "Drag a .m3u onto mpv.exe. An audio export switches itself to" "Bir .m3u dosyasını mpv.exe'nin üstüne sürükle. Ses listesi kendiliğinden")
    Say (L "audio-only and opens a window you can seek and change the volume in." "yalnız sese geçer; açılan pencerede sarabilir, sesi değiştirebilirsin.")
}
Write-Host ""
Say (L "Questions, or something broke:" "Soru ya da sorun olursa:") "Cyan"
Say "  $DISCORD" "White"
Write-Host ""
if (-not $Unattended) { Read-Host (L "  Press Enter to close" "  Kapatmak için Enter'a bas") | Out-Null }
