# =============================================================================
#  Updates an install of the last release to the release being built, with
#  the last release's own update.ps1, before anything is published.
# =============================================================================
#  The update.ps1 people have is the one that will install this release; if
#  this release's files trip it up, nobody on the old version can be reached
#  again (Batin's rule: no update may ever ask for a fresh install). So the
#  old release is laid out as an install, its update.ps1 is pointed at this
#  release's files through -Feed, and afterwards the install must hold
#  exactly this release: its VERSION, its app, its scripts, with what the
#  user changed in mpv.conf and their cookies left alone. A second run must
#  find nothing to do.
#
#  release.yml runs it under Windows PowerShell 5.1 (what update.bat starts)
#  and PowerShell 7. Exit code 1 on any difference: no draft is made.
# =============================================================================
param(
    [Parameter(Mandatory)] [string]$OldDir,   # the last release's Ghost-Engine-MPV-Setup.zip and GhostEngine-win64.zip
    [Parameter(Mandatory)] [string]$OldTag,   # v1.5.0
    [Parameter(Mandatory)] [string]$NewDir,   # this build's dist folder
    [Parameter(Mandatory)] [string]$NewTag,   # v1.6.0, or anything for a run without a tag
    [ValidateSet("powershell", "pwsh")] [string]$Shell = "powershell"
)
$ErrorActionPreference = "Stop"
$env:GHOST_LANG = "en"   # what is looked for in the output is
$ProgressPreference = "SilentlyContinue"

$problems = New-Object System.Collections.Generic.List[string]
function Fail([string]$What) { $problems.Add($What); Write-Host "  FAIL  $What" -ForegroundColor Red }
function Pass([string]$What) { Write-Host "  ok    $What" -ForegroundColor Green }
function Core([string]$Tag) { [version](($Tag -replace '^v', '') -replace '[-+].*$', '') }
function Hash([string]$Path) { (Get-FileHash $Path -Algorithm SHA256).Hash.ToLower() }

