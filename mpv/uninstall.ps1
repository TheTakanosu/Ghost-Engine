# =============================================================================
#  Removes Ghost Engine. Run by uninstall.bat of the setup, and from the
#  install's own update folder by Windows' Installed apps.
# =============================================================================
#  It asks what should go, and there is no answer it assumes: only the app,
#  with playlists, history and settings left for next time, or everything.
#  Everything is shown line by line and has to be confirmed with a word.
#  Playlists go to the Recycle Bin, never for good, and folders the user added
#  to the library are not touched whatever the answer.
#
#  -Unattended removes only the app, as it always has.
#  .github/scripts/try-uninstall.ps1 tries all of it, on made-up data.
# =============================================================================
param(
    [string]$InstallDir = "$env:LOCALAPPDATA\Programs\Ghost Engine",
    [switch]$Unattended,
    # For trying it: a folder that stands in for the user's. Playlists, data,
    # settings and temp are then all looked for there, none of the real ones.
    [string]$TryRoot
)
$ErrorActionPreference = "Stop"

# In the app's language, else Windows' (GHOST_LANG: for trying it).
$Turkish = $(
    $said = $env:GHOST_LANG
    if (-not $said) { $said = try { (Get-ItemProperty "HKCU:\Software\TheTakanosu\Ghost Engine\look" -ErrorAction Stop).language } catch { "" } }
    if (-not $said) { $said = (Get-UICulture).TwoLetterISOLanguageName }
    $said -eq "tr"
)
function L([string]$English, [string]$InTurkish) { if ($Turkish) { $InTurkish } else { $English } }
if ($Turkish) { try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false } catch { } }

# The look of setup's screen (lib/install.ps1).
function Say([string]$T, [string]$C = "Gray") { Write-Host "  $T" -ForegroundColor $C }
function Rule([string]$Mark = "-", [string]$Colour = "DarkGray") { Write-Host ("  " + $Mark * 68) -ForegroundColor $Colour }
function Title([string]$Text, [string]$Colour) { Write-Host ""; Rule "=" $Colour; Write-Host "   $Text" -ForegroundColor $Colour; Rule "=" $Colour }
function Read-Answer { Write-Host "   > " -ForegroundColor Cyan -NoNewline; "$(Read-Host)".Trim() }
function Clear-Screen { if (-not [Console]::IsOutputRedirected) { Clear-Host } }
function Row([string]$Name, [string]$What, [string]$Colour = "Gray") {
    Write-Host ("   {0,-22}" -f $Name) -ForegroundColor White -NoNewline; Write-Host $What -ForegroundColor $Colour
}
function Wait-Close { if (-not $Unattended) { Write-Host ""; Read-Host (L "  Press Enter to close" "  Kapatmak için Enter'a bas") | Out-Null } }

# -- what is where ---------------------------------------------------------------
# Setup can put it anywhere: this script's own place in it says where, or the
# Start menu shortcut it made.
$above = Split-Path $PSScriptRoot -Parent
if ((Split-Path $PSScriptRoot -Leaf) -eq "update" -and (Test-Path -LiteralPath (Join-Path $above "player"))) {
    if (-not $PSBoundParameters.ContainsKey("InstallDir")) { $InstallDir = $above }
} elseif (-not $PSBoundParameters.ContainsKey("InstallDir")) {
    try {
        $exe = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk")).TargetPath
        if ($exe -and (Split-Path $exe -Leaf) -eq "GhostEngine.exe" -and (Test-Path -LiteralPath $exe)) {
            $InstallDir = Split-Path $exe -Parent
            if ((Split-Path $InstallDir -Leaf) -eq "app" -and (Test-Path -LiteralPath (Join-Path $InstallDir "..\player"))) { $InstallDir = Split-Path $InstallDir -Parent }
        }
    } catch { }
}

