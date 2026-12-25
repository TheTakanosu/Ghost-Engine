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

function Say([string]$Text, [string]$Colour = "Gray") { Write-Host "  $Text" -ForegroundColor $Colour }
function Rule([string]$Mark = "-", [string]$Colour = "DarkGray") { Write-Host ("  " + $Mark * 68) -ForegroundColor $Colour }
function Title([string]$Text, [string]$Colour) { Write-Host ""; Rule "=" $Colour; Write-Host "   $Text" -ForegroundColor $Colour; Rule "=" $Colour }
function Step([string]$Text) { Write-Host ""; Rule; Write-Host "   $Text" -ForegroundColor Cyan; Rule }
function Read-Answer { Write-Host "   > " -ForegroundColor Cyan -NoNewline; Read-Host }
# A screen of its own for each answer, where there is a screen.
function Clear-Screen { if (-not [Console]::IsOutputRedirected) { Clear-Host } }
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

    $unpacked = Join-Path $Temp "app"
    Expand-Archive $zip $unpacked -Force
    if (-not (Test-Path (Join-Path $unpacked "GhostEngine.exe"))) { throw "the zip has no GhostEngine.exe" }
    # Beside mpv.exe, where the app looks for the player.
    Copy-Item (Join-Path $unpacked "*") $Dir -Recurse -Force
    Say "app installed" "Green"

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
    Say "shortcut in the Start menu$(if ($places.Count -gt 1) { ' and on the desktop' })" "DarkGray"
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
    foreach ($name in $MARKER, "GhostEngine.exe", "scripts\ghost.lua", "ghost_rpc.py") {
        if (Test-Path -LiteralPath (Join-Path $Dir $name)) { return $true }
    }
    return $false
}

# Where it is installed already, by the Start menu shortcut setup made: run
# again, setup must not put a second copy in C:\mpv.
function Find-Installed {
    try {
        $link = Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk"
        if (-not (Test-Path -LiteralPath $link)) { return $null }
        $exe = (New-Object -ComObject WScript.Shell).CreateShortcut($link).TargetPath
        if ($exe -and (Split-Path $exe -Leaf) -eq "GhostEngine.exe" -and (Test-Path -LiteralPath $exe)) {
            return Split-Path $exe -Parent
        }
    } catch { }
    return $null
}

function Get-Drives {
    @([System.IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.DriveType -in "Fixed", "Removable" })
}

function Format-Room([long]$Bytes) {
    if ($Bytes -ge 1GB) { return "{0:N0} GB free" -f [math]::Floor($Bytes / 1GB) }
    return "{0:N0} MB free" -f [math]::Floor($Bytes / 1MB)
}

