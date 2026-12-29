# =============================================================================
#  Answers uninstall's screen the way people do, wrongly too, and looks at
#  what is gone and what is left. All of it on made-up data (-TryRoot).
# =============================================================================
#  Whoever uninstalls to install again must not lose their playlists by a
#  slip (1.9.2): Enter, a wrong key or a wrong word may remove nothing, the
#  playlists have to be in the Recycle Bin and not gone, and a folder the
#  user added to the library may never lose a file.
#
#  Run with Windows PowerShell 5.1, which is what Installed apps starts.
# =============================================================================
$ErrorActionPreference = "Stop"
$env:GHOST_LANG = "en"   # what is looked for is
$script = Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "mpv\uninstall.ps1"
$id = "ghost-uninstall-" + [guid]::NewGuid().ToString("N").Substring(0, 8)
$work = Join-Path $env:SystemDrive "\$id"
$bad = 0; $skipped = 0
$tr = [string][char]0x130   # the dotted capital I of SIL as Turkish writes it

function Put([string]$Path, [string]$Text = "x") {
    New-Item -ItemType Directory -Force (Split-Path $Path -Parent) | Out-Null
    [System.IO.File]::WriteAllText($Path, $Text)
}
function Key([string]$Root) { "HKCU:\Software\GhostTry\$(Split-Path $Root -Leaf)\Ghost Engine" }

# An install and a user of it, as they lie on a PC.
function New-Pc([string]$Root, [string[]]$Folders) {
    foreach ($f in ".ghost-try", "App\.ghost-engine", "App\app\GhostEngine.exe", "App\player\cookies.txt", "App\player\scripts\ghost.lua", "App\tools\yt-dlp\yt-dlp.exe",
                   "Music\Ghost Engine\aaa.m3u", "Music\Ghost Engine\Trips\bbb.m3u", "Music\Ghost Engine\note.txt", "Music\mine.mp3",
                   "Local\TheTakanosu\Ghost Engine\listening.json", "Local\TheTakanosu\Ghost Engine\interests.json", "Local\TheTakanosu\Ghost Engine\offline\song.webm",
                   "Local\TheTakanosu\Ghost Engine\profile-avatar.png", "Local\TheTakanosu\Ghost Engine\cache\covers\c.jpg", "Local\TheTakanosu\Neighbour\n.json",
                   "Temp\ghost-cookies.txt", "Temp\GhostEngine-crash.txt", "Temp\other.txt", "Mine\my.m3u", "Outside\keep.txt") { Put "$Root\$f" }
    Put "$Root\App\update\VERSION" "9.9.9"
    Copy-Item $script "$Root\App\update\uninstall.ps1"
    # A link out of the app's folder and one out of the data's.
    cmd /c mklink /J "$Root\App\player\link" "$Root\Outside" | Out-Null
    cmd /c mklink /J "$Root\Local\TheTakanosu\Ghost Engine\cache\link" "$Root\Outside" | Out-Null
    $key = Key $Root
    New-Item "$key\library" -Force | Out-Null
    New-Item "HKCU:\Software\GhostTry\$(Split-Path $Root -Leaf)\Neighbour" -Force | Out-Null
    # As QSettings writes it: one folder is a plain string, more a list.
    if ($Folders.Count -eq 1) { New-ItemProperty "$key\library" folders -Value $Folders[0] | Out-Null }
    elseif ($Folders.Count) { New-ItemProperty "$key\library" folders -PropertyType MultiString -Value $Folders | Out-Null }
}

$own = @("App\app\GhostEngine.exe", "App\player\cookies.txt", "App\update\uninstall.ps1", "App\.ghost-engine")
$lists = @("Music\Ghost Engine\aaa.m3u", "Music\Ghost Engine\Trips\bbb.m3u", "Music\Ghost Engine\note.txt")
$data = @("Local\TheTakanosu\Ghost Engine\listening.json", "Local\TheTakanosu\Ghost Engine\interests.json", "Local\TheTakanosu\Ghost Engine\offline\song.webm", "Local\TheTakanosu\Ghost Engine\cache\covers\c.jpg", "Temp\ghost-cookies.txt", "Temp\GhostEngine-crash.txt")
$always = @("Music\mine.mp3", "Local\TheTakanosu\Neighbour\n.json", "Temp\other.txt", "Mine\my.m3u", "Outside\keep.txt")