$work = Join-Path ([System.IO.Path]::GetTempPath()) ("ghost-try-update-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$inst = Join-Path $work "install"
New-Item -ItemType Directory -Force $inst | Out-Null
try {
    # -- the last release, laid out as install.ps1 leaves it --------------------
    $oldSetup = Join-Path $work "old-setup"
    Expand-Archive (Join-Path $OldDir "Ghost-Engine-MPV-Setup.zip") $oldSetup -Force
    Copy-Item (Join-Path $oldSetup "mpv\*") $inst -Recurse -Force
    Copy-Item (Join-Path $oldSetup "mpv\mpv.conf") (Join-Path $inst ".mpv.conf.shipped") -Force
    Expand-Archive (Join-Path $OldDir "GhostEngine-win64.zip") $inst -Force
    [System.IO.File]::WriteAllText((Join-Path $inst "VERSION"), ($OldTag -replace '^v', '') + "`n")
    # What a user has made their own: a setting changed, a line added, cookies.
    $conf = Join-Path $inst "mpv.conf"
    $text = Get-Content $conf -Raw
    if ($text -match '(?m)^volume=') { $text = $text -replace '(?m)^volume=.*$', 'volume=37' }
    else { $text += "`nvolume=37`n" }
    [System.IO.File]::WriteAllText($conf, $text.TrimEnd() + "`nsub-font-size=41`n")
    $cookies = Join-Path $inst "cookies.txt"
    [System.IO.File]::WriteAllText($cookies, "# Netscape HTTP Cookie File`n.youtube.com`tTRUE`t/`tTRUE`t0`tCI`ttry-update`n")
    $cookiesHash = Hash $cookies
    Write-Host "  laid out $OldTag in $inst"

    # -- this release, as the feed update.ps1 reads instead of GitHub -----------
    # A tag that is not past the old one (a run before VERSION was raised)
    # stands in as 99.0.0, and a pre-release as its plain version: what is
    # tried is the update path, which treats both the same.
    $feedTag = "v" + (Core $NewTag)
    if ((Core $feedTag) -le (Core $OldTag)) { $feedTag = "v99.0.0" }
    # The old release is listed too, newest first, as GitHub lists them: with
    # one release alone Windows PowerShell's function return made it a single
    # object without a Count, and "Already current" was never said.
    # Served over HTTP from here, as GitHub serves them: PowerShell 7's
    # Invoke-WebRequest refuses file:// (the 1.6.0 run failed on that alone).
    $served = Join-Path $work "served"
    $python = @("python", "py") | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
    if (-not $python) { throw "no Python to serve the files with" }
    $port = Get-Random -Minimum 20000 -Maximum 40000
    function Release-From([string]$Dir, [string]$Tag) {
        $assets = @()
        $folder = Join-Path $served ($Tag -replace '[^\w.]', '')
        New-Item -ItemType Directory -Force $folder | Out-Null
        foreach ($name in "Ghost-Engine-MPV-Setup.zip", "GhostEngine-win64.zip", "SHA256SUMS", "update.ps1") {
            $file = Join-Path $Dir $name
            if (-not (Test-Path $file)) { if ($name -notin "SHA256SUMS", "update.ps1") { throw "$file is missing" } else { continue } }
            Copy-Item $file $folder
            $uri = "http://127.0.0.1:$port/$(Split-Path $folder -Leaf)/$name"
            $assets += [pscustomobject]@{ name = $name; browser_download_url = $uri; url = $uri; digest = "sha256:$(Hash $file)" }
        }
        [pscustomobject]@{
            tag_name = $Tag; name = $Tag; draft = $false; prerelease = $false
            html_url = "https://github.com/TheTakanosu/Ghost-Engine/releases/tag/$Tag"; assets = $assets
        }
    }
    $feed = Join-Path $work "feed.json"
    ConvertTo-Json @((Release-From $NewDir $feedTag), (Release-From $OldDir $OldTag)) -Depth 5 | Set-Content $feed -Encoding utf8
    $server = Start-Process $python -ArgumentList "-m", "http.server", "$port", "--bind", "127.0.0.1", "--directory", "`"$served`"" `
                                    -PassThru -WindowStyle Hidden
    $up = $false
    foreach ($i in 1..40) {
        try { Invoke-WebRequest "http://127.0.0.1:$port/" -UseBasicParsing -TimeoutSec 2 | Out-Null; $up = $true; break }
        catch { Start-Sleep -Milliseconds 250 }
    }
    if (-not $up) { throw "the local file server did not start on port $port" }
    Write-Host "  serving the releases' files at http://127.0.0.1:$port"

    # -- the old update.ps1 runs ------------------------------------------------
    $update = Join-Path $inst "update.ps1"
    # Windows PowerShell started from PowerShell 7 takes 7's module path and
    # can miss its own commands; the Update button starts it from the app.
    if ($Shell -eq "powershell") { $env:PSModulePath = [Environment]::GetEnvironmentVariable("PSModulePath", "Machine") }
    $check = & $Shell -NoProfile -ExecutionPolicy Bypass -File $update -Check -Only ghost -Feed $feed 2>&1 | Out-String
    $json = ($check -split "`r?`n" | Where-Object { $_ -match '^\{' } | Select-Object -Last 1)
    if ($json -and ($json | ConvertFrom-Json).ghost.newer) { Pass "-Check offers $feedTag" }
    else { Fail "-Check did not offer $feedTag : $check" }

    $out = & $Shell -NoProfile -ExecutionPolicy Bypass -File $update -Unattended -Only ghost -Feed $feed 2>&1 | Out-String
    Write-Host $out
    if ($out -match 'was not updated|update stopped|checksum mismatch') { Fail "update.ps1 reported a failure" }

    # -- the install now holds this release ---------------------------------------
    $version = (Get-Content (Join-Path $inst "VERSION") -Raw).Trim()
    if ($version -eq ($feedTag -replace '^v', '')) { Pass "VERSION is $version" } else { Fail "VERSION is '$version', not $($feedTag -replace '^v', '')" }

    $newApp = Join-Path $work "new-app"
    Expand-Archive (Join-Path $NewDir "GhostEngine-win64.zip") $newApp -Force
    $wrong = @(Get-ChildItem $newApp -Recurse -File | Where-Object {
        $there = Join-Path $inst $_.FullName.Substring($newApp.Length + 1)
        -not (Test-Path $there) -or (Hash $there) -ne (Hash $_.FullName)
    })
    if ($wrong.Count) { Fail "app files not this build's: $(($wrong | Select-Object -First 5).Name -join ', ')" }
    else { Pass "the app is this build's ($((Get-ChildItem $newApp -Recurse -File).Count) files)" }

    $newSetup = Join-Path $work "new-setup"
    Expand-Archive (Join-Path $NewDir "Ghost-Engine-MPV-Setup.zip") $newSetup -Force
    $payload = Join-Path $newSetup "mpv"
    $wrong = @(Get-ChildItem $payload -Recurse -File | Where-Object { $_.Name -notin "mpv.conf", "VERSION" } | Where-Object {
        $there = Join-Path $inst $_.FullName.Substring($payload.Length + 1)
        -not (Test-Path $there) -or (Hash $there) -ne (Hash $_.FullName)
    })
    if ($wrong.Count) { Fail "scripts not this release's: $(($wrong | Select-Object -First 5).Name -join ', ')" }
    else { Pass "update.ps1, scripts and the rest are this release's" }

    $confNow = Get-Content $conf -Raw
    if ($confNow -match '(?m)^volume=37\s*$' -and $confNow -match '(?m)^sub-font-size=41\s*$') { Pass "the user's mpv.conf lines stayed" }
    else { Fail "the user's mpv.conf lines were lost" }
    if ((Test-Path $cookies) -and (Hash $cookies) -eq $cookiesHash) { Pass "cookies.txt untouched" } else { Fail "cookies.txt changed or gone" }

    # -- and the new update.ps1 finds nothing more to do ------------------------
    $again = & $Shell -NoProfile -ExecutionPolicy Bypass -File $update -Unattended -Only ghost -Feed $feed 2>&1 | Out-String
    if ($again -match 'Already current') { Pass "a second run is already current" } else { Fail "a second run did not say Already current: $again" }

    # -- this release's own update.ps1: undone when it breaks, back on request,
    #    and a newer one taken from the release (1.8.6) --------------------------
    $new = Join-Path $payload "update.ps1"
    if ((Get-Content $new -Raw) -match 'Restore-Previous') {
        $oldApp = Join-Path $work "old-app"
        Expand-Archive (Join-Path $OldDir "GhostEngine-win64.zip") $oldApp -Force
        function Is-Old([string]$Dir) {
            $bad = @(Get-ChildItem $oldApp -Recurse -File | Where-Object {
                $there = Join-Path $Dir $_.FullName.Substring($oldApp.Length + 1)
                -not (Test-Path $there) -or (Hash $there) -ne (Hash $_.FullName) })
            $bad += @(Get-ChildItem (Join-Path $oldSetup "mpv") -Recurse -File | Where-Object { $_.Name -notin "mpv.conf", "VERSION" } | Where-Object {
                $there = Join-Path $Dir $_.FullName.Substring((Join-Path $oldSetup "mpv").Length + 1)
                -not (Test-Path $there) -or (Hash $there) -ne (Hash $_.FullName) })
            if ($bad.Count) { return ($bad | Select-Object -First 5).Name -join ', ' }
            if ((Get-Content (Join-Path $Dir "VERSION") -Raw).Trim() -ne ($OldTag -replace '^v', '')) { return "VERSION" }
            return ""
        }
        $second = Join-Path $work "second"
        New-Item -ItemType Directory -Force $second | Out-Null
        Copy-Item (Join-Path $oldSetup "mpv\*") $second -Recurse -Force
        Copy-Item (Join-Path $oldSetup "mpv\mpv.conf") (Join-Path $second ".mpv.conf.shipped") -Force
        Copy-Item (Join-Path $oldApp "*") $second -Recurse -Force
        [System.IO.File]::WriteAllText((Join-Path $second "VERSION"), ($OldTag -replace '^v', '') + "`n")
        $confBefore = Join-Path $second "mpv.conf"
        [System.IO.File]::WriteAllText($confBefore, (Get-Content $confBefore -Raw).TrimEnd() + "`nsub-font-size=41`n")
        $confHash = Hash $confBefore

        # A file held open by something else: the copy breaks half way.
        $held = [System.IO.File]::Open((Join-Path $second "Qt6Widgets.dll"), "Open", "Read", "Read")
        try { $broke = & $Shell -NoProfile -ExecutionPolicy Bypass -File $new -Own -Root $second -Unattended -Only ghost -Feed $feed 2>&1 | Out-String }
        finally { $held.Dispose() }
        $off = Is-Old $second
        if ($broke -match 'back as it was' -and -not $off -and (Hash $confBefore) -eq $confHash) { Pass "an update that breaks is undone" }
        else { Fail "a broken update was not undone ($off): $broke" }

        $done = & $Shell -NoProfile -ExecutionPolicy Bypass -File $new -Own -Root $second -Unattended -Only ghost -Feed $feed 2>&1 | Out-String
        if ((Get-Content (Join-Path $second "VERSION") -Raw).Trim() -ne ($feedTag -replace '^v', '')) { Fail "the update after it did not land: $done" }
        [System.IO.File]::WriteAllText($confBefore, (Get-Content $confBefore -Raw).TrimEnd() + "`nsub-color=1/1/0`n")
        $went = & $Shell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $second "update.ps1") -Back -Unattended 2>&1 | Out-String
        $off = Is-Old $second
        if (-not $off -and (Get-Content $confBefore -Raw) -match 'sub-color') { Pass "-Back is $OldTag again, mpv.conf kept" }
        else { Fail "-Back did not bring $OldTag back ($off): $went" }

        # An updater unlike the published one hands over to that one, and one
        # that fails its checksum is not used.
        $stale = Join-Path $second "update.ps1"
        [System.IO.File]::WriteAllText($stale, (Get-Content $new -Raw) + "`n# stale`n")
        if (Test-Path (Join-Path $NewDir "update.ps1")) {
            $bad = Join-Path $work "feed-bad.json"
            (Get-Content $feed -Raw) -replace ('sha256:' + (Hash (Join-Path $NewDir "update.ps1"))), ('sha256:' + ('0' * 64)) | Set-Content $bad -Encoding utf8
            $kept = & $Shell -NoProfile -ExecutionPolicy Bypass -File $stale -Unattended -Only none -Feed $bad 2>&1 | Out-String
            if ($kept -match 'going on with this one') { Pass "an updater with a wrong checksum is refused" } else { Fail "a bad updater was not refused: $kept" }
            $handed = & $Shell -NoProfile -ExecutionPolicy Bypass -File $stale -Unattended -Only ghost -Feed $feed 2>&1 | Out-String
            if ($handed -match 'using that one' -and (Get-Content (Join-Path $second "VERSION") -Raw).Trim() -eq ($feedTag -replace '^v', '')) {
                Pass "a stale updater hands over to the published one"
            } else { Fail "the published updater did not take over: $handed" }
        }

        # An install in folders (1.9.1): each file goes to its own, a broken
        # update is undone and -Back works there too. From a release behind
        # this one, made of this one's files with one of each kind changed.
        if ((Get-Content $new -Raw) -match 'function Name-Here') {
            $third = Join-Path $work "in folders"
            $ofUpdate = "update.ps1", "update.bat", "uninstall.ps1", "conf-merge.ps1", "VERSION"
            New-Item -ItemType Directory -Force "$third\app", "$third\player", "$third\update", "$third\tools" | Out-Null
            Copy-Item (Join-Path $newApp "*") "$third\app" -Recurse
            Get-ChildItem $payload | ForEach-Object { Copy-Item $_.FullName $(if ($_.Name -in $ofUpdate) { "$third\update" } else { "$third\player" }) -Recurse }
            "not mpv" | Set-Content "$third\player\mpv.exe"
            Copy-Item "$third\player\mpv.conf" "$third\player\.mpv.conf.shipped"
            [System.IO.File]::WriteAllText("$third\update\VERSION", "0.9.0`n")
            foreach ($old in "app\Qt6Svg.dll", "player\scripts\ghost.lua", "update\update.bat") { "old" | Set-Content "$third\$old" }
            Add-Content "$third\player\mpv.conf" "sub-font-size=41"
            $olds = @{}; Get-ChildItem $third -Recurse -File | ForEach-Object { $olds[$_.FullName] = Hash $_.FullName }
            function Changed { @($olds.Keys | Where-Object { -not (Test-Path $_) -or (Hash $_) -ne $olds[$_] }) }
            $run = { & $Shell -NoProfile -ExecutionPolicy Bypass -File "$third\update\update.ps1" @args 2>&1 | Out-String }

            $held = [System.IO.File]::Open("$third\app\Qt6Widgets.dll", "Open", "Read", "Read")
            try { $broke = & $run -Unattended -Only ghost -Feed $feed } finally { $held.Dispose() }
            $off = @(Changed)
            if ($broke -match 'back as it was' -and -not $off.Count) { Pass "in folders: an update that breaks is undone" } else { Fail "in folders: not undone ($off): $broke" }

            $done = & $run -Unattended -Only ghost -Feed $feed
            $wrong = @(Get-ChildItem $newApp -Recurse -File | Where-Object { (Hash $_.FullName) -ne (Hash ("$third\app" + $_.FullName.Substring($newApp.Length))) })
            $wrong += @(Get-ChildItem $payload -Recurse -File | Where-Object { $_.Name -notin "mpv.conf", "VERSION" } | Where-Object {
                $name = $_.FullName.Substring($payload.Length + 1)
                $there = Join-Path $third $(if ($name -in $ofUpdate) { "update\$name" } else { "player\$name" })
                -not (Test-Path $there) -or (Hash $there) -ne (Hash $_.FullName) })
            $loose = @(Get-ChildItem $third -File -Force)
            if (-not $wrong.Count -and -not $loose.Count -and (Get-Content "$third\update\VERSION" -Raw).Trim() -eq ($feedTag -replace '^v', '') -and
                (Get-Content "$third\player\mpv.conf" -Raw) -match 'sub-font-size=41') { Pass "in folders: updated, each file in its own" }
            else { Fail "in folders: wrong $($wrong.Name -join ', '), loose $($loose.Name -join ', '): $done" }

            $went = & $run -Back -Unattended
            $off = @(Changed)
            if (-not $off.Count) { Pass "in folders: -Back" } else { Fail "in folders: -Back left $($off -join ', '): $went" }
        }
    }
} finally {
    if ($server -and -not $server.HasExited) { Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Milliseconds 300
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}

if ($problems.Count) {
    Write-Host "::error::updating $OldTag to this release with $Shell failed: $($problems -join '; ')"
    exit 1
}
Write-Host "  $OldTag -> $feedTag with $Shell : all checks passed" -ForegroundColor Green
