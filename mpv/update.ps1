# =============================================================================
#  Updates Ghost Engine, mpv and yt-dlp in place.
# =============================================================================
#  scripts/updatecheck.lua notices when either has fallen behind and puts a
#  line on screen; this is what that line asks you to run.
#
#  Ghost Engine: a newer release is installed straight away - running this is
#  the decision. A newer pre-release, a test build, is installed only if you
#  say yes. The zip is checked against the SHA-256 GitHub records for it.
#
#  mpv: replaced with the latest build when the one here is over a month
#  behind it, from the same Windows builds the installer uses.
#
#  yt-dlp: fetched from yt-dlp's own release and checked against the SHA-256
#  they publish with it, the same contract as the installer.
#
#  A checksum mismatch replaces nothing.
#
#  The app's Update window drives this too: -Check says what is behind, as
#  JSON, and changes nothing; -Only ghost,mpv,node,ytdlp updates just those
#  (all of them when left out); -Reopen starts the app again once done.
#  -Feed reads the release list from a file instead of GitHub, to try a
#  release end to end before it is published.
# =============================================================================
#
#  An update that breaks half way is undone: every file about to be replaced
#  is kept in .previous first, and put back if something fails. -Back puts it
#  back later, by hand ("Go back" in the app's Settings, or update.bat -Back).
#
#  This script may be the broken part itself, and a broken updater cannot
#  update itself out of it. So it first looks at the update.ps1 published with
#  the newest release and, when that is another one, lets it do the work, told
#  with -Root which install it is for. -Own keeps to this one.
# =============================================================================
param([switch]$Unattended, [string[]]$Only, [switch]$Check, [string]$Reopen, [string]$Feed,
      [string]$Root, [switch]$Own, [switch]$Back)
$ErrorActionPreference = "Stop"
if (-not $Root) {
    $Root = $PSScriptRoot
    # Since 1.9.1 this lies in a folder of its own inside the install.
    if ((Split-Path $Root -Leaf) -eq "update" -and (Test-Path (Join-Path (Split-Path $Root -Parent) "app\GhostEngine.exe"))) {
        $Root = Split-Path $Root -Parent
    }
}
$Root = $Root.TrimEnd('\')
$ProgressPreference = "SilentlyContinue"

# In the app's language, else Windows' (GHOST_LANG: for trying it).
$Turkish = $(
    $said = $env:GHOST_LANG
    if (-not $said) { $said = try { (Get-ItemProperty "HKCU:\Software\TheTakanosu\Ghost Engine\look" -ErrorAction Stop).language } catch { "" } }
    if (-not $said) { $said = (Get-UICulture).TwoLetterISOLanguageName }
    $said -eq "tr"
)
function L([string]$English, [string]$InTurkish) { if ($Turkish) { $InTurkish } else { $English } }
# The app reads these lines as UTF-8.
try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false } catch { }

# Where things are. Until 1.9.0 all in one folder, and updates go on leaving
# them so there: the app puts them in order itself when it opens
# (app/src/mover.cpp). Since 1.9.1 app, player, tools and update are folders.
$ordered = (Test-Path (Join-Path $Root "player\mpv.exe")) -and
           # Not a copy the app was making inside the old folder, broken off.
           ((Test-Path (Join-Path $Root "app\GhostEngine.exe")) -or -not (Test-Path (Join-Path $Root "mpv.exe")))
function In-Root([string]$Folder) { if ($ordered) { Join-Path $Root $Folder } else { $Root } }
$appHome = In-Root "app"; $playerHome = In-Root "player"; $updateHome = In-Root "update"
$ytHome = In-Root "tools\yt-dlp"; $nodeHome = In-Root "tools\node"
# The name, under $Root, of a file of the release's mpv folder or of its app.
function Name-Here([string]$Name, [bool]$OfApp) {
    if (-not $ordered) { return $Name }
    if ($OfApp) { return "app\$Name" }
    if ($Name -in "update.ps1", "update.bat", "uninstall.ps1", "conf-merge.ps1", "VERSION") { return "update\$Name" }
    return "player\$Name"
}

function Say([string]$T, [string]$C = "Gray") { Write-Host "  $T" -ForegroundColor $C }
function Ask([string]$Question, [bool]$Default) {
    if ($Unattended) { return $Default }
    $hint = if ($Default) { L "[Y/n]" "[E/h]" } else { L "[y/N]" "[e/H]" }
    $answer = Read-Host "  $Question $hint"
    if ([string]::IsNullOrWhiteSpace($answer)) { return $Default }
    return $answer -match '^(y|e|yes|evet)$'
}
# The setup zip carries this script in its mpv folder, the payload install.bat
# copies. Run from there (Downloads), it took that folder for an install: the
# same version, so "Already current", then "The Ghost Engine app isn't
# installed here. Install it now?" and a second copy went into Downloads
# (Batin's laptop, 2026-11-21). It updates installs only: here it points at
# the installed one, found by the Start menu shortcut install.bat made.
$setupRoot = Split-Path $Root -Parent
# A folder with mpv.exe in it is an install, wherever it is (someone may have
# installed into the unpacked setup itself).
if ((Test-Path (Join-Path $setupRoot "install.bat")) -and (Test-Path (Join-Path $setupRoot "lib\install.ps1")) -and
    -not (Test-Path (Join-Path $Root "mpv.exe"))) {
    if ($Check) { exit 1 }
    Write-Host ""
    Say (L "This is the setup folder you downloaded, not Ghost Engine itself." "Burası indirdiğin kurulum klasörü, Ghost Engine'in kendisi değil.") "Yellow"
    Say (L "Updates are made where it is installed; nothing here was changed." "Güncelleme kurulu olduğu yerde yapılır; burada bir şey değişmedi.") "Yellow"
    $installed = $null
    $menu = Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk"
    if (Test-Path $menu) {
        $dir = Split-Path ((New-Object -ComObject WScript.Shell).CreateShortcut($menu).TargetPath) -Parent
        if ($dir -and (Test-Path (Join-Path $dir "..\update\update.ps1"))) { $dir = [System.IO.Path]::GetFullPath((Join-Path $dir "..\update")) }
        if ($dir -and $dir -ne $Root -and (Test-Path (Join-Path $dir "update.ps1"))) { $installed = $dir }
    }
    $code = 1
    if ($installed) {
        Say (L "Ghost Engine is installed in $installed" "Ghost Engine şurada kurulu: $installed") "Gray"
        if (Ask (L "Update that one instead?" "Onun yerine o güncellensin mi?") $true) {
            $passOn = @{}
            foreach ($key in $PSBoundParameters.Keys) { $passOn[$key] = $PSBoundParameters[$key] }
            & (Join-Path $installed "update.ps1") @passOn
            exit $LASTEXITCODE
        }
    } else {
        Say (L "To install it, run install.bat in the folder above this one." "Kurmak için bir üst klasördeki install.bat'ı çalıştır.") "Gray"
    }
    if (-not $Unattended) { Read-Host (L "  Press Enter to close" "  Kapatmak için Enter'a bas") | Out-Null }
    exit $code
}