# Name, what is typed, what must go (none, app, all), what must be said, and
# the folders in the library (R is the made-up user's).
$cases = @(
    @("Enter, then Q",             @("", "q"), "none", "Nothing is removed until you pick", @()),
    @("Q",                         @("Q"), "none", "Cancelled - nothing was removed", @()),
    @("nothing typed at all",      @(), "none", "Cancelled - nothing was removed", @()),
    @("wrong keys, then Q",        @("3", "x", "y", "DELETE", "12", "q"), "none", "1, 2 or Q", @()),
    @("wrong keys, then 1",        @("", "0", "yes", "1", ""), "app", "in the registry, HKEY_CURRENT_USER", @()),
    @("only the app",              @("1", ""), "app", "Install Ghost Engine again", @("R/Mine")),
    @("everything, then Enter",    @("2", "", "q"), "none", "Type DELETE", @()),
    @("everything, wrong word",    @("2", "yes", "q"), "none", "Nothing was removed", @()),
    @("everything, 2 again",       @("2", "2", "q"), "none", "Nothing was removed", @()),
    @("everything, then Q",        @("2", "q"), "none", "Cancelled", @()),
    @("everything, back, only app", @("2", "", "1", ""), "app", "Still on your PC", @()),
    @("everything",                @("2", "DELETE", ""), "all", "2 playlists, 1 other file,", @("R/Mine")),
    @("everything, small letters", @("2", "delete", ""), "all", "to the Recycle Bin", @()),
    @("everything, SIL",           @("2", "SIL", ""), "all", "to the Recycle Bin", @()),
    @("everything, sil",           @("2", "sil", ""), "all", "to the Recycle Bin", @()),
    @("everything, S${tr}L",       @("2", "S${tr}L", ""), "all", "to the Recycle Bin", @()),
    @("unattended",                @("2", "DELETE", ""), "app", "removed", @(), "-Unattended"),
    @("own folder in the lists'",  @("2", "DELETE", ""), "all", "Not touched", @("R/Music/Ghost Engine", "R/Music/Ghost Engine/Trips"), "", @("Music\Ghost Engine\Trips\bbb.m3u")),
    @("own folder in the data",    @("2", "DELETE", ""), "all", "Not touched", @("R/Local/TheTakanosu/Ghost Engine/offline", "R/Mine"), "", @("Local\TheTakanosu\Ghost Engine\offline\song.webm")),
    @("own folder in the app's",   @("1", ""), "app", "your own files are still in", @("R/App/player/scripts"), "", @("App\player\scripts\ghost.lua")),
    @("Music as own folder",       @("2", "DELETE", ""), "all", "but for Ghost Engine in it", @("R/Music", "R/Mine")),
    @("a file in use",             @("2", "DELETE", ""), "locked", "were not touched", @())
)

