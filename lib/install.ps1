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
    [string]$InstallDir = "C:\mpv",
    [switch]$SkipNode,
    [switch]$SkipRichPresence,
    [switch]$SkipApp,
    # A GhostEngine-win64.zip on disk instead of the release's: for trying a
    # build before its release is published (a draft's files need a login).
    [string]$AppZip,
    [switch]$Unattended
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

function Say([string]$Text, [string]$Colour = "Gray") { Write-Host "  $Text" -ForegroundColor $Colour }
function Step([string]$Text) { Write-Host ""; Write-Host "  $Text" -ForegroundColor Cyan }
function Ask([string]$Question, [bool]$Default = $true) {
    if ($Unattended) { return $Default }
    $hint = if ($Default) { "[Y/n]" } else { "[y/N]" }
    $answer = Read-Host "  $Question $hint"
    if ([string]::IsNullOrWhiteSpace($answer)) { return $Default }
    return $answer -match '^(y|e|yes|evet)$'
}

# pypresence needs 3.9; the agent is tested on 3.14.
$MIN_PYTHON     = [version]"3.9"
$PYTHON_VERSION = "3.14.10"
$PYTHON_EXE     = "https://www.python.org/ftp/python/$PYTHON_VERSION/python-$PYTHON_VERSION-amd64.exe"

# A Python that actually runs, with its version, or $null. Asking it to print
# its version is the test because Windows ships a python.exe in WindowsApps
# that is only a Microsoft Store shortcut: Get-Command finds it, it runs
# nothing, and the old check took it for Python.
function Find-Python {
    foreach ($name in "py.exe", "python.exe") {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue
        if (-not $cmd) { continue }
        # Windows PowerShell turns a native program's stderr into a terminating
        # error under "Stop", and the Store shortcut writes to stderr.
        try { $out = & $cmd.Source -c "import sys; print('%d.%d.%d' % sys.version_info[:3])" 2>$null }
        catch { continue }
        if ($LASTEXITCODE -eq 0 -and "$out" -match '^\d+\.\d+\.\d+$') {
            return [pscustomobject]@{ Path = $cmd.Source; Version = [version]"$out" }
        }
    }
    return $null
}

# Per-user install, so no administrator prompt. The installer is checked the
# way Windows checks it: a valid Authenticode signature from the Python
# Software Foundation, or it is not run.
function Install-Python([string]$Temp) {
    # Optional like node: a download that fails is said, and setup finishes.
    try {
        return Install-PythonFrom $Temp
    } catch {
        Say "Python was not installed: $($_.Exception.Message)" "Yellow"
        return $null
    }
}

function Install-PythonFrom([string]$Temp) {
    $setup = Join-Path $Temp "python-setup.exe"
    Fetch $PYTHON_EXE $setup "Python $PYTHON_VERSION"
    $sig = Get-AuthenticodeSignature $setup
    if ($sig.Status -ne "Valid" -or $sig.SignerCertificate.Subject -notmatch "Python Software Foundation") {
        Say "The Python installer is not signed by the Python Software Foundation; not running it." "Red"
        return $null
    }
    Say "signature verified" "Green"
    Say "installing Python (a minute or so) ..."
    # Only what the agent needs: the docs, headers and Tcl/Tk were each a
    # package of their own, two minutes apiece on a slow machine (measured in
    # Windows Sandbox). The py launcher goes in per user too: for all users
    # it wants an administrator.
    $p = Start-Process $setup -Wait -PassThru -ArgumentList "/quiet", "InstallAllUsers=0", "PrependPath=1",
        "Include_launcher=1", "InstallLauncherAllUsers=0", "Include_test=0", "Include_doc=0",
        "Include_dev=0", "Include_tcltk=0"
    if ($p.ExitCode -ne 0) {
        Say "The Python installer stopped with code $($p.ExitCode)." "Red"
        return $null
    }
    # The installer adds Python to PATH for programs started from now on;
    # this window still has the old PATH, so read it back from the registry.
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" +
                [Environment]::GetEnvironmentVariable("Path", "User")
    $py = Find-Python
    if ($py) { Say "Python $($py.Version) installed" "Green" }
    return $py
}

# yt-dlp refuses node older than 22 (MIN_SUPPORTED_VERSION in its
# _jsruntime.py). Anything at or above that is left alone: node keeps old code
# working, so a newer one is not worth 100 MB, and an older one is the risk.
$MIN_NODE = 22