function Get-Json([string]$Url) {
    Invoke-RestMethod -Uri $Url -Headers @{
        "Accept" = "application/vnd.github+json"; "User-Agent" = "Ghost-Engine-MPV-Setup"
    }
}
function Temp-Path([string]$Name) {
    Join-Path ([System.IO.Path]::GetTempPath()) ("ghost-" + [guid]::NewGuid().ToString("N").Substring(0, 8) + $Name)
}

# Downloads a release asset and checks it against the SHA-256 GitHub keeps
# for it; throws on a mismatch, leaving nothing behind but the temp file.
# A release file, by its usual link and, when that fails, through GitHub's
# API. The usual link went 504 (Gateway Timeout) on every try for
# GhostEngine-win64.zip on 2026-11-05 while the API handed out the same file.
function Save-Asset($Asset, [string]$To) {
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
function Get-Checked($Asset, [string]$To) {
    Save-Asset $Asset $To
    $expected = "$($Asset.digest)" -replace '^sha256:', ''
    $actual = (Get-FileHash $To -Algorithm SHA256).Hash.ToLower()
    if (-not $expected -or $actual -ne $expected.ToLower()) {
        throw "checksum mismatch for $($Asset.name) (expected $expected, got $actual)"
    }
    Say (L "checksum verified" "sağlama doğrulandı") "Green"
}
# mpv is released as .7z (LZMA), which the tar.exe in older Windows 10 builds
# cannot unpack ("LZMA codec is unsupported"). Then 7-Zip does it: an
# installed one, or 7zr.exe from 7-Zip's GitHub release, pinned to one version
# and its SHA-256.
function Expand-7z([string]$Archive, [string]$To) {
    $tar = Join-Path $env:SystemRoot "System32\tar.exe"
    if (Test-Path $tar) {
        & $tar -xf $Archive -C $To
        if ($LASTEXITCODE -eq 0) { return }
        Get-ChildItem $To -Force | Remove-Item -Recurse -Force
    }
    $seven = @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    $fetched = $null
    try {
        if (-not $seven) {
            $seven = $fetched = Temp-Path "7zr.exe"
            Invoke-WebRequest -Uri "https://github.com/ip7z/7zip/releases/download/26.05/7zr.exe" -OutFile $seven -UseBasicParsing
            $actual = (Get-FileHash $seven -Algorithm SHA256).Hash.ToLower()
            if ($actual -ne "9bf582b894dfa665f852d7e9112b02290a1c303c2d95a21fcdc41ffcb03143b7") {
                throw "7zr.exe does not match its pinned checksum (got $actual)"
            }
        }
        & $seven x -y "-o$To" $Archive | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "neither tar nor 7-Zip could unpack the archive" }
    } finally {
        if ($fetched) { Remove-Item $fetched -Force -ErrorAction SilentlyContinue }
    }
}