try {
    New-Item -ItemType Directory $work | Out-Null
    # Five at a time: each is a PowerShell of its own, with a PC of its own.
    $n = 0
    $runs = foreach ($case in $cases) {
        $n++
        $name, $typed, $goes, $said, $folders, $switch, $kept = $case
        $root = "$work\$id-$n"
        New-Pc $root @($folders | ForEach-Object { $_ -replace '^R/', "$($root.Replace('\', '/'))/" })
        $in = "$work\$n.in"; $out = "$work\$n.out"; $err = "$work\$n.err"
        # The console's own code page: that is what is read from a file.
        [System.IO.File]::WriteAllText($in, (@($typed | ForEach-Object { "$_`r`n" }) -join ""), [Console]::InputEncoding)
        if ($name.Contains($tr) -and -not [System.IO.File]::ReadAllText($in, [Console]::InputEncoding).Contains($tr)) { Write-Host "  skip  $name  (not in this console's code page)" -ForegroundColor DarkGray; $skipped++; continue }
        $lock = if ($goes -eq "locked") { [System.IO.File]::Open("$root\App\app\GhostEngine.exe", "Open", "Read", "None") }
        $line = "-NoProfile -ExecutionPolicy Bypass -File `"$root\App\update\uninstall.ps1`" -TryRoot `"$root`" $switch"
        $p = Start-Process powershell.exe -PassThru -NoNewWindow -RedirectStandardInput $in -RedirectStandardOutput $out -RedirectStandardError $err -ArgumentList $line
        $null = $p.Handle
        if ($n % 5 -eq 0) { $p.WaitForExit(60000) | Out-Null }
        [pscustomobject]@{ Case = $case; Process = $p; N = $n; Root = $root; Lock = $lock }
    }
    foreach ($run in $runs) {
        $name, $typed, $goes, $said, $folders, $switch, $kept = $run.Case
        $n = $run.N; $root = $run.Root; $p = $run.Process; $out = "$work\$n.out"; $err = "$work\$n.err"
        if (-not $p.WaitForExit(60000)) { $p.Kill() }
        if ($run.Lock) { $run.Lock.Close() }

        $wrong = New-Object System.Collections.Generic.List[string]
        $must = { param($files, $there, $why) foreach ($f in $files) { if ((Test-Path -LiteralPath "$root\$f") -ne $there) { $wrong.Add("$f $why") } } }
        $exit = if ($goes -eq "locked") { 1 } else { 0 }
        if ($p.ExitCode -ne $exit) { $wrong.Add("exit $($p.ExitCode)") }
        & $must $always $true "is gone"
        if ($kept) { & $must $kept $true "is gone, a folder the user added" }
        & $must @($lists | Where-Object { $_ -notin $kept }) ($goes -ne "all") $(if ($goes -eq "all") { "is still there" } else { "is gone" })
        & $must @($data | Where-Object { $_ -notin $kept }) ($goes -ne "all") $(if ($goes -eq "all") { "is still there" } else { "is gone" })
        if ((Test-Path (Key $root)) -ne ($goes -ne "all")) { $wrong.Add("the settings") }
        if (-not (Test-Path "HKCU:\Software\GhostTry\$id-$n\Neighbour")) { $wrong.Add("the neighbour's settings are gone") }
        if ($goes -eq "none") { & $must $own $true "is gone" }
        if ($goes -in "app", "all") { & $must $own $false "is still there"; if (-not $kept -and (Test-Path "$root\App")) { $wrong.Add("the app's folder is still there") } }
        if ($goes -eq "locked") { & $must "App\update\uninstall.ps1", "App\player\scripts\ghost.lua" $true "is gone, so it can't be run again" }
        $text = "$(Get-Content $out -Raw)$(Get-Content $err -Raw)"
        if (-not ($text -replace '\s+', ' ').Contains($said)) { $wrong.Add("it did not say '$said'") }
        if (Get-Content $err -Raw) { $wrong.Add("an error was printed") }
        if ($goes -eq "all") {
            # Shown as a file each or as the folder they were in.
            $inBin = @((New-Object -ComObject Shell.Application).Namespace(10).Items() | Where-Object { "$($_.ExtendedProperty('System.Recycle.DeletedFrom'))\" -like "$root\Music\*" })
            if (-not $inBin.Count) { $wrong.Add("the playlists are not in the Recycle Bin") }
        }
        if ($wrong.Count) { $bad++; Write-Host "  FAIL  $name  $($wrong -join '; ')" -ForegroundColor Red; Write-Host $text }
        else { Write-Host "  ok    $name  ($goes)" -ForegroundColor Green }
    }

    # -TryRoot must never be a way to the real ones.
    Put "$work\real\App\app\GhostEngine.exe"
    & cmd /c "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$script`" -Unattended -InstallDir `"$work\real\App`" -TryRoot `"$work\real`" >nul 2>&1"
    if ($LASTEXITCODE -and (Test-Path "$work\real\App\app\GhostEngine.exe")) { Write-Host "  ok    -TryRoot only where it is marked" -ForegroundColor Green }
    else { $bad++; Write-Host "  FAIL  -TryRoot took a folder that is not marked for it" -ForegroundColor Red }
} finally {
    # What was made up goes from the Recycle Bin too: by this run's own name.
    foreach ($item in @((New-Object -ComObject Shell.Application).Namespace(10).Items() | Where-Object { "$($_.ExtendedProperty('System.Recycle.DeletedFrom'))" -like "$work\*" })) {
        $r = $item.Path
        if ((Split-Path $r -Leaf) -like '$R*') {
            Remove-Item -LiteralPath $r -Recurse -Force -ErrorAction SilentlyContinue
            Remove-Item -LiteralPath (Join-Path (Split-Path $r -Parent) ('$I' + (Split-Path $r -Leaf).Substring(2))) -Force -ErrorAction SilentlyContinue
        }
    }
    # Links first, as links.
    Get-ChildItem $work -Recurse -Force -Directory -Attributes ReparsePoint -ErrorAction SilentlyContinue | ForEach-Object { [System.IO.Directory]::Delete($_.FullName, $false) }
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item "HKCU:\Software\GhostTry" -Recurse -Force -ErrorAction SilentlyContinue
}
if ($bad) { Write-Host "::error::uninstall's screen: $bad checks failed"; exit 1 }
Write-Host "  uninstall's screen: all $($cases.Count - $skipped) answers right" -ForegroundColor Green
exit 0   # the last try above is refused on purpose, and leaves its exit code