function Find-Node([string]$Dir) {
    foreach ($path in @((Join-Path $Dir "node.exe"),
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
        Say "node was not installed: $($_.Exception.Message)" "Yellow"
        Say "Everything else works without it; run install.bat again later to add it." "Yellow"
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
        Say "node.exe does not match its published checksum - not installed." "Red"
        return
    }
    Say "checksum verified" "Green"
    Copy-Item $file $Target -Force
    Say "node installed" "Green"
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
    # node, Python and 7zr come by plain link, not as a GitHub release file:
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
    Say "downloading $Label ..."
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
    Say "(the tar error above is expected on older Windows 10) unpacking with 7-Zip instead" "DarkGray"
    Get-ChildItem $To -Force | Remove-Item -Recurse -Force
    $seven = @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $seven) {
        $seven = Join-Path $Temp "7zr.exe"
        Fetch $SEVENZR_URL $seven "7zr.exe (7-Zip)"
        $actual = (Get-FileHash $seven -Algorithm SHA256).Hash.ToLower()
        if ($actual -ne $SEVENZR_SHA256) { throw "7zr.exe does not match its pinned checksum (got $actual)." }
        Say "checksum verified" "Green"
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
        Say "from $AppZip (not checked: a local file you chose)" "Yellow"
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

        Say "release $($release.tag_name)" "DarkGray"
        $zip = Join-Path $Temp $asset.name
        Fetch $asset $zip "the app"
        $expected = "$($asset.digest)" -replace '^sha256:', ''
        $actual = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
        if (-not $expected -or $actual -ne $expected.ToLower()) {
            throw "GhostEngine-win64.zip does not match the checksum GitHub recorded.`n       expected $expected`n       got      $actual"
        }
        Say "checksum verified against GitHub's SHA-256" "Green"
    }

    # An open copy locks its exe and DLLs. Closing it ends what it plays,
    # so it is asked rather than done.
    $open = @(Get-Process GhostEngine -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and (Split-Path $_.Path -Parent) -eq $Dir })
    if ($open.Count) {
        if (-not (Ask "Ghost Engine is open. Close it to install the new one?" $true)) {
            Say "the app was left as it is" "Yellow"
            return
        }
        $open | Stop-Process -Force
        Start-Sleep -Seconds 1
    }
    $unpacked = Join-Path $Temp "app"
    Expand-Archive $zip $unpacked -Force
    if (-not (Test-Path (Join-Path $unpacked "GhostEngine.exe"))) { throw "the zip has no GhostEngine.exe" }
    # Beside mpv.exe, where the app looks for the player.
    Copy-Item (Join-Path $unpacked "*") $Dir -Recurse -Force
    Say "app installed" "Green"

    $exe = Join-Path $Dir "GhostEngine.exe"
    $shell = New-Object -ComObject WScript.Shell
    $places = @([Environment]::GetFolderPath("Programs"))
    if (Ask "Put a Ghost Engine shortcut on the desktop too?" $true) { $places += [Environment]::GetFolderPath("Desktop") }
    foreach ($place in $places) {
        $link = $shell.CreateShortcut((Join-Path $place "Ghost Engine.lnk"))
        $link.TargetPath = $exe
        $link.WorkingDirectory = $Dir
        $link.Save()
    }
    Say "shortcut in the Start menu$(if ($places.Count -gt 1) { ' and on the desktop' })" "DarkGray"
}

Write-Host ""
Write-Host "  ==============================================" -ForegroundColor Magenta
Write-Host "   Ghost Engine MPV Setup" -ForegroundColor Magenta
Write-Host "  ==============================================" -ForegroundColor Magenta

# -- what we need from Windows ------------------------------------------------
$tar = Join-Path $env:SystemRoot "System32\tar.exe"
if (-not (Test-Path $tar)) {
    Say "This needs tar.exe, which Windows has shipped since Windows 10 1803." "Red"
    Say "On an older Windows, install 7-Zip and unpack mpv by hand instead." "Red"
    exit 1
}

# This script lives in lib/ so that the folder people unpack has two
# things in it they might click and both are .bat files. The payload is
# one level up.
$root = Split-Path $PSScriptRoot -Parent
$payload = Join-Path $root "mpv"
if (-not (Test-Path (Join-Path $payload "mpv.conf"))) {
    Say "Could not find the mpv folder next to this script." "Red"
    Say "Unpack the whole release zip and run install.bat from inside it." "Red"
    exit 1
}