# Copies over files that may be held for a moment: the app that has just
# closed, or Defender reading a file it just saw written.
function Copy-Retry([string]$From, [string]$To) {
    New-Item -ItemType Directory -Force (Split-Path $To -Parent) | Out-Null
    for ($try = 1; ; $try++) {
        try { Copy-Item -LiteralPath $From $To -Force -ErrorAction Stop; return }
        catch { if ($try -ge 5) { throw }; Start-Sleep -Seconds 2 }
    }
}
# The files under $Dir, each with the name it has here.
function Get-Bringing([string]$Dir, [bool]$OfApp) {
    $Dir = (Get-Item -LiteralPath $Dir).FullName.TrimEnd('\')
    @(Get-ChildItem -LiteralPath $Dir -Recurse -File -Force | ForEach-Object {
        [pscustomobject]@{ From = $_.FullName; Name = Name-Here $_.FullName.Substring($Dir.Length + 1) $OfApp }
    })
}

# The files an update replaces, kept in .previous so it can be undone: those
# of the new release's folders that are here already, and the names of those
# that are not. Made beside the last one and swapped in when whole.
$previous = Join-Path $updateHome ".previous"
$confNames = @("mpv.conf", ".mpv.conf.shipped", ".mpv.conf.bak-checked") | ForEach-Object { Name-Here $_ $false }
$versionName = Name-Here "VERSION" $false
function Save-Previous([string[]]$Replaced) {
    $fresh = "$previous.new"
    Remove-Item $fresh -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force (Join-Path $fresh "files") | Out-Null
    (Get-Item $fresh -Force).Attributes = "Directory, Hidden"
    $names = $confNames + $versionName + $Replaced
    $added = @()
    foreach ($name in ($names | Select-Object -Unique)) {
        $here = Join-Path $Root $name
        if (-not (Test-Path -LiteralPath $here)) { $added += $name; continue }
        $to = Join-Path (Join-Path $fresh "files") $name
        New-Item -ItemType Directory -Force (Split-Path $to -Parent) | Out-Null
        Copy-Item -LiteralPath $here $to -Force
    }
    [System.IO.File]::WriteAllLines((Join-Path $fresh "added.txt"), [string[]]$added)
    Remove-Item $previous -Recurse -Force -ErrorAction SilentlyContinue
    Move-Item $fresh $previous
}
# Puts them back. $WithConf: mpv.conf too (an update undone as it failed);
# going back later leaves it, with whatever was set in it since. VERSION goes
# last, as in an update: until then this is not called done.
function Restore-Previous([bool]$WithConf) {
    $files = Join-Path $previous "files"
    $conf = $confNames
    $names = @(Get-ChildItem $files -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($files.Length + 1) } |
        Where-Object { $_ -ne $versionName -and ($WithConf -or $conf -notcontains $_) })
    $stuck = @()
    foreach ($name in $names) {
        $to = Join-Path $Root $name
        $kept = Join-Path $files $name
        if ((Test-Path -LiteralPath $to) -and (Get-FileHash -LiteralPath $to).Hash -eq (Get-FileHash -LiteralPath $kept).Hash) { continue }
        for ($try = 1; $try -le 5; $try++) {
            try { New-Item -ItemType Directory -Force (Split-Path $to -Parent) | Out-Null
                  Copy-Item -LiteralPath $kept $to -Force -ErrorAction Stop; break }
            catch { if ($try -ge 5) { $stuck += $name } else { Start-Sleep -Seconds 1 } }
        }
    }
    foreach ($name in [System.IO.File]::ReadAllLines((Join-Path $previous "added.txt"))) {
        if ($name -and ($WithConf -or $conf -notcontains $name)) {
            Remove-Item -LiteralPath (Join-Path $Root $name) -Force -ErrorAction SilentlyContinue
        }
    }
    if ($stuck.Count) { throw "could not put back $($stuck -join ', ')" }
    $version = Join-Path $files $versionName
    if (Test-Path $version) { Copy-Item $version (Join-Path $Root $versionName) -Force }
}
# The app closes itself before it starts this; one that has not gone yet gets
# a few seconds, then is closed.
function Close-App {
    $open = @(Get-Process GhostEngine -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and (Split-Path $_.Path -Parent) -eq $appHome })
    if ($open.Count) {
        $open | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
        $open = @($open | Where-Object { -not $_.HasExited })
        if ($open.Count -and -not (Ask (L "Ghost Engine is open. Close it to update it?" "Ghost Engine açık. Güncellemek için kapatılsın mı?") $true)) { throw "the app is open" }
        $open | Stop-Process -Force -ErrorAction SilentlyContinue
        $open | Wait-Process -Timeout 10 -ErrorAction SilentlyContinue
    }
}

# "v1.3.0-beta.2" -> core 1.3.0, pre "beta.2". A release sorts after its own
# pre-releases, which is the only ordering the tags here need.
function Read-Tag([string]$Tag) {
    $core, $pre = ($Tag.Trim() -replace '^v', '') -split '-', 2
    try { $v = [version]$core } catch { return $null }
    [pscustomobject]@{ Tag = $Tag.Trim(); Core = $v; Pre = "$pre" }
}
function Is-Newer($A, $B) {
    if (-not $B) { return $true }
    if ($A.Core -ne $B.Core) { return $A.Core -gt $B.Core }
    if ($A.Pre -eq $B.Pre) { return $false }
    if (-not $A.Pre) { return $true }
    if (-not $B.Pre) { return $false }
    return [string]::CompareOrdinal($A.Pre, $B.Pre) -gt 0
}

# -Only arrives as one "ghost,ytdlp" string through powershell -File.
$parts = @($Only | ForEach-Object { "$_" -split ',' } | ForEach-Object { $_.Trim().ToLower() } | Where-Object { $_ })
function Wants([string]$Part) { return (-not $parts.Count) -or ($parts -contains $Part) }

