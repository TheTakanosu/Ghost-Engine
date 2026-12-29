# =============================================================================
#  Removes what install.ps1 put in place. Run by uninstall.bat of the setup,
#  and from the install's own update folder by Windows' Installed apps.
# =============================================================================
#  Deliberately narrow: it deletes the install folder and nothing else. No
#  registry sweep, no "clean up related files" - an uninstaller that goes
#  looking for things to delete is how people lose data they wanted.
# =============================================================================
param([string]$InstallDir = "$env:LOCALAPPDATA\Programs\Ghost Engine", [switch]$Unattended)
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

function Say([string]$T, [string]$C = "Gray") { Write-Host "  $T" -ForegroundColor $C }

Write-Host ""
Say (L "Ghost Engine MPV - uninstall" "Ghost Engine - kaldırma") "Magenta"
Write-Host ""

# Setup can put it anywhere: this script's own place in it says where, or the
# Start menu shortcut it made.
$above = Split-Path $PSScriptRoot -Parent
if ((Split-Path $PSScriptRoot -Leaf) -eq "update" -and (Test-Path (Join-Path $above "player"))) {
    if (-not $PSBoundParameters.ContainsKey("InstallDir")) { $InstallDir = $above }
} elseif (-not $PSBoundParameters.ContainsKey("InstallDir")) {
    try {
        $exe = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath("Programs")) "Ghost Engine.lnk")).TargetPath
        if ($exe -and (Split-Path $exe -Leaf) -eq "GhostEngine.exe" -and (Test-Path -LiteralPath $exe)) {
            $InstallDir = Split-Path $exe -Parent
            if ((Split-Path $InstallDir -Leaf) -eq "app" -and (Test-Path (Join-Path $InstallDir "..\player"))) { $InstallDir = Split-Path $InstallDir -Parent }
        }
    } catch { }
}

if (-not (Test-Path $InstallDir)) { Say (L "Nothing installed at $InstallDir" "$InstallDir konumunda kurulu bir şey yok") "Yellow"; exit 0 }

Say (L "This will delete: $InstallDir" "Silinecek klasör: $InstallDir")
Say (L "Anything you put in that folder yourself goes with it." "O klasöre kendin koyduğun her şey de onunla gider.") "Yellow"
if (-not $Unattended) {
    $answer = Read-Host (L "  Type the word DELETE to confirm" "  Onaylamak için SIL yaz")
    if ("$answer".Trim() -notin "DELETE", "SIL", "SİL") { Say (L "Cancelled - nothing was removed." "Vazgeçildi - hiçbir şey silinmedi.") "Yellow"; exit 0 }
}

# The presence agent holds no lock on the folder, but it does keep running
# after mpv closes if it was started by hand; stop it so nothing lingers.
Get-CimInstance Win32_Process -Filter "Name LIKE 'python%'" |
    Where-Object { $_.CommandLine -like "*ghost_rpc*" } |
    ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }

$running = @(Get-Process GhostEngine, mpv, yt-dlp, node -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -like "$([WildcardPattern]::Escape($InstallDir))\*" })
$running | Stop-Process -Force -ErrorAction SilentlyContinue
$running | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
# The shortcuts install.bat made, by name, only where they point into the folder.
foreach ($place in [Environment]::GetFolderPath("Programs"), [Environment]::GetFolderPath("Desktop")) {
    $lnk = Join-Path $place "Ghost Engine.lnk"
    if ((Test-Path $lnk) -and (New-Object -ComObject WScript.Shell).CreateShortcut($lnk).TargetPath -like "$([WildcardPattern]::Escape($InstallDir))\*") {
        Remove-Item $lnk -Force
        Say (L "removed $lnk" "$lnk silindi") "DarkGray"
    }
}

$mpv = Join-Path $InstallDir "player\mpv.exe"
if (-not (Test-Path $mpv)) { $mpv = Join-Path $InstallDir "mpv.exe" }   # from before 1.9.1
# Waited for: mpv.exe is a windowed program, so calling it straight returned
# at once and the folder was then deleted under it ("access denied").
if (Test-Path $mpv) {
    Start-Process $mpv -ArgumentList "--unregister" -Wait -WindowStyle Hidden
    Say (L "file associations removed" "dosya ilişkilendirmeleri kaldırıldı") "DarkGray"
}

# A folder a window or this script's own shell stands in cannot go.
Set-Location $env:SystemRoot
Remove-Item -LiteralPath $InstallDir -Recurse -Force
# Its line in Installed apps, and its start with Windows: this install's only.
$inside = "*$([WildcardPattern]::Escape($InstallDir))\*"
$listed = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Ghost Engine"
$starts = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
if ((Get-ItemProperty $listed -ErrorAction SilentlyContinue).UninstallString -like $inside) { Remove-Item $listed -Recurse -Force -ErrorAction SilentlyContinue }
if ((Get-ItemProperty $starts -ErrorAction SilentlyContinue)."Ghost Engine" -like $inside) { Remove-ItemProperty $starts "Ghost Engine" -ErrorAction SilentlyContinue }
Say (L "removed $InstallDir" "$InstallDir silindi") "Green"
Write-Host ""
if (-not $Unattended) { Read-Host (L "  Press Enter to close" "  Kapatmak için Enter'a bas") | Out-Null }