# Windows 11's Smart App Control lets only signed programs run; the app, mpv
# and yt-dlp are not, so with it on the install works but the app may not even
# open (a friend's PC, 2026-12-19) and nothing plays, and Windows has no
# per-file exception (issue #8). Said before anything is
# downloaded, and the choice is the user's.
$sacState = try { (Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy" -ErrorAction Stop).VerifiedAndReputablePolicyState } catch { 0 }
if ($sacState -eq 1) {
    Write-Host ""
    Say "Smart App Control is on in Windows Security." "Yellow"
    Say "It only lets signed programs run, and Ghost Engine, mpv and yt-dlp are" "Yellow"
    Say "not signed: while it is on, the app may not open and nothing will play." "Yellow"
    Say "Turning it off is in Windows Security > App & browser control, but on" "Yellow"
    Say "many Windows versions it can't be turned back on without a reset." "Yellow"
    if (-not (Ask "Install anyway?" $true)) { exit 0 }
}

Step "Installing to: $InstallDir"
if (-not $Unattended) {
    $typed = Read-Host "  Press Enter to accept, or type another path"
    if (-not [string]::IsNullOrWhiteSpace($typed)) { $InstallDir = $typed.Trim('"') }
}
New-Item -ItemType Directory -Force $InstallDir | Out-Null

$temp = Join-Path ([System.IO.Path]::GetTempPath()) ("ghost-mpv-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Force $temp | Out-Null

try {
    # -- mpv ------------------------------------------------------------------
    Step "1/6  mpv"
    $existingMpv = Join-Path $InstallDir "mpv.exe"
    if (Test-Path $existingMpv) {
        # An old build is worth replacing: a December 2025 one lost its
        # playlist menu whenever the window was minimised during a song
        # change. So the default flips to yes once it is over a month old.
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
            Say "the mpv there was built $($built.ToString('yyyy-MM-dd'))$(if ($stale) { ' - over a month old' })" "DarkGray"
        }
        if (-not (Ask "mpv.exe is already there. Download it again?" $stale)) {
            Say "keeping the mpv you have" "DarkGray"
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

        Say "build $($release.tag_name)" "DarkGray"
        $archive = Join-Path $temp $asset.name
        Fetch $asset $archive "mpv"

        Say "unpacking ..."
        $unpacked = Join-Path $temp "mpv"
        New-Item -ItemType Directory -Force $unpacked | Out-Null
        Expand-7z $archive $unpacked $temp

        Copy-Item (Join-Path $unpacked "*") $InstallDir -Recurse -Force
        Say "mpv installed" "Green"
    }

    # -- yt-dlp ---------------------------------------------------------------
    Step "2/6  yt-dlp  (this is what actually resolves YouTube links)"
    $ytRelease = Get-Json $YTDLP_RELEASE
    Say "release $($ytRelease.tag_name)" "DarkGray"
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
            Say "checksum verified against the published SHA-256" "Green"
        } else {
            # A mismatch means the file is not the one yt-dlp released. It does
            # not get installed, and the reason is printed rather than guessed.
            throw "yt-dlp_win.zip does not match its published checksum.`n       expected $expected`n       got      $actual"
        }
    } else {
        Say "no SHA2-256SUMS in this release, so nothing to verify against" "Yellow"
    }
    $ytUnpacked = Join-Path $temp "yt-dlp"
    New-Item -ItemType Directory -Force $ytUnpacked | Out-Null
    & $tar -xf $ytTemp -C $ytUnpacked
    if ($LASTEXITCODE -ne 0) { throw "tar could not unpack yt-dlp_win.zip." }
    $ytInternal = Join-Path $InstallDir "_internal"
    if (Test-Path $ytInternal) { Remove-Item $ytInternal -Recurse -Force }
    Copy-Item (Join-Path $ytUnpacked "*") $InstallDir -Recurse -Force
    Say "yt-dlp installed" "Green"

    # -- node -----------------------------------------------------------------
    Step "3/6  node  (optional)"
    Say "YouTube increasingly asks the player to run JavaScript. Without node," "DarkGray"
    Say "some videos fail to resolve." "DarkGray"
    # yt-dlp finds node beside it or on PATH, so either one already there
    # saves a 100 MB download, as long as yt-dlp accepts it.
    $node = Find-Node $InstallDir
    if ($SkipNode) {
        Say "skipped" "DarkGray"
    } elseif ($node -and $node.Major -ge $MIN_NODE) {
        Say "node $($node.Version) at $($node.Path)" "DarkGray"
        if (Ask "node is already there. Download it again?" $false) {
            Install-Node (Join-Path $InstallDir "node.exe") $temp
        } else {
            Say "keeping the node you have" "DarkGray"
        }
    } else {
        if ($node) { Say "node $($node.Version) is too old for yt-dlp (needs $MIN_NODE or newer)." "Yellow" }
        if (Ask "Install node?" $true) {
            Install-Node (Join-Path $InstallDir "node.exe") $temp
        } else {
            Say "skipped" "DarkGray"
        }
    }

    # -- the Ghost Engine layer ----------------------------------------------
    Step "4/6  Ghost Engine configuration"
    # mpv.conf goes through the merge, so running the installer again keeps
    # what someone changed in it (volume=20 stays 20).
    Copy-Item (Join-Path $payload "*") $InstallDir -Recurse -Force -Exclude "mpv.conf"
    . (Join-Path $payload "conf-merge.ps1")
    $confNote = Install-MpvConf (Join-Path $payload "mpv.conf") $InstallDir
    if ($confNote) { Say $confNote "Yellow" }
    Say "mpv.conf, scripts\*.lua, ghost_rpc.py" "DarkGray"
    Say "configuration installed" "Green"

    # -- the app --------------------------------------------------------------
    Step "5/6  Ghost Engine app  (your library, lyrics, videos)"
    if ($SkipApp) {
        Say "skipped" "DarkGray"
    } else {
        $version = (Get-Content (Join-Path $payload "VERSION") -Raw).Trim()
        try {
            Install-App $InstallDir $temp $version
        } catch {
            # The player and the scripts work without it; say why and go on.
            Say "The app was not installed: $($_.Exception.Message)" "Yellow"
            Say "mpv still plays .m3u files on its own; run install.bat again later." "Yellow"
        }
    }

    # -- Rich Presence --------------------------------------------------------
    Step "6/6  Discord Rich Presence  (optional)"
    Say "mpv starts the presence agent itself; it needs one Python package." "DarkGray"
    if (-not $SkipRichPresence -and (Ask "Set up Rich Presence?" $true)) {
        $py = Find-Python
        if ($py -and $py.Version -ge $MIN_PYTHON) {
            Say "Python $($py.Version)" "DarkGray"
        } else {
            # Saying yes to the presence and getting no presence is what
            # happened to people without Python: the agent needs it, and the
            # old message scrolled past. So it is offered here, defaulting to
            # yes, since the presence cannot work without it.
            if ($py) { Say "Python $($py.Version) is too old for the presence agent (needs $MIN_PYTHON or newer)." "Yellow" }
            else     { Say "The presence agent runs on Python, and there is none on this PC." "Yellow" }
            if (Ask "Install Python $PYTHON_VERSION from python.org?" $true) {
                $py = Install-Python $temp
            }
        }
        if ($py -and $py.Version -ge $MIN_PYTHON) {
            & $py.Path -m pip install --quiet --disable-pip-version-check pypresence
            if ($LASTEXITCODE -eq 0) { Say "pypresence installed" "Green" }
            else { Say "pip failed. Run 'py -m pip install pypresence' yourself." "Yellow" }
            # mpv starts the agent with the first pythonw.exe on PATH, which
            # can be another Python than the one pypresence just went into,
            # or none at all until Windows hands the new PATH to programs
            # already running: the presence never came until ghost_rpc.bat
            # was run (a friend of Batin's, 2026-12-05). The one that has it
            # is written down; rpc_exporter.lua tries it first.
            $pyw = & $py.Path -c "import os, sys; print(os.path.join(os.path.dirname(sys.executable), 'pythonw.exe'))" 2>$null
            if ($LASTEXITCODE -eq 0 -and $pyw -and (Test-Path "$pyw")) {
                # UTF-8 without a BOM: a user name can have any letter, and
                # mpv reads paths as UTF-8.
                [IO.File]::WriteAllText((Join-Path $InstallDir "ghost_rpc_python.txt"), "$pyw")
            }
        } else {
            Say "No Rich Presence until Python is installed: python.org, with 'Add" "Yellow"
            Say "Python to PATH' ticked, then run ghost_rpc.bat once." "Yellow"
        }
    } else {
        Say "skipped - playback still works, only the Discord card is missing" "DarkGray"
    }

    # -- file associations ----------------------------------------------------
    Write-Host ""
    if (Ask "Open .m3u and video files with mpv from now on?" $false) {
        try {
            & (Join-Path $InstallDir "mpv.exe") --register
            Say "registered" "Green"
        } catch {
            Say "mpv couldn't run to register them: $($_.Exception.Message)" "Yellow"
        }
    }

} finally {
    Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue
}

$size = [math]::Round((Get-ChildItem $InstallDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB, 0)

Write-Host ""
Write-Host "  ==============================================" -ForegroundColor Green
Write-Host "   Done - $InstallDir  ($size MB)" -ForegroundColor Green
Write-Host "  ==============================================" -ForegroundColor Green
Write-Host ""
if (Test-Path (Join-Path $InstallDir "GhostEngine.exe")) {
    Say "Open Ghost Engine from the Start menu: import your playlists from"
    Say "Spotify, or search for a song and start a list of your own."
} else {
    Say "Drag a .m3u onto mpv.exe, or double-click one if you registered the"
    Say "file types. An audio export switches itself to audio-only and opens a"
    Say "window you can seek and change the volume in."
}
Write-Host ""
Say "Questions, or something broke:" "Cyan"
Say "  $DISCORD" "White"
Write-Host ""
if (-not $Unattended) { Read-Host "  Press Enter to close" | Out-Null }