# What was typed, as a full path, or why it can't be used. Nothing is left
# behind by looking. Before this a wrong drive, a bad letter or Program Files
# ended setup, and "games" or "C:mpvx" went into whatever folder was current.
function Resolve-Place([string]$Typed) {
    $no = { param($why) [pscustomobject]@{ Path = $null; Problem = $why; Instead = $null } }
    $text = [Environment]::ExpandEnvironmentVariables($Typed.Trim().Trim('"').Trim()) -replace '/', '\'
    if ($text -match '^([A-Za-z]):?\\*$') { $text = "$($Matches[1].ToUpper()):\mpv" }   # a drive on its own
    if ($text -match '^\\\\') { return & $no "A network folder won't do: pick one on a drive of this PC." }
    if ($text -notmatch '^[A-Za-z]:\\') { return & $no "Type the whole path with its drive, such as D:\mpv, or just the drive's letter." }
    if ($text.Substring(2) -match '[<>:"|?*\x00-\x1f]') { return & $no "A folder's name can't have any of  < > : `" | ? *  in it." }
    foreach ($part in $text.Substring(3).Split('\')) {
        if ($part -match '^(con|prn|aux|nul|com\d|lpt\d)(\.|$)') { return & $no "Windows keeps the name `"$part`" for itself." }
    }
    try { $path = [System.IO.Path]::GetFullPath($text).TrimEnd('\') } catch { return & $no "Windows does not take that as a path." }
    if ($path.Length -gt 150) { return & $no "That path is too long: Windows has trouble with what goes under it." }

    $letter = $path.Substring(0, 1).ToUpper()
    $drive = Get-Drives | Where-Object { $_.Name[0] -eq $letter } | Select-Object -First 1
    if (-not $drive) {
        return & $no "There is no drive $($letter): to install to. This PC has $((Get-Drives | ForEach-Object { $_.Name.Substring(0, 2) }) -join ', ')."
    }
    # Setup and every later update work without an administrator.
    foreach ($closed in $env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:ProgramW6432, $env:SystemRoot) {
        if ($closed -and "$path\" -like "$($closed.TrimEnd('\'))\*") {
            return & $no "Windows guards $closed and would ask for an administrator at every update. Pick a folder outside it."
        }
    }
    if (Test-Path -LiteralPath $path -PathType Leaf) { return & $no "$path is a file, not a folder." }

    $there = Test-Path -LiteralPath $path
    if ($there -and -not (Test-OurFolder $path) -and @(Get-ChildItem -LiteralPath $path -Force -ErrorAction SilentlyContinue).Count) {
        $other = if (Test-Path -LiteralPath (Join-Path $path "mpv.exe")) { "$path-ghost" } else { "$path\mpv" }
        return [pscustomobject]@{ Path = $null; Instead = $other
            Problem = "$path has files in it that are not Ghost Engine's. It gets a folder of its own, as uninstalling removes the whole folder." }
    }
    if (-not ($there -and (Test-OurFolder $path)) -and $drive.AvailableFreeSpace -lt $NEEDED_MB * 1MB) {
        return & $no "Drive $($letter): has $(Format-Room $drive.AvailableFreeSpace); about $NEEDED_MB MB is needed."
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
        return & $no "Windows does not let you write to $path. Pick another folder."
    } finally {
        foreach ($dir in $made) { try { [System.IO.Directory]::Delete($dir) } catch { } }   # only empty ones go
    }
    return [pscustomobject]@{ Path = $path; Problem = $null; Instead = $null }
}

# Asks until there is a folder that will do; Enter keeps the one shown.
function Read-Place([string]$Now) {
    Write-Host ""
    Say "Drives on this PC:" "Cyan"
    foreach ($d in Get-Drives) {
        $name = if ($d.VolumeLabel) { "  $($d.VolumeLabel)" } else { "" }
        Say ("  {0}  {1}{2}" -f $d.Name.Substring(0, 2), (Format-Room $d.AvailableFreeSpace), $name)
    }
    Say "A letter is enough (D is D:\mpv), or type a whole path." "DarkGray"
    $offer = $Now
    while ($true) {
        $typed = Read-Host "  Install where? [$offer]"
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
    $script:n = 1; & $item "Ghost Engine" "the app: your library, lyrics and videos"
    $script:n++;   & $item "mpv" "the player under it"
    $script:n++;   & $item "yt-dlp" "opens what is on YouTube"
    if (-not $SkipNode) {
        $script:n++; & $item "node" "yt-dlp needs it"
        & $more $(if ($Plan.Node) { "you have $($Plan.Node), so that one is used" } else { "kept in Ghost Engine's own folder" })
    }
    if ($Plan.Discord) {
        $script:n++; & $item "Discord card" "shows what you play on your Discord profile"
        & $more $(if ($Plan.Python) { "uses the Python $($Plan.Python) you have" } else { "comes with Python $PYTHON_VERSION from python.org" })
        & $more "turn it off any time in Settings > Discord"
    }
    Write-Host ""
    $drive = Get-Drives | Where-Object { $_.Name[0] -eq $Plan.Dir[0] } | Select-Object -First 1
    & $side "Folder" $Plan.Dir "Green"
    Write-Host "   $(if ($Plan.Again) { 'over the one that is there' } elseif ($drive) { Format-Room $drive.AvailableFreeSpace })" -ForegroundColor DarkGray
    & $side "Shortcuts" $(if ($Plan.Desktop) { "Start menu and desktop" } else { "Start menu" }) "Gray"
    Write-Host ""
    if (-not $Plan.Discord) { & $side "Discord card" "no" "Gray"; Write-Host "" }
    Write-Host ""
    Write-Host "   These are about to be downloaded and installed. Are you sure?" -ForegroundColor Yellow
    Write-Host ""
    Rule
    $key = { param($name, $what) Write-Host ("   {0,-8}" -f $name) -ForegroundColor Cyan -NoNewline; Write-Host $what -ForegroundColor Gray }
    & $key "Enter" "yes, install"
    & $key "C" "customise: folder or drive, Discord card, desktop shortcut"
    & $key "Q" "quit, nothing is installed"
    Rule
    Write-Host "   No administrator rights needed. uninstall.bat undoes it." -ForegroundColor DarkGray
}

function Edit-Plan($Plan) {
    $row = { param($n, $name, $what) Write-Host "   $n. " -ForegroundColor Magenta -NoNewline
             Write-Host ("{0,-20}" -f $name) -ForegroundColor White -NoNewline; Write-Host $what -ForegroundColor Green }
    $wrong = $false
    while ($true) {
        Clear-Screen
        Title "Customise" "Magenta"
        Write-Host ""
        & $row 1 "Folder" $Plan.Dir
        & $row 2 "Discord card" $(if ($Plan.Discord) { "yes" } else { "no" })
        & $row 3 "Desktop shortcut" $(if ($Plan.Desktop) { "yes" } else { "no" })
        Write-Host ""
        Rule
        Write-Host "   A number changes that line. Enter when it is right." -ForegroundColor Gray
        Rule
        if ($wrong) { Say " 1, 2, 3 or Enter." "Yellow" }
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
        Where-Object { $_.Path -and (Split-Path $_.Path -Parent) -eq $Dir })
    if (-not $open.Count) { return $true }
    if (-not (Ask "Ghost Engine is open. Close it to install?" $true)) { return $false }
    $open | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 1
    return $true
}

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

$VERSION = (Get-Content (Join-Path $payload "VERSION") -Raw).Trim()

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

if (-not $PSBoundParameters.ContainsKey("InstallDir")) {
    $found = Find-Installed
    if ($found) { $InstallDir = $found }
}
$haveNode = Find-Node $InstallDir
$havePython = Find-Python
# The app's own switches (Settings > Discord). "no" on this screen turns them
# off: without that, a Python that was already there would show the card.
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
    Python  = $(if ($havePython -and $havePython.Version -ge $MIN_PYTHON) { $havePython.Version })
}

$place = Resolve-Place $plan.Dir
if ($Unattended) {
    if (-not $place.Path) { Say $place.Problem "Red"; exit 1 }
    $plan.Dir = $place.Path
} else {
    # C:\mpv itself may not do: somebody's own mpv, a full drive. The next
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
        elseif ($go -match '^(q|quit|exit|n|no)$') { Say "Nothing was installed." "Yellow"; exit 0 }
        else { Say "Enter, C or Q." "Yellow" }
    }
}
$InstallDir = $plan.Dir
$setCard = -not $Unattended -and $plan.Discord -ne $cardWas
if ($PlanOnly) {
    Write-Host "PLAN dir=$InstallDir discord=$($plan.Discord) desktop=$($plan.Desktop) again=$($plan.Again) setcard=$setCard"
    exit 0
}
if (-not (Close-Open $InstallDir)) { Say "Nothing was changed. Close it and run install.bat again." "Yellow"; exit 0 }

Clear-Screen
Title "Ghost Engine $VERSION   installing to $InstallDir" "Magenta"
New-Item -ItemType Directory -Force $InstallDir | Out-Null
$mark = Join-Path $InstallDir $MARKER
if (-not (Test-Path -LiteralPath $mark)) {
    [System.IO.File]::WriteAllText($mark, "Ghost Engine's folder: uninstall.bat removes all of it.`r`n")
    (Get-Item -LiteralPath $mark -Force).Attributes = "Hidden"
}

$temp = Join-Path ([System.IO.Path]::GetTempPath()) ("ghost-mpv-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Force $temp | Out-Null

try {
    # -- mpv ------------------------------------------------------------------
    Step "1/6  mpv"
    $existingMpv = Join-Path $InstallDir "mpv.exe"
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
            Say "the mpv there was built $($built.ToString('yyyy-MM-dd'))$(if ($stale) { ' - over a month old' })" "DarkGray"
        }
        if (-not $stale) {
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
    Step "3/6  node  (YouTube asks the player to run JavaScript)"
    # yt-dlp finds node beside it or on PATH, so either one already there
    # saves a 100 MB download, as long as yt-dlp accepts it.
    $node = Find-Node $InstallDir
    if ($SkipNode) {
        Say "skipped" "DarkGray"
    } elseif ($node -and $node.Major -ge $MIN_NODE) {
        Say "node $($node.Version) at $($node.Path) is used" "DarkGray"
    } else {
        if ($node) { Say "node $($node.Version) is too old for yt-dlp (needs $MIN_NODE or newer): yours stays, Ghost Engine gets its own." "DarkGray" }
        Install-Node (Join-Path $InstallDir "node.exe") $temp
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
        try {
            Install-App $InstallDir $temp $VERSION
        } catch {
            # The player and the scripts work without it; say why and go on.
            Say "The app was not installed: $($_.Exception.Message)" "Yellow"
            Say "mpv still plays .m3u files on its own; run install.bat again later." "Yellow"
        }
    }

    # -- Rich Presence --------------------------------------------------------
    Step "6/6  Discord card"
    if ($setCard) {
        if (-not (Test-Path $CARD_KEY)) { New-Item $CARD_KEY -Force | Out-Null }
        foreach ($kind in "songs", "videos") { Set-ItemProperty $CARD_KEY $kind "$($plan.Discord)".ToLower() }
    }
    # Also without a Discord on the PC: one installed later needs no setup.
    if ($plan.Discord) {
        $py = Find-Python
        if ($py -and $py.Version -ge $MIN_PYTHON) {
            Say "Python $($py.Version)" "DarkGray"
        } else {
            # The card's agent runs on Python; the screen said it comes along.
            if ($py) { Say "Python $($py.Version) is too old for the card (needs $MIN_PYTHON or newer): it gets a newer one beside it." "DarkGray" }
            $py = Install-Python $temp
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
        Say "off. To have it later, run install.bat again and turn it on." "DarkGray"
    }

} finally {
    Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue
}

$size = [math]::Round((Get-ChildItem $InstallDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB, 0)

Title "Ghost Engine $VERSION is ready   $InstallDir  ($size MB)" "Green"
Write-Host ""
if (Test-Path (Join-Path $InstallDir "GhostEngine.exe")) {
    Say "Open Ghost Engine from the Start menu: import your playlists from"
    Say "Spotify, or search for a song and start a list of your own."
} else {
    Say "Drag a .m3u onto mpv.exe. An audio export switches itself to"
    Say "audio-only and opens a window you can seek and change the volume in."
}
Write-Host ""
Say "Questions, or something broke:" "Cyan"
Say "  $DISCORD" "White"
Write-Host ""
if (-not $Unattended) { Read-Host "  Press Enter to close" | Out-Null }
