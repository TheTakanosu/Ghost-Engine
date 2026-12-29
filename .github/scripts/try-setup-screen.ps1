# =============================================================================
#  Answers setup's one screen the way people do, wrongly too, and checks what
#  it would install where. Nothing is downloaded or installed (-PlanOnly).
# =============================================================================
#  Before 1.8.7 a drive that was not there, a letter Windows does not take or
#  Program Files ended setup, and "games" or "C:mpvx" went into whatever
#  folder was current. Setup now says why and asks again.
#
#  Run with Windows PowerShell 5.1, which is what install.bat uses.
# =============================================================================
$ErrorActionPreference = "Stop"
if (-not $env:GHOST_LANG) { $env:GHOST_LANG = "en" }   # what is looked for is
$setup = Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "lib\install.ps1"
$work = Join-Path $env:SystemDrive ("\ghost-screen-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$drive = "QRSTUVW".ToCharArray() | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -First 1
$none = "XYZ".ToCharArray() | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -First 1
$sys = $env:SystemDrive
$bad = 0

New-Item -ItemType Directory "$work\start", "$work\full", "$work\own", "$work\ours\scripts", "$work\half", "$work\shut", "$work\disk", "$work\empty" | Out-Null
"x" | Set-Content "$work\full\photo.txt"; "x" | Set-Content "$work\own\mpv.exe"; "x" | Set-Content "$work\ours\scripts\ghost.lua"
"x" | Set-Content "$work\half\.ghost-engine"; "x" | Set-Content "$work\half\mpv.exe"; "x" | Set-Content "$work\afile"
& icacls "$work\shut" /deny "*S-1-1-0:(W,AD,WD)" | Out-Null
& subst "$($drive):" "$work\disk"

# Name, folder it starts with ("" = none given), what is typed, the folder it
# must end with ("" = nothing), what must have been said, and the choices.
$cases = @(
    @("Enter alone",          "$work\start\mpv", @(""), "$work\start\mpv", "", "discord=True desktop=True"),
    @("Q",                    "$work\start\mpv", @("q"), "", "Nothing was installed", ""),
    @("a wrong key",          "$work\start\mpv", @("x", ""), "$work\start\mpv", "Enter, C or Q", ""),
    @("no card, no shortcut", "$work\start\mpv", @("c", "2", "3", "", ""), "$work\start\mpv", "", "discord=False desktop=False"),
    @("there and back",       "$work\start\mpv", @("c", "2", "2", "", ""), "$work\start\mpv", "", "discord=True desktop=True"),
    @("a drive's letter",     "$work\start\mpv", @("c", "1", "$drive", "", ""), "$($drive):\Ghost Engine", "", ""),
    @("a drive with colon",   "$work\start\mpv", @("c", "1", "$($drive):", "", ""), "$($drive):\Ghost Engine", "", ""),
    @("a drive's root",       "$work\start\mpv", @("c", "1", "$($drive):\", "", ""), "$($drive):\Ghost Engine", "", ""),
    @("quotes and slashes",   "$work\start\mpv", @("c", "1", "`"$work/start/a b/`"", "", ""), "$work\start\a b", "", ""),
    @("Enter keeps it",       "$work\start\mpv", @("c", "1", "", "", ""), "$work\start\mpv", "", ""),
    @("no such drive",        "$work\start\mpv", @("c", "1", "$($none):\mpv", "$work\start\b", "", ""), "$work\start\b", "There is no drive", ""),
    @("a bad letter",         "$work\start\mpv", @("c", "1", "$sys\a?b", "$work\start\b", "", ""), "$work\start\b", "can't have any of", ""),
    @("a kept name",          "$work\start\mpv", @("c", "1", "$sys\con\mpv", "$work\start\b", "", ""), "$work\start\b", "keeps the name", ""),
    @("only a name",          "$work\start\mpv", @("c", "1", "games", "$work\start\b", "", ""), "$work\start\b", "whole path", ""),
    @("a missing slash",      "$work\start\mpv", @("c", "1", "$($sys)mpvx", "$work\start\b", "", ""), "$work\start\b", "whole path", ""),
    @("a network folder",     "$work\start\mpv", @("c", "1", "\\pc\share", "$work\start\b", "", ""), "$work\start\b", "network folder", ""),
    @("Program Files",        "$work\start\mpv", @("c", "1", "$env:ProgramFiles\Ghost", "$work\start\b", "", ""), "$work\start\b", "administrator", ""),
    @("climbing into it",     "$work\start\mpv", @("c", "1", "$sys\x\..\Windows\mpv", "$work\start\b", "", ""), "$work\start\b", "administrator", ""),
    @("a file",               "$work\start\mpv", @("c", "1", "$work\afile", "$work\start\b", "", ""), "$work\start\b", "is a file", ""),
    @("no right to write",    "$work\start\mpv", @("c", "1", "$work\shut\mpv", "$work\start\b", "", ""), "$work\start\b", "let you write", ""),
    @("somebody's files",     "$work\start\mpv", @("c", "1", "$work\full", "", "", ""), "$work\full\Ghost Engine", "not Ghost Engine's", ""),
    @("somebody's own mpv",   "$work\own", @(""), "$work\own-ghost", "not Ghost Engine's", ""),
    @("an empty folder",      "$work\empty", @(""), "$work\empty", "", "again=False"),
    @("Ghost Engine's own",   "$work\ours", @(""), "$work\ours", "over the one", "again=True"),
    @("stopped half way",     "$work\half", @(""), "$work\half", "over the one", "again=True")
)
try {
    $before = (Get-ChildItem $work -Recurse -Force -Name) -join "|"
    # All at once: each is a PowerShell of its own, waiting on nothing.
    $n = 0
    $runs = foreach ($case in $cases) {
        $n++
        # A folder each: one would find the other's try-out file in it.
        foreach ($i in 1, 3) { $case[$i] = $case[$i].Replace("\start\", "\start\$n\") }
        $case[2] = @($case[2] | ForEach-Object { $_.Replace("\start\", "\start\$n\").Replace("/start/", "/start/$n/") })
        [System.IO.File]::WriteAllText("$env:TEMP\ghost-screen-$n.in", (($case[2] -join "`r`n") + "`r`n"))
        $p = Start-Process powershell.exe -PassThru -NoNewWindow -RedirectStandardInput "$env:TEMP\ghost-screen-$n.in" `
            -RedirectStandardOutput "$env:TEMP\ghost-screen-$n.out" -RedirectStandardError "$env:TEMP\ghost-screen-$n.err" `
            -ArgumentList "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$setup`"", "-PlanOnly", "-InstallDir", "`"$($case[1])`""
        $null = $p.Handle
        # Five at a time; those that end in the drive's one folder, one by one.
        if ($n % 5 -eq 0 -or $case[3] -like "$($drive):*") { $p.WaitForExit(60000) | Out-Null }
        [pscustomobject]@{ Case = $case; Process = $p; N = $n }
    }
    foreach ($run in $runs) {
        $name, $null, $null, $want, $said, $choices = $run.Case
        if (-not $run.Process.WaitForExit(60000)) { $run.Process.Kill() }
        $out = (Get-Content "$env:TEMP\ghost-screen-$($run.N).out" -Raw) + (Get-Content "$env:TEMP\ghost-screen-$($run.N).err" -Raw)
        $plan = if ($out -match '(?m)^PLAN (.+?)\s*$') { $Matches[1] } else { "" }
        $dir = if ($plan -match '^dir=(.*?) discord=') { $Matches[1] } else { "" }
        $flat = $out -replace '\s+', ' '
        $ok = $dir -eq $want -and $run.Process.ExitCode -eq 0 -and (-not $said -or $flat.Contains($said)) -and (-not $choices -or $plan.Contains($choices))
        if ($ok) { Write-Host "  ok    $name  $dir" -ForegroundColor Green }
        else { $bad++; Write-Host "  FAIL  $name  got '$plan', wanted '$want' $choices, exit $($run.Process.ExitCode)" -ForegroundColor Red; Write-Host $out }
        Remove-Item "$env:TEMP\ghost-screen-$($run.N).*" -Force -ErrorAction SilentlyContinue
    }
    if (((Get-ChildItem $work -Recurse -Force -Name) -join "|") -eq $before) { Write-Host "  ok    nothing was left behind" -ForegroundColor Green }
    else { $bad++; Write-Host "  FAIL  looking left something behind: $((Get-ChildItem $work -Recurse -Force -Name) -join ', ')" -ForegroundColor Red }
} finally {
    & subst "$($drive):" /d
    & icacls "$work\shut" /remove:d "*S-1-1-0" | Out-Null
    Remove-Item $work -Recurse -Force
}
if ($bad) { Write-Host "::error::setup's screen: $bad checks failed"; exit 1 }
Write-Host "  setup's screen: all $($cases.Count) answers right" -ForegroundColor Green