# What is installed and what is out, for each part; shared by -Check and the
# updates below, so the two can never disagree.
function Get-GhostReleases {
    try {
        # Stored first: Windows PowerShell hands a JSON array down a pipeline as
        # one object, and every release would have been filtered out together.
        $all = if ($Feed) { Get-Content $Feed -Raw | ConvertFrom-Json }
               else { Get-Json "https://api.github.com/repos/TheTakanosu/Ghost-Engine/releases?per_page=20" }
        return @($all | Where-Object { -not $_.draft })
    } catch {
        Say (L "Could not reach GitHub: $($_.Exception.Message)" "GitHub'a ulaşılamadı: $($_.Exception.Message)") "Yellow"
        return @()
    }
}
# Asks a program its version. Windows' Smart App Control refuses unsigned
# programs, mpv and yt-dlp among them, and with $ErrorActionPreference Stop
# that refusal stopped the whole update at the mpv step (issue #8). Now it
# answers nothing, and the program goes in $script:Blocked.
$script:Blocked = @()
function Get-VersionOutput([string]$Exe) {
    try { return @(& $Exe --version 2>$null) }
    catch {
        # 4551 is ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION; the message is in
        # Windows' language, so it is only a fallback, as is the policy state
        # (1 = Smart App Control on).
        $policy = $false
        for ($e = $_.Exception; $e; $e = $e.InnerException) {
            if ($e -is [System.ComponentModel.Win32Exception] -and $e.NativeErrorCode -eq 4551) { $policy = $true }
        }
        if (-not $policy) { $policy = $_.Exception.Message -match 'Application Control|policy' }
        if (-not $policy) {
            $sac = try { (Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy" -ErrorAction Stop).VerifiedAndReputablePolicyState } catch { 0 }
            $policy = $sac -eq 1
        }
        if ($policy) { $script:Blocked += (Split-Path $Exe -Leaf) }
        return @()
    }
}
function Is-Blocked([string]$Exe) { return $script:Blocked -contains (Split-Path $Exe -Leaf) }
function Get-MpvBuilt([string]$Exe) {
    # mpv.exe built since 2026-12-10 is a window program: PowerShell gets
    # nothing from its --version, the build read as unknown and mpv was
    # offered again after every update. mpv.com beside it is the console
    # front for that, and older builds that have no mpv.com still print.
    $com = [System.IO.Path]::ChangeExtension($Exe, "com")
    $ask = if (Test-Path $com) { $com } else { $Exe }
    $line = (Get-VersionOutput $ask | Select-String "built on" | Select-Object -First 1)
    # A refused mpv.com is a refused mpv: the rest asks after mpv.exe.
    if ((Is-Blocked $ask) -and -not (Is-Blocked $Exe)) { $script:Blocked += (Split-Path $Exe -Leaf) }
    if ($line -and "$line" -match 'built on (\w{3})\s+(\d{1,2})\s+(\d{4})') {
        return [datetime]::ParseExact("$($Matches[1]) $($Matches[2]) $($Matches[3])", "MMM d yyyy",
                                      [System.Globalization.CultureInfo]::InvariantCulture)
    }
    return $null
}

$versionFile = Join-Path $updateHome "VERSION"
$installed = if (Test-Path $versionFile) { Read-Tag (Get-Content $versionFile -Raw) } else { $null }
$releases = if ($Back) { @() } else { Get-GhostReleases }
$stable = $null; $preview = $null
foreach ($r in $releases) {
    $tag = Read-Tag $r.tag_name
    if (-not $tag) { continue }
    $tag | Add-Member -NotePropertyName Release -NotePropertyValue $r
    if ($r.prerelease) { if (Is-Newer $tag $preview) { $preview = $tag } }
    else               { if (Is-Newer $tag $stable)  { $stable  = $tag } }
}

if ($Check) {
    # One line of JSON on stdout. "newer" is whether updating would change
    # anything, by the same rules the updates below follow; a part that
    # could not be checked (offline) has no "latest".
    $report = [ordered]@{}
    $report.ghost = [ordered]@{
        installed = if ($installed) { $installed.Tag -replace '^v', '' } else { "" }
        latest = if ($stable) { $stable.Tag -replace '^v', '' } else { "" }
        newer = [bool]($stable -and (Is-Newer $stable $installed))
        notes = if ($stable) { "$($stable.Release.html_url)" } else { "" }
    }
    $ytExe = Join-Path $ytHome "yt-dlp.exe"
    $ytNow = if (Test-Path $ytExe) { (Get-VersionOutput $ytExe) -join "" } else { "" }
    $ytLatest = try { (Get-Json "https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest").tag_name } catch { "" }
    $report.ytdlp = [ordered]@{
        installed = "$ytNow"; latest = "$ytLatest"
        newer = [bool]($ytLatest -and -not (Is-Blocked $ytExe) -and
                       ($ytNow -ne $ytLatest -or -not (Test-Path (Join-Path $ytHome "_internal"))))
        blocked = [bool](Is-Blocked $ytExe)
    }
    $mpvExe = Join-Path $playerHome "mpv.exe"
    if (Test-Path $mpvExe) {
        $built = Get-MpvBuilt $mpvExe
        $tagName = try { (Get-Json "https://api.github.com/repos/shinchiro/mpv-winbuild-cmake/releases?per_page=1")[0].tag_name } catch { "" }
        $latestDate = if ($tagName -match '^\d{8}$') { [datetime]::ParseExact($tagName, "yyyyMMdd", $null) } else { $null }
        $report.mpv = [ordered]@{
            installed = if ($built) { $built.ToString('yyyy-MM-dd') } else { "" }
            latest = if ($latestDate) { $latestDate.ToString('yyyy-MM-dd') } else { "" }
            newer = [bool]($latestDate -and -not (Is-Blocked $mpvExe) -and (-not $built -or ($latestDate - $built).TotalDays -gt 30))
            blocked = [bool](Is-Blocked $mpvExe)
        }
    }
    $nodeExe = Join-Path $nodeHome "node.exe"
    if (Test-Path $nodeExe) {
        $nodeVersion = try { "$(& $nodeExe --version 2>$null)" } catch { "" }
        $report.node = [ordered]@{
            installed = $nodeVersion -replace '^v', ''; latest = ""
            newer = [bool]($nodeVersion -match '^v(\d+)\.' -and [int]$Matches[1] -lt 22)
        }
    }
    $report | ConvertTo-Json -Compress -Depth 3
    exit 0
}

# The newest release's own update.ps1, when it is not this one. Not an older
# one: on a test build the last release is behind this script. Anything wrong
# with getting it, and this one goes on by itself.
if (-not $Own -and -not $Back -and $stable -and -not (Is-Newer $installed $stable)) {
    $theirs = $stable.Release.assets | Where-Object { $_.name -eq "update.ps1" } | Select-Object -First 1
    $mine = "sha256:" + (Get-FileHash $PSCommandPath -Algorithm SHA256).Hash.ToLower()
    if ($theirs -and $theirs.digest -and "$($theirs.digest)".ToLower() -ne $mine) {
        $next = Temp-Path ".ps1"
        $ready = $false
        try {
            Say (L "a newer updater is out, using that one" "daha yeni bir güncelleyici var, o kullanılıyor") "DarkGray"
            Get-Checked $theirs $next
            $wrong = $null
            [System.Management.Automation.Language.Parser]::ParseFile($next, [ref]$null, [ref]$wrong) | Out-Null
            if ($wrong) { throw "it cannot be read" }
            $ready = $true
        } catch {
            Say (L "it could not be used ($($_.Exception.Message)); going on with this one" "kullanılamadı ($($_.Exception.Message)); bununla devam ediliyor") "Yellow"
        }
        if ($ready) {
            $passOn = @{}
            foreach ($key in $PSBoundParameters.Keys) { $passOn[$key] = $PSBoundParameters[$key] }
            $passOn["Root"] = $Root; $passOn["Own"] = $true
            $code = 1
            try { & $next @passOn; $code = $LASTEXITCODE } finally { Remove-Item $next -Force -ErrorAction SilentlyContinue }
            exit [int]$code
        }
        Remove-Item $next -Force -ErrorAction SilentlyContinue
    }
}

# Whatever goes wrong below, the app that closed itself for this is opened
# again, and a window it started stays up long enough to be read.
$failed = $false
try {
    Write-Host ""
    Say (L "Ghost Engine update" "Ghost Engine güncellemesi") "Magenta"

    # -- back to the version before -------------------------------------------------
    if ($Back) {
        $parts = @("none")   # nothing else is looked at
        $keptVersion = Join-Path (Join-Path $previous "files") $versionName
        if (-not (Test-Path $keptVersion)) {
            Say (L "No earlier version is kept here." "Burada saklanan eski bir sürüm yok.") "Yellow"
            $failed = $true
        } else {
            $was = (Get-Content $keptVersion -Raw).Trim()
            Say (L "going back to $was ..." "$was sürümüne dönülüyor ...")
            Close-App
            Restore-Previous $false
            Remove-Item $previous -Recurse -Force -ErrorAction SilentlyContinue
            Say (L "Ghost Engine is $was again. Your settings and playlists are as they were." "Ghost Engine yeniden $was. Ayarların ve listelerin olduğu gibi duruyor.") "Green"
        }
    }

    # -- Ghost Engine -------------------------------------------------------------
    if (Wants "ghost") {
        Write-Host ""
        Say "Ghost Engine" "Cyan"
        Say (L "installed: $(if ($installed) { $installed.Tag } else { 'unknown (before 1.2.5)' })" "kurulu   : $(if ($installed) { $installed.Tag } else { 'bilinmiyor (1.2.5 öncesi)' })") "DarkGray"
    }

    $target = $null
    $appOnly = $false
    if (-not (Wants "ghost")) {
        # Left out of -Only.
    } elseif ($stable -and (Is-Newer $stable $installed)) {
        Say (L "latest   : $($stable.Tag)" "son sürüm: $($stable.Tag)") "DarkGray"
        $target = $stable
    } elseif ($preview -and (Is-Newer $preview $installed)) {
        Say (L "latest   : $(if ($stable) { $stable.Tag } else { 'none' })  - you have it" "son sürüm: $(if ($stable) { $stable.Tag } else { 'yok' })  - sende var") "DarkGray"
        Say (L "$($preview.Tag) is a PRE-RELEASE: a test build that may still have problems." "$($preview.Tag) bir ÖN SÜRÜM: hâlâ sorunları olabilecek bir deneme sürümü.") "Yellow"
        if (Ask (L "Install the pre-release?" "Ön sürüm kurulsun mu?") $false) { $target = $preview }
        else { Say (L "staying on $($installed.Tag)" "$($installed.Tag) sürümünde kalınıyor") "DarkGray" }
    } elseif ($releases.Count) {
        Say (L "Already current." "Zaten güncel.") "Green"
        # Updated from 1.2.x by a script that did not know the app yet, an
        # install has the current release but no app: offered here, so
        # nobody has to run install.bat again for it.
        $appExe = Join-Path $appHome "GhostEngine.exe"
        if ((Wants "ghost") -and -not $Unattended -and $stable -and -not (Is-Newer $installed $stable) -and
            -not (Test-Path $appExe) -and
            ($stable.Release.assets | Where-Object { $_.name -eq "GhostEngine-win64.zip" }) -and
            (Ask (L "The Ghost Engine app isn't installed here. Install it now?" "Ghost Engine uygulaması burada kurulu değil. Şimdi kurulsun mu?") $true)) {
            $target = $stable
            $appOnly = $true
        }
    }

    if ($target) {
        $asset = $target.Release.assets | Where-Object { $_.name -eq "Ghost-Engine-MPV-Setup.zip" } | Select-Object -First 1
        $appAsset = $target.Release.assets | Where-Object { $_.name -eq "GhostEngine-win64.zip" } | Select-Object -First 1
        $appExe = Join-Path $appHome "GhostEngine.exe"
        if (-not $asset) {
            Say (L "$($target.Tag) has no Ghost-Engine-MPV-Setup.zip - nothing changed." "$($target.Tag) sürümünde Ghost-Engine-MPV-Setup.zip yok - bir şey değişmedi.") "Red"
            $failed = $true
        } else {
            $zip = Temp-Path ".zip"; $unpacked = Temp-Path ""
            $appZip = Temp-Path ".zip"; $appDir = Temp-Path ""
            $touched = $false
            try {
                # Everything is downloaded and checked before anything here is
                # touched: a failed download or a bad checksum changes nothing.
                Say (L "downloading $($target.Tag) ..." "$($target.Tag) indiriliyor ...")
                Get-Checked $asset $zip
                Expand-Archive $zip $unpacked -Force
                $payload = Join-Path $unpacked "mpv"
                # Or inside the zip's one folder, as the setup for people has it.
                if (-not (Test-Path (Join-Path $payload "mpv.conf"))) {
                    $inside = @(Get-ChildItem $unpacked -Directory | Where-Object { Test-Path (Join-Path $_.FullName "mpv\mpv.conf") })
                    if ($inside.Count -eq 1) { $payload = Join-Path $inside[0].FullName "mpv" }
                }
                if (-not (Test-Path (Join-Path $payload "mpv.conf"))) { throw "the zip has no mpv folder" }

                # The app, built by GitHub for the same tag, where there is one
                # (releases before 1.3.0 had none) and the app is installed here.
                $withApp = $appAsset -and ($appOnly -or (Test-Path $appExe) -or (Ask (L "Install the Ghost Engine app as well?" "Ghost Engine uygulaması da kurulsun mu?") $true))
                if ($withApp) {
                    Say (L "downloading the app ..." "uygulama indiriliyor ...")
                    Get-Checked $appAsset $appZip
                    Expand-Archive $appZip $appDir -Force
                    if (-not (Test-Path (Join-Path $appDir "GhostEngine.exe"))) { throw "the app zip has no GhostEngine.exe" }

                    Close-App
                }

                # cookies.txt, yt-dlp, node and mpv itself are not in the zip and
                # stay as they are. Lua scripts are read when mpv starts, so a
                # player that is open keeps the old ones until it is reopened.
                # VERSION is written last, below, so a half-done update is offered
                # again rather than taken for done.
                # What is replaced is kept first: put back if this breaks.
                $bringing = Get-Bringing $payload $false
                if ($withApp) { $bringing += Get-Bringing $appDir $true }
                Save-Previous $bringing.Name
                $touched = $true
                foreach ($file in $bringing) {
                    if ($file.Name -ne $confNames[0] -and $file.Name -ne $versionName) { Copy-Retry $file.From (Join-Path $Root $file.Name) }
                }
                # mpv.conf is merged rather than replaced: what someone changed in
                # theirs stays, what the release adds is added. The merge comes
                # from the new release, so it can learn things this script cannot.
                $mergeScript = Join-Path $payload "conf-merge.ps1"
                if (Test-Path $mergeScript) {
                    . $mergeScript
                    $confNote = Install-MpvConf (Join-Path $payload "mpv.conf") $playerHome
                    if ($confNote) { Say $confNote "Yellow" }
                } else {
                    # A release from before the merge existed: the old way.
                    $conf = Join-Path $playerHome "mpv.conf"
                    if ((Test-Path $conf) -and
                        (Get-FileHash $conf).Hash -ne (Get-FileHash (Join-Path $payload "mpv.conf")).Hash) {
                        Copy-Item $conf "$conf.bak" -Force
                        Say (L "your old mpv.conf is saved as mpv.conf.bak" "eski mpv.conf dosyan mpv.conf.bak olarak saklandı") "DarkGray"
                    }
                    Copy-Item (Join-Path $payload "mpv.conf") $playerHome -Force
                }

                if ($withApp) {
                    if ((Get-FileHash $appExe).Hash -ne (Get-FileHash (Join-Path $appDir "GhostEngine.exe")).Hash) {
                        throw "the app was not written whole"
                    }
                    $menu = Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk"
                    if (-not (Test-Path $menu)) {
                        $link = (New-Object -ComObject WScript.Shell).CreateShortcut($menu)
                        $link.TargetPath = $appExe; $link.WorkingDirectory = $appHome; $link.Save()
                    }
                    Say (L "app updated" "uygulama güncellendi") "Green"
                }

                # The zip carries its own VERSION, but the tag is what was asked
                # for and what the next check compares against.
                [System.IO.File]::WriteAllText($versionFile, ($target.Tag -replace '^v', '') + "`n")
                Say (L "Ghost Engine updated to $($target.Tag)." "Ghost Engine $($target.Tag) sürümüne güncellendi.") "Green"
            } catch {
                Say (L "Ghost Engine was not updated: $($_.Exception.Message)" "Ghost Engine güncellenemedi: $($_.Exception.Message)") "Red"
                $failed = $true
                if ($touched) {
                    try {
                        Restore-Previous $true
                        Say (L "everything is back as it was$(if ($installed) { ' (' + $installed.Tag + ')' })" "her şey eski haline döndü$(if ($installed) { ' (' + $installed.Tag + ')' })") "Yellow"
                    } catch {
                        Say (L "not all of it could be put back: $($_.Exception.Message)" "hepsi geri konamadı: $($_.Exception.Message)") "Red"
                        Say (L "Close Ghost Engine and mpv, then run update.bat again." "Ghost Engine'i ve mpv'yi kapat, sonra update.bat'ı yeniden çalıştır.") "Yellow"
                    }
                }
            } finally {
                Remove-Item $zip, $unpacked, $appZip, $appDir -Recurse -Force -ErrorAction SilentlyContinue
            }
        }
    }

    # -- mpv ------------------------------------------------------------------------
    # The installer keeps an mpv that is already there, so without this an install
    # runs the build it started with forever. That bit for real: a December 2025
    # build's console.lua crashed when the window was minimised during a song
    # change, and the playlist menu, console and stats stayed dead until mpv was
    # reopened. mpv fixed it six days after that build. A build more than a month
    # behind the latest is replaced; nightly churn alone is not worth 30 MB.
    $mpvExe = Join-Path $playerHome "mpv.exe"
    if ((Wants "mpv") -and (Test-Path $mpvExe)) {
        Write-Host ""
        Say "mpv" "Cyan"
        $built = Get-MpvBuilt $mpvExe
        if ($built) { Say (L "installed: built $($built.ToString('yyyy-MM-dd'))" "kurulu   : $($built.ToString('yyyy-MM-dd')) derlemesi") "DarkGray" }
        try {
            $mpvRelease = (Get-Json "https://api.github.com/repos/shinchiro/mpv-winbuild-cmake/releases?per_page=1")[0]
        } catch {
            Say (L "Could not reach GitHub: $($_.Exception.Message)" "GitHub'a ulaşılamadı: $($_.Exception.Message)") "Yellow"
            $mpvRelease = $null
        }
        $latestDate = $null
        if ($mpvRelease -and $mpvRelease.tag_name -match '^\d{8}$') {
            $latestDate = [datetime]::ParseExact($mpvRelease.tag_name, "yyyyMMdd", $null)
            Say (L "latest   : built $($latestDate.ToString('yyyy-MM-dd'))" "son sürüm: $($latestDate.ToString('yyyy-MM-dd')) derlemesi") "DarkGray"
        }
        if (Is-Blocked $mpvExe) {
            # A new build is just as unsigned: replacing it changes nothing,
            # and without a date it would be downloaded again every time.
            Say (L "Windows (Smart App Control) won't let mpv.exe run, so it is left as it is." "Windows (Akıllı Uygulama Denetimi) mpv.exe'yi çalıştırmıyor, olduğu gibi bırakıldı.") "Yellow"
        } elseif ($latestDate -and $built -and ($latestDate - $built).TotalDays -le 30) {
            Say (L "Recent enough." "Yeterince yeni.") "Green"
        } elseif ($latestDate) {
            # The app's Update window closes the player just before this runs,
            # and mpv takes a moment to go: "mpv is open" was said for an mpv
            # already quitting, the update counted as done and the window
            # asked for it again (Batin, 2026-12-05). Up to 15 s to close.
            $running = @()
            for ($wait = 0; $wait -lt 30; $wait++) {
                $running = @(Get-Process mpv -ErrorAction SilentlyContinue |
                    Where-Object { $_.Path -and (Split-Path $_.Path -Parent) -eq $playerHome })
                if (-not $running.Count) { break }
                Start-Sleep -Milliseconds 500
            }
            $asset = $mpvRelease.assets | Where-Object { $_.name -match '^mpv-x86_64-\d{8}-git-[0-9a-f]+\.7z$' } |
                Select-Object -First 1
            if ($running.Count) {
                Say (L "mpv is open, so it cannot be replaced. Close it and run this again." "mpv açık, değiştirilemiyor. Kapatıp bunu yeniden çalıştır.") "Yellow"
                $failed = $true
            } elseif (-not $asset) {
                Say (L "No x86_64 build in that release - mpv left as it is." "O sürümde x86_64 derlemesi yok - mpv olduğu gibi bırakıldı.") "Yellow"
            } else {
                $archive = Temp-Path ".7z"
                $unpacked = Temp-Path ""
                try {
                    Say (L "downloading $($asset.name) ..." "$($asset.name) indiriliyor ...")
                    Save-Asset $asset $archive
                    New-Item -ItemType Directory -Force $unpacked | Out-Null
                    Expand-7z $archive $unpacked
                    if (-not (Test-Path (Join-Path $unpacked "mpv.exe"))) { throw "no mpv.exe in the archive" }
                    # Its manual and its own installer are of no use here.
                    $bring = if ($ordered) { Get-ChildItem $unpacked | Where-Object { $_.Name -eq "mpv" -or $_.Extension -in ".exe", ".com", ".dll" } }
                             else { Get-ChildItem $unpacked }
                    $bring | Copy-Item -Destination $playerHome -Recurse -Force
                    Say (L "mpv updated" "mpv güncellendi") "Green"
                } catch {
                    Say (L "mpv was not updated: $($_.Exception.Message)" "mpv güncellenemedi: $($_.Exception.Message)") "Red"
                    $failed = $true
                } finally {
                    Remove-Item $archive, $unpacked -Recurse -Force -ErrorAction SilentlyContinue
                }
            }
        }
    }

    # -- node -----------------------------------------------------------------------
    # Only the node.exe the installer put here, and only when yt-dlp would refuse
    # it (below 22, its MIN_SUPPORTED_VERSION). A working node is left alone: a
    # newer one buys nothing and is one more thing that could change.
    $nodeExe = Join-Path $nodeHome "node.exe"
    if ((Wants "node") -and (Test-Path $nodeExe)) {
        $nodeVersion = $null
        try { $nodeVersion = "$(& $nodeExe --version 2>$null)" } catch { }
        if ($nodeVersion -match '^v(\d+)\.' -and [int]$Matches[1] -lt 22) {
            Write-Host ""
            Say "node" "Cyan"
            Say (L "installed: $nodeVersion - too old for yt-dlp (needs 22 or newer)" "kurulu   : $nodeVersion - yt-dlp için eski (22 ya da yenisi gerekir)") "Yellow"
            $file = Temp-Path ".exe"
            try {
                $index = Get-Json "https://nodejs.org/dist/index.json"
                $lts = @($index | Where-Object { $_.lts })[0].version
                $base = "https://nodejs.org/dist/$lts"
                Say (L "downloading node $lts (LTS) ..." "node $lts (LTS) indiriliyor ...")
                Invoke-WebRequest -Uri "$base/win-x64/node.exe" -OutFile $file -UseBasicParsing
                $sums = Invoke-WebRequest -Uri "$base/SHASUMS256.txt" -UseBasicParsing
                $expected = (("$($sums.Content)" -split "`n") | Where-Object { $_ -match '\swin-x64/node\.exe\s*$' } |
                             Select-Object -First 1) -split '\s+' | Select-Object -First 1
                if (-not $expected -or (Get-FileHash $file -Algorithm SHA256).Hash.ToLower() -ne $expected.ToLower()) {
                    throw "checksum mismatch"
                }
                Move-Item $file $nodeExe -Force
                Say (L "node updated to $lts" "node $lts sürümüne güncellendi") "Green"
            } catch {
                Say (L "node was not updated: $($_.Exception.Message)" "node güncellenemedi: $($_.Exception.Message)") "Red"
                $failed = $true
            } finally {
                Remove-Item $file -Force -ErrorAction SilentlyContinue
            }
        }
    }

    # -- yt-dlp ---------------------------------------------------------------------
    $exePath = Join-Path $ytHome "yt-dlp.exe"
    $release = $null
    if (Wants "ytdlp") {
        Write-Host ""
        Say "yt-dlp" "Cyan"
        if (Test-Path $exePath) {
            $current = (Get-VersionOutput $exePath) -join ""
            if (Is-Blocked $exePath) {
                Say (L "Windows (Smart App Control) won't let yt-dlp.exe run, so it is left as it is." "Windows (Akıllı Uygulama Denetimi) yt-dlp.exe'yi çalıştırmıyor, olduğu gibi bırakıldı.") "Yellow"
            } else {
                Say (L "installed: $current" "kurulu   : $current") "DarkGray"
            }
        }
        # A blocked one is not replaced: the new one would be refused too,
        # and with no version to compare it would be fetched every time.
        if (-not (Is-Blocked $exePath)) {
            try {
                $release = Get-Json "https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest"
            } catch {
                Say (L "Could not reach GitHub: $($_.Exception.Message)" "GitHub'a ulaşılamadı: $($_.Exception.Message)") "Yellow"
            }
        }
    }

    if ($release) {
        Say (L "latest   : $($release.tag_name)" "son sürüm: $($release.tag_name)") "DarkGray"
        # A current single-file yt-dlp.exe still gets replaced: that build makes
        # Defender rescan ~140 unpacked files on every song. The folder build keeps
        # them in _internal beside the exe.
        $folderBuild = Test-Path (Join-Path $ytHome "_internal")
        if ($current -and $current -eq $release.tag_name -and $folderBuild) {
            Say (L "Already current." "Zaten güncel.") "Green"
        } else {
            $exe = $release.assets | Where-Object { $_.name -eq "yt-dlp_win.zip" } | Select-Object -First 1
            $sum = $release.assets | Where-Object { $_.name -eq "SHA2-256SUMS" } | Select-Object -First 1
            if (-not $exe) {
                Say (L "yt-dlp_win.zip is missing from that release." "O sürümde yt-dlp_win.zip yok.") "Red"
                $failed = $true
            } else {
                $temp = Temp-Path ".zip"
                Say (L "downloading ..." "indiriliyor ...")
                Save-Asset $exe $temp

                $ok = $true
                if ($sum) {
                    $sumFile = "$temp.sums"
                    Save-Asset $sum $sumFile
                    $expected = (Get-Content $sumFile | Where-Object { $_ -match '\s+yt-dlp_win\.zip$' } |
                                 Select-Object -First 1) -split '\s+' | Select-Object -First 1
                    $actual = (Get-FileHash $temp -Algorithm SHA256).Hash.ToLower()
                    Remove-Item $sumFile -Force -ErrorAction SilentlyContinue
                    if (-not $expected -or $actual -ne $expected.ToLower()) {
                        Remove-Item $temp -Force -ErrorAction SilentlyContinue
                        Say (L "Checksum mismatch - nothing was replaced." "Sağlama tutmadı - bir şey değiştirilmedi.") "Red"
                        $failed = $true
                        Say (L "  expected $expected" "  beklenen $expected") "DarkGray"
                        Say (L "  got      $actual" "  gelen    $actual") "DarkGray"
                        $ok = $false
                    } else {
                        Say (L "checksum verified" "sağlama doğrulandı") "Green"
                    }
                }

                # mpv holds no lock on yt-dlp between tracks, but a copy that is
                # mid-download does. Closing mpv first is the reliable path, so
                # say so rather than failing with a permissions error nobody can read.
                if ($ok) {
                    $unpacked = "$temp.dir"
                    New-Item -ItemType Directory -Force $unpacked | Out-Null
                    & (Join-Path $env:SystemRoot "System32\tar.exe") -xf $temp -C $unpacked
                    Remove-Item $temp -Force -ErrorAction SilentlyContinue
                    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $unpacked "yt-dlp.exe"))) {
                        Say (L "Could not unpack yt-dlp_win.zip - nothing was replaced." "yt-dlp_win.zip açılamadı - bir şey değiştirilmedi.") "Red"
                        $failed = $true
                    } else {
                        # Swap in steps that can be undone: a running yt-dlp locks
                        # its files, and half a swap would leave no working copy.
                        $internal = Join-Path $ytHome "_internal"
                        $oldInternal = "$internal.old"
                        $oldExe = "$exePath.old"
                        Remove-Item $oldInternal -Recurse -Force -ErrorAction SilentlyContinue
                        Remove-Item $oldExe -Force -ErrorAction SilentlyContinue
                        try {
                            if (Test-Path $internal) { Move-Item $internal $oldInternal -ErrorAction Stop }
                            if (Test-Path $exePath) { Move-Item $exePath $oldExe -ErrorAction Stop }
                            Move-Item (Join-Path $unpacked "_internal") $internal -ErrorAction Stop
                            Move-Item (Join-Path $unpacked "yt-dlp.exe") $exePath -ErrorAction Stop
                            Remove-Item $oldInternal -Recurse -Force -ErrorAction SilentlyContinue
                            Remove-Item $oldExe -Force -ErrorAction SilentlyContinue
                            Say (L "updated to $($release.tag_name)" "$($release.tag_name) sürümüne güncellendi") "Green"
                        } catch {
                            if (-not (Test-Path $exePath) -and (Test-Path $oldExe)) { Move-Item $oldExe $exePath }
                            if (Test-Path $oldInternal) {
                                Remove-Item $internal -Recurse -Force -ErrorAction SilentlyContinue
                                Move-Item $oldInternal $internal
                            }
                            Say (L "Could not replace yt-dlp - close mpv and run this again." "yt-dlp değiştirilemedi - mpv'yi kapatıp bunu yeniden çalıştır.") "Red"
                            $failed = $true
                        }
                    }
                    Remove-Item $unpacked -Recurse -Force -ErrorAction SilentlyContinue
                }
            }
        }
    }

    # Let the freshness check ask again next time rather than trusting yesterday's
    # answer now that the answer may have changed. updatecheck.lua keeps its stamp
    # in mpv's config folder, %APPDATA%\mpv once that exists; older versions of
    # this script looked next to itself, so both are cleared.
    foreach ($dir in $playerHome, (Join-Path $env:APPDATA "mpv")) {
        Remove-Item (Join-Path $dir ".ytdlp-checked") -Force -ErrorAction SilentlyContinue
    }
} catch {
    Say (L "The update stopped: $($_.Exception.Message)" "Güncelleme durdu: $($_.Exception.Message)") "Red"
    $failed = $true
} finally {
    Write-Host ""
    # The app closed itself to be updated: open it again, the new one if it was.
    if ($Reopen -and (Test-Path $Reopen)) {
        Start-Process -FilePath $Reopen -WorkingDirectory (Split-Path $Reopen -Parent)
    }
    # Only a window of its own waits: the app reads a hidden run line by line.
    if (-not $Unattended -or ($failed -and $Reopen)) {
        if ($failed) { Say (L "Something was not updated - the lines in red above say what." "Bir şey güncellenemedi - yukarıdaki kırmızı satırlar nedenini söylüyor.") "Yellow" }
        Read-Host (L "  Press Enter to close" "  Kapatmak için Enter'a bas") | Out-Null
    }
}
# The app's Update window reads this: 0 said "Done" even when a part had failed.
if ($failed) { exit 1 }