function Full([string]$Path) { [System.IO.Path]::GetFullPath($Path).TrimEnd('\') }
# Is $Path that folder, or in it?
function Test-In([string]$Path, [string]$Dir) { "$Path\".StartsWith("$Dir\", [StringComparison]::OrdinalIgnoreCase) }

$InstallDir = Full $InstallDir
if ($TryRoot) {
    $TryRoot = Full $TryRoot
    if (-not (Test-Path -LiteralPath (Join-Path $TryRoot ".ghost-try")) -or -not (Test-In $InstallDir $TryRoot)) { throw "-TryRoot is for trying this script on made-up data only." }
    $Lists = "$TryRoot\Music\Ghost Engine"; $Data = "$TryRoot\Local\TheTakanosu\Ghost Engine"; $Temp = "$TryRoot\Temp"
    $Settings = "HKCU:\Software\GhostTry\$(Split-Path $TryRoot -Leaf)\Ghost Engine"
} else {
    $Lists = Full (Join-Path ([Environment]::GetFolderPath("MyMusic")) "Ghost Engine")
    $Data = Full "$env:LOCALAPPDATA\TheTakanosu\Ghost Engine"; $Temp = Full $env:TEMP
    $Settings = "HKCU:\Software\TheTakanosu\Ghost Engine"
}

if (-not (Test-Path -LiteralPath $InstallDir)) {
    Say (L "Nothing installed at $InstallDir" "$InstallDir konumunda kurulu bir şey yok") "Yellow"
    Wait-Close; exit 0
}

# The folders the user added to the library: theirs, wherever they lie.
$added = @(
    try { (Get-ItemProperty "$Settings\library" -ErrorAction Stop).folders } catch { }
) | Where-Object { "$_" -match '^([A-Za-z]:|[\\/]{2})' } | ForEach-Object { try { Full $_ } catch { } } |
    Where-Object { $_ -ne $Lists }
$added = @($added)
# Those of them inside a folder of ours. (One around it, Music say, is no
# reason to keep ours.)
function Get-AddedIn([string]$Dir) { @($added | Where-Object { $_ -ne $Dir -and (Test-In $_ $Dir) }) }

# -- taking away -----------------------------------------------------------------
function Test-Link([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    return [bool]($item -and $item.LinkType -in "Junction", "SymbolicLink")
}

# For good. A link in it goes as a link: what it leads to stays.
function Remove-ForGood([string]$Path) {
    if (Test-Path -LiteralPath $Path -PathType Container) {
        if (Test-Link $Path) { [System.IO.Directory]::Delete($Path, $false); return }
        Get-ChildItem -LiteralPath $Path -Recurse -Force -Directory -Attributes ReparsePoint -ErrorAction SilentlyContinue |
            Where-Object { $_.LinkType -in "Junction", "SymbolicLink" } |
            ForEach-Object { [System.IO.Directory]::Delete($_.FullName, $false) }
    }
    Remove-Item -LiteralPath $Path -Recurse -Force
}

function Move-ToBin([string]$Path) {
    Add-Type -AssemblyName Microsoft.VisualBasic
    $ui = [Microsoft.VisualBasic.FileIO.UIOption]::OnlyErrorDialogs
    $bin = [Microsoft.VisualBasic.FileIO.RecycleOption]::SendToRecycleBin
    if (Test-Path -LiteralPath $Path -PathType Container) { [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory($Path, $ui, $bin) }
    else { [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteFile($Path, $ui, $bin) }
}

# All of $Path but the folders in $Keep, by $Take.
function Remove-Around([string]$Path, [string[]]$Keep, [scriptblock]$Take) {
    foreach ($k in $Keep) { if (Test-In $Path $k) { return } }
    if (-not @($Keep | Where-Object { Test-In $_ $Path }).Count) { & $Take $Path; return }
    foreach ($child in Get-ChildItem -LiteralPath $Path -Force) { Remove-Around $child.FullName $Keep $Take }
}

# Windows deletes for good, without a word, what its Recycle Bin can't take
# (a stick, a network drive, a bin turned off or too small). Then the lists
# are left where they are, and it says so.
function Test-Bin([string]$Path, [long]$Bytes) {
    try {
        $step = $Path
        while ($step) { if (Test-Link $step) { return $false }; $step = Split-Path $step -Parent }
        if ($Path -notmatch '^[A-Za-z]:\\' -or (New-Object System.IO.DriveInfo $Path.Substring(0, 1)).DriveType -ne "Fixed") { return $false }
        foreach ($hive in "HKCU:", "HKLM:") {
            if ((Get-ItemProperty "$hive\Software\Microsoft\Windows\CurrentVersion\Policies\Explorer" -ErrorAction SilentlyContinue).NoRecycleFiles) { return $false }
        }
        if ("$(& "$env:SystemRoot\System32\mountvol.exe" $Path.Substring(0, 3) /L)" -notmatch '\{[0-9a-fA-F-]+\}') { return $false }
        $bin = Get-ItemProperty "HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\BitBucket\Volume\$($Matches[0])" -ErrorAction SilentlyContinue
        if ($bin.NukeOnDelete) { return $false }
        return -not ($null -ne $bin.MaxCapacity -and $Bytes -ge [long]$bin.MaxCapacity * 1MB)
    } catch { return $false }
}

# -- what there is ---------------------------------------------------------------
function Get-Bytes([string[]]$Paths) {
    $sum = 0L
    foreach ($p in $Paths) {
        if (Test-Path -LiteralPath $p) { $sum += [long](Get-ChildItem -LiteralPath $p -Recurse -Force -File -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum }
    }
    return $sum
}
function Format-Size([long]$Bytes) {
    if ($Bytes -ge 1GB) { return "{0:N1} GB" -f ($Bytes / 1GB) }
    if ($Bytes -ge 1MB) { return "{0:N0} MB" -f ($Bytes / 1MB) }
    return "{0:N0} KB" -f [math]::Ceiling($Bytes / 1KB)
}

$version = ""
foreach ($f in "$InstallDir\update\VERSION", "$InstallDir\VERSION") {
    if (Test-Path -LiteralPath $f) { $version = " " + "$(Get-Content -LiteralPath $f -TotalCount 1)".Trim(); break }
}

$listFiles = @(if (Test-Path -LiteralPath $Lists) {
    Get-ChildItem -LiteralPath $Lists -Recurse -Force -File -ErrorAction SilentlyContinue |
        Where-Object { $f = $_.FullName; -not @(Get-AddedIn $Lists | Where-Object { Test-In $f $_ }).Count }
})
$listCount = @($listFiles | Where-Object { $_.Extension -in ".m3u", ".m3u8" }).Count
$otherCount = $listFiles.Count - $listCount
$listBytes = [long]($listFiles | Measure-Object Length -Sum).Sum
$binTakes = $listFiles.Count -and (Test-Bin $Lists $listBytes)

$inData = @(if (Test-Path -LiteralPath $Data) { Get-ChildItem -LiteralPath $Data -Force })
$tempFiles = @(if (Test-Path -LiteralPath $Temp) {
    foreach ($name in "GhostEngine-crash.txt", "ghost-cookies*.txt", "ghost-play.log", "ghost-net.log", "ghost-next-*.json", "ghost-live-*.m3u8", "ghost-engine-move.lock", "Ghost Engine share") {
        Get-ChildItem -Path (Join-Path ([WildcardPattern]::Escape($Temp)) $name) -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
    }
})
$hasSettings = Test-Path -LiteralPath $Settings
$hasCookies = @("$InstallDir\player\cookies.txt", "$InstallDir\cookies.txt" | Where-Object { Test-Path -LiteralPath $_ }).Count -gt 0

function Get-ListText {
    $text = if ($listCount -eq 1) { L "1 playlist" "1 liste" } else { L "$listCount playlists" "$listCount liste" }
    if ($otherCount) { $text += L ", $otherCount other file$(if ($otherCount -ne 1) { 's' })" ", $otherCount başka dosya" }
    "$text, $(Format-Size $listBytes)"
}

# One row each for what is in the data folder; what has no name here is in
# the last one, so the screen never leaves something out.
function Show-Data {
    $left = $inData
    foreach ($kind in @(
        @((L "Downloads" "İndirilenler"), '^offline$', ""),
        @((L "Listening history" "Dinleme geçmişi"), '^listening\.', ""),
        @((L "YouTube home" "YouTube ana sayfan"), '^interests\.', (L "what it learned from what you watch" "izlediklerinden öğrendikleri")),
        @((L "Pictures" "Resimler"), '^(pictures|playlist-covers|profile.*)$', (L "your profile's and your playlists' covers" "profil resimlerin ve liste kapakların")),
        @((L "Kept to load fast" "Hız için saklananlar"), '', (L "covers, lyrics, subtitles" "kapaklar, sözler, altyazılar"))
    )) {
        $these = @($left | Where-Object { $_.Name -match $kind[1] })
        if (-not $these.Count) { continue }
        $left = @($left | Where-Object { $_.Name -notmatch $kind[1] })
        $bytes = Get-Bytes $these.FullName
        if ($bytes) { Row $kind[0] "$(Format-Size $bytes)$(if ($kind[2]) { ", " + $kind[2] })" }
    }
}

# -- the screens -----------------------------------------------------------------
function Show-Choice([string]$Note) {
    Clear-Screen
    Title (L "Ghost Engine$version   uninstall" "Ghost Engine$version   kaldırma") "Magenta"
    Write-Host ""
    Write-Host (L "   What should go?" "   Ne silinsin?") -ForegroundColor Yellow
    Write-Host ""
    Write-Host "   1. " -ForegroundColor Magenta -NoNewline; Write-Host (L "Only the app" "Yalnız uygulama") -ForegroundColor White
    Write-Host (L "      Your playlists, history and settings stay. Install it again" "      Listelerin, geçmişin ve ayarların kalır. Yeniden kurarsan") -ForegroundColor Gray
    Write-Host (L "      and you go on where you were." "      kaldığın yerden devam edersin.") -ForegroundColor Gray
    Write-Host ""
    Write-Host "   2. " -ForegroundColor Magenta -NoNewline; Write-Host (L "Everything" "Her şey") -ForegroundColor White
    Write-Host (L "      The app, your playlists, history, downloads and settings." "      Uygulama, listelerin, geçmişin, indirdiklerin ve ayarların.") -ForegroundColor Gray
    Write-Host (L "      You see all of it first, and are asked once more." "      Önce hepsini görürsün, sonra bir kez daha sorulur.") -ForegroundColor Gray
    Write-Host ""
    Row (L "The app's folder" "Uygulama klasörü") $InstallDir "Green"
    Say (L " Anything you put in that folder yourself goes with it$(if ($hasCookies) { ', your cookies.txt too' })." " O klasöre kendin koyduğun her şey de onunla gider$(if ($hasCookies) { ', cookies.txt dosyan da' }).") "DarkGray"
    Write-Host ""
    Rule
    $key = { param($name, $what) Write-Host ("   {0,-8}" -f $name) -ForegroundColor Cyan -NoNewline; Write-Host $what -ForegroundColor Gray }
    & $key "1" (L "only the app" "yalnız uygulama")
    & $key "2" (L "everything" "her şey")
    & $key "Q" (L "quit, nothing is removed" "vazgeç, hiçbir şey silinmez")
    Rule
    if ($Note) { Say " $Note" "Yellow" }
}

function Show-Everything {
    Clear-Screen
    Title (L "Ghost Engine$version   everything goes" "Ghost Engine$version   her şey silinecek") "Red"
    Write-Host ""
    Row (L "The app" "Uygulama") "$InstallDir   $(Format-Size (Get-Bytes $InstallDir))"
    if ($listFiles.Count -and $binTakes) {
        Row (L "Playlists" "Listeler") "$(Get-ListText)   $(L "to the Recycle Bin" "Geri Dönüşüm Kutusu'na")" "Green"
    }
    Show-Data
    if ($hasSettings) { Row (L "Settings" "Ayarlar") (L "with the channels you follow, likes and Watch later" "takip ettiğin kanallar, beğeniler ve Sonra izle ile") }
    if ($tempFiles.Count) { Row (L "Temporary files" "Geçici dosyalar") (L "logs, crash report, copies of cookies.txt" "günlükler, çökme raporu, cookies.txt kopyaları") }
    Write-Host ""
    if ($listFiles.Count -and -not $binTakes) {
        Say (L " Your playlists stay: the Recycle Bin can't take them there." " Listelerin kalıyor: Geri Dönüşüm Kutusu onları oradan alamıyor.") "Yellow"
        Say (L " Delete them yourself if you want: $Lists" " İstersen kendin sil: $Lists") "Yellow"
    }
    foreach ($dir in $added) { if (Test-Path -LiteralPath $dir) { 
        Row (L "Not touched" "Dokunulmaz") "$dir $(if (Test-In $Lists $dir) { L "(yours, but for Ghost Engine in it)" "(senin; yalnız içindeki Ghost Engine gider)" } else { L "(a folder you added)" "(senin eklediğin klasör)" })" "Green" } }
    Row (L "Not touched" "Dokunulmaz") (L "the backups you made (.zip)" "aldığın yedekler (.zip)") "Green"
    Write-Host ""
    Write-Host $(if ($listFiles.Count -and $binTakes) { L "   Playlists can be put back from the Recycle Bin; the rest is gone for good." "   Listeler Geri Dönüşüm Kutusu'ndan geri alınır; gerisi kalıcı silinir." }
                 else { L "   This is gone for good." "   Bunlar kalıcı silinir." }) -ForegroundColor Yellow
    Write-Host ""
    Rule
    Write-Host (L "   Type DELETE to remove all of this." "   Hepsini silmek için SIL yaz.") -ForegroundColor Gray
    Write-Host (L "   Enter goes back, Q quits. Neither removes anything." "   Enter geri döner, Q vazgeçer. İkisi de bir şey silmez.") -ForegroundColor Gray
    Rule
}

# "app", "all" or "" for nothing. Twenty answers that are none (a closed
# input gives empty ones without end) count as nothing.
function Read-Choice {
    $note = ""
    for ($n = 0; $n -lt 20; $n++) {
        Show-Choice $note
        switch (Read-Answer) {
            "1" { return "app" }
            "q" { return "" }
            "2" {
                Show-Everything
                $word = Read-Answer
                if ($word -in "DELETE", "SIL", "SİL") { return "all" }
                if ($word -eq "q") { return "" }
                $note = L "Nothing was removed. 1, 2 or Q." "Hiçbir şey silinmedi. 1, 2 ya da Q."
            }
            default { $note = L "Nothing is removed until you pick: 1, 2 or Q." "Seçmeden hiçbir şey silinmez: 1, 2 ya da Q." }
        }
    }
    return ""
}

$what = if ($Unattended) { "app" } else { Read-Choice }
if (-not $what) {
    Say (L "Cancelled - nothing was removed." "Vazgeçildi - hiçbir şey silinmedi.") "Yellow"
    Wait-Close; exit 0
}
if (-not $Unattended) { Clear-Screen; Title (L "Ghost Engine$version   uninstall" "Ghost Engine$version   kaldırma") "Magenta"; Write-Host "" }

# -- the app ---------------------------------------------------------------------
# The presence agent holds no lock on the folder, but it does keep running
# after mpv closes if it was started by hand; stop it so nothing lingers.
# (One that names another install's folder is that one's.)
Get-CimInstance Win32_Process -Filter "Name LIKE 'python%'" |
    Where-Object { $_.CommandLine -like "*ghost_rpc*" -and ($_.CommandLine -notmatch '[A-Za-z]:[\\/][^"]*ghost_rpc' -or $_.CommandLine -like "*$([WildcardPattern]::Escape($InstallDir))\*") } |
    ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }

$running = @(Get-Process GhostEngine, mpv, yt-dlp, node -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -like "$([WildcardPattern]::Escape($InstallDir))\*" })
$running | Stop-Process -Force -ErrorAction SilentlyContinue
$running | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue

$mpv = Join-Path $InstallDir "player\mpv.exe"
if (-not (Test-Path -LiteralPath $mpv)) { $mpv = Join-Path $InstallDir "mpv.exe" }   # from before 1.9.1
# Waited for: mpv.exe is a windowed program, so calling it straight returned
# at once and the folder was then deleted under it ("access denied").
if (Test-Path -LiteralPath $mpv) {
    Start-Process $mpv -ArgumentList "--unregister" -Wait -WindowStyle Hidden
    Say (L "file associations removed" "dosya ilişkilendirmeleri kaldırıldı") "DarkGray"
}

# A folder a window or this script's own shell stands in cannot go.
Set-Location $env:SystemRoot
# The user's own folders stay also when they lie in the install's. One that is
# the install's folder itself loses only what setup put there.
$keep = @($added) + $Lists + $Data
try {
    # This script and what it finds the folder by go last: stopped by a file
    # in use, it can be run again.
    $last = "tools", "player", "uninstall.ps1", "update"
    $parts = @(Get-ChildItem -LiteralPath $InstallDir -Force | Sort-Object { [array]::IndexOf($last, $_.Name.ToLower()) } | ForEach-Object { $_.FullName })
    if ($keep -contains $InstallDir) {
        $parts = @($parts | Where-Object { (Split-Path $_ -Leaf) -in "app", "player", "tools", "update", ".previous", ".ghost-engine" })
    }
    # Left are those inside it: one around it is no reason to keep the app.
    $keep = @($keep | Where-Object { -not (Test-In $InstallDir $_) })
    foreach ($part in $parts) { Remove-Around $part $keep { param($p) Remove-ForGood $p } }
    if (-not @(Get-ChildItem -LiteralPath $InstallDir -Force).Count) { Remove-ForGood $InstallDir }
} catch {
    Say (L "Something in $InstallDir is in use and could not be removed:" "$InstallDir içinde bir şey kullanımda, silinemedi:") "Red"
    Say $_.Exception.Message "Red"
    Say (L "Your playlists, history and settings were not touched. Close what uses it and uninstall again." "Listelerine, geçmişine ve ayarlarına dokunulmadı. Onu kullanan programı kapatıp yeniden kaldır.") "Yellow"
    Wait-Close; exit 1
}

# The shortcuts install.bat made, by name, only where they point into the folder.
foreach ($place in [Environment]::GetFolderPath("Programs"), [Environment]::GetFolderPath("Desktop")) {
    $lnk = Join-Path $place "Ghost Engine.lnk"
    if ((Test-Path -LiteralPath $lnk) -and (New-Object -ComObject WScript.Shell).CreateShortcut($lnk).TargetPath -like "$([WildcardPattern]::Escape($InstallDir))\*") {
        Remove-Item -LiteralPath $lnk -Force
        Say (L "removed $lnk" "$lnk silindi") "DarkGray"
    }
}
# Its line in Installed apps, and its start with Windows: this install's only.
$inside = "*$([WildcardPattern]::Escape($InstallDir))\*"
$listed = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Ghost Engine"
$starts = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
if ((Get-ItemProperty $listed -ErrorAction SilentlyContinue).UninstallString -like $inside) { Remove-Item $listed -Recurse -Force -ErrorAction SilentlyContinue }
if ((Get-ItemProperty $starts -ErrorAction SilentlyContinue)."Ghost Engine" -like $inside) { Remove-ItemProperty $starts "Ghost Engine" -ErrorAction SilentlyContinue }
if (Test-Path -LiteralPath $InstallDir) { Say (L "the app is removed; your own files are still in $InstallDir" "uygulama silindi; kendi dosyaların hâlâ $InstallDir içinde") "Green" }
else { Say (L "removed $InstallDir" "$InstallDir silindi") "Green" }

# -- the rest, when it was asked for ---------------------------------------------
$failed = $false
if ($what -eq "all") {
    $try = { param([string]$Name, [scriptblock]$Do)
        try { & $Do; Say (L "removed: $Name" "silindi: $Name") "Green" }
        catch { $script:failed = $true; Say (L "could not remove: $Name - $($_.Exception.Message)" "silinemedi: $Name - $($_.Exception.Message)") "Red" } }
    if ($listFiles.Count -and $binTakes) {
        & $try (L "playlists, to the Recycle Bin ($Lists)" "listeler, Geri Dönüşüm Kutusu'na ($Lists)") { Remove-Around $Lists (Get-AddedIn $Lists) { param($p) Move-ToBin $p } }
    } elseif (-not $listFiles.Count -and (Test-Path -LiteralPath $Lists) -and -not @(Get-ChildItem -LiteralPath $Lists -Force).Count) {
        Remove-Item -LiteralPath $Lists -Force -ErrorAction SilentlyContinue   # an empty one
    }
    if (Test-Path -LiteralPath $Data) {
        & $try (L "history, downloads, pictures ($Data)" "geçmiş, indirilenler, resimler ($Data)") { Remove-Around $Data (Get-AddedIn $Data) { param($p) Remove-ForGood $p } }
        # The folder over it is shared with other TheTakanosu programs.
        $over = Split-Path $Data -Parent
        if (-not @(Get-ChildItem -LiteralPath $over -Force).Count) { Remove-Item -LiteralPath $over -Force -ErrorAction SilentlyContinue }
    }
    if ($hasSettings) { & $try (L "settings" "ayarlar") { Remove-Item -LiteralPath $Settings -Recurse -Force } }
    foreach ($f in $tempFiles) { Remove-Item -LiteralPath $f -Recurse -Force -ErrorAction SilentlyContinue }
}

# -- what is still there ---------------------------------------------------------
if (-not $Unattended) {
    $stay = @()
    if (Test-Path -LiteralPath $Lists) { $stay += , @((L "Playlists" "Listeler"), $Lists) }
    if ($what -eq "app") {
        if (Test-Path -LiteralPath $Data) { $stay += , @((L "History, downloads" "Geçmiş, indirilen"), $Data) }
        if ($hasSettings) { $stay += , @((L "Settings" "Ayarlar"), ((L "in the registry, " "kayıt defterinde, ") + ($Settings -replace '^HKCU:', 'HKEY_CURRENT_USER'))) }
    }
    foreach ($dir in $added) { if (Test-Path -LiteralPath $dir) { $stay += , @((L "Your folder" "Senin klasörün"), $dir) } }
    if ($stay.Count) {
        Write-Host ""
        Write-Host (L "   Still on your PC:" "   Bilgisayarında kalanlar:") -ForegroundColor Cyan
        foreach ($s in $stay) { Row $s[0] $s[1] }
    }
    if ($what -eq "app") { Write-Host ""; Say (L " Install Ghost Engine again and it finds them by itself." " Ghost Engine'i yeniden kurarsan bunları kendisi bulur.") "Gray" }
}
Wait-Close
if ($failed) { exit 1 }
