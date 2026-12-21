# Shadow of the Colossus VR mod: the installer behind install.cmd.
# Finds the port 1.2.38 on this PC (or asks for it), then builds the VR game here with the port's own tools and
# Python, from what the port made from the player's own disc. Nothing is downloaded. The port is only read; the one
# file written outside build\ is port-path.txt in the mod's folder (and a desktop shortcut, if the player says yes).
# Test switches: SOTC_INSTALL_SEARCH (folders to search, separated by ;), SOTC_INSTALL_NO_PICKER=1 (typed path
# instead of the folder window), SOTC_INSTALL_NO_PAUSE=1 (no "press Enter" at the end).
param([string]$Given = "")

$ErrorActionPreference = "Stop"
$Mod = Split-Path -Parent $PSScriptRoot
$BuildId = "a498a90c857ae6361d0d8e92"   # the port 1.2.38 with the USA disc
$Exe = "ShadowOfTheColossusPC.exe"

function Ask([string]$prompt) { Write-Host -NoNewline $prompt; $line = [Console]::In.ReadLine(); if ($null -eq $line) { return "" }; return $line.Trim().Trim('"') }
function Finish([int]$code) {
    if ($env:SOTC_INSTALL_NO_PAUSE -ne "1") { [void](Ask "`nPress Enter to close.") }
    exit $code
}

# What a folder is: "ok", or the reason it can't be used.
function Check-Port([string]$dir) {
    if (-not $dir -or -not (Test-Path -LiteralPath (Join-Path $dir $Exe))) { return "$Exe is not in this folder. Pick the folder that holds it." }
    $version = "unknown"
    try { $version = (Get-Content -LiteralPath (Join-Path $dir "release.json") -Raw | ConvertFrom-Json).version } catch {}
    if ($version -ne "1.2.38") { return "This is the port $version. The mod needs the port 1.2.38 exactly (see the README)." }
    if (Test-Path -LiteralPath (Join-Path $dir "data\builds\$BuildId\complete.json")) { return "ok" }
    if (Test-Path -LiteralPath (Join-Path $dir "data\builds")) {
        return "The port built the game from a different disc. The mod needs the USA disc (SCUS-97472)."
    }
    return "The port has not built the game from your disc yet. Open $Exe, import your disc, let it finish, then run install.cmd again."
}

# The places a downloaded port usually ends up; a few levels deep only, never the whole disk.
function Find-Ports {
    $roots = @()
    if ($env:SOTC_INSTALL_SEARCH) { $roots = $env:SOTC_INSTALL_SEARCH -split ";" }
    else {
        $home_ = [Environment]::GetFolderPath("UserProfile")
        $roots += Join-Path $home_ "Downloads"
        $roots += [Environment]::GetFolderPath("Desktop")
        $roots += [Environment]::GetFolderPath("MyDocuments")
        $roots += Split-Path -Parent $Mod
        foreach ($drive in [IO.DriveInfo]::GetDrives()) {
            if ($drive.DriveType -eq "Fixed" -and $drive.IsReady) { $roots += Join-Path $drive.RootDirectory.FullName "Games" }
        }
    }
    $found = @()
    foreach ($root in ($roots | Where-Object { $_ } | Select-Object -Unique)) {
        if (-not (Test-Path -LiteralPath $root)) { continue }
        # A walk three folders deep that also goes into folder links (Get-ChildItem -Recurse skips them).
        $level = @($root)
        for ($depth = 0; $depth -le 3 -and $level.Count; $depth++) {
            $next = @()
            foreach ($dir in $level) {
                if ($dir.StartsWith($Mod, [StringComparison]::OrdinalIgnoreCase)) { continue }   # the mod's own folder
                if ([IO.File]::Exists((Join-Path $dir $Exe))) { $found += $dir; continue }
                if ($depth -lt 3) { try { $next += [IO.Directory]::GetDirectories($dir) } catch {} }
            }
            $level = $next
        }
    }
    return @($found | Select-Object -Unique)
}

function Pick-Folder {
    if ($env:SOTC_INSTALL_NO_PICKER -ne "1") {
        try {
            Add-Type -AssemblyName System.Windows.Forms
            $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
            $dialog.Description = "Pick the Shadow of the Colossus PC port 1.2.38 folder (the one that holds $Exe)"
            $dialog.ShowNewFolderButton = $false
            if ($dialog.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) { return $dialog.SelectedPath }
            return ""
        } catch {}
    }
    return Ask "Paste the port's folder (the one that holds $Exe): "
}

Write-Host "Shadow of the Colossus VR mod installer"
Write-Host "Nothing is downloaded: the VR game is built here, from what the port made from your own disc.`n"

$port = ""
$saved = Join-Path $Mod "port-path.txt"
if ($Given) {
    $why = Check-Port $Given
    if ($why -ne "ok") { Write-Host "$Given`n  $why"; Finish 1 }
    $port = $Given
} elseif ((Test-Path -LiteralPath $saved) -and ((Check-Port ([IO.File]::ReadAllText($saved).Trim())) -eq "ok")) {
    $port = [IO.File]::ReadAllText($saved).Trim()
    Write-Host "The port, as last time: $port"
} else {
    Write-Host "Looking for the port 1.2.38 (Downloads, Desktop, Documents, the folder next to this mod, Games folders) ..."
    $good = @(); $bad = @()
    foreach ($dir in Find-Ports) { $why = Check-Port $dir; if ($why -eq "ok") { $good += $dir } else { $bad += "$dir`n  $why" } }
    foreach ($line in $bad) { Write-Host "Found, but it can't be used: $line" }
    if ($good.Count -eq 1) {
        $port = $good[0]
        Write-Host "Found the port: $port"
    } elseif ($good.Count -gt 1) {
        for ($i = 0; $i -lt $good.Count; $i++) { Write-Host ("  {0}. {1}" -f ($i + 1), $good[$i]) }
        $choice = Ask "More than one port 1.2.38 was found. Type the number of the one to use: "
        $n = 0
        if ([int]::TryParse($choice, [ref]$n) -and $n -ge 1 -and $n -le $good.Count) { $port = $good[$n - 1] }
    }
    if (-not $port) {
        if ($good.Count -eq 0) { Write-Host "The port 1.2.38 wasn't found by itself. A window opens to pick its folder." }
        $pick = Pick-Folder
        $why = Check-Port $pick
        if ($why -ne "ok") { Write-Host "$pick`n  $why"; Finish 1 }
        $port = $pick
    }
}

[IO.File]::WriteAllText($saved, $port + "`r`n", (New-Object Text.UTF8Encoding($false)))

$python = Join-Path $port "compiler\toolchain\bin\python.exe"
if (-not (Test-Path -LiteralPath $python)) {
    Write-Host "The port's own Python is missing ($python). Check that the port 1.2.38 is unzipped whole."
    Finish 1
}

Write-Host "`nBuilding the VR game (about a minute) ..."
$env:SOTC_PORT = $port
Push-Location -LiteralPath $Mod
try { & $python -I -B (Join-Path $Mod "build\build.py"); $code = $LASTEXITCODE } finally { Pop-Location }
if ($code -ne 0) { Write-Host "`nThe build stopped. The message above says why."; Finish 1 }

$desktop = [Environment]::GetFolderPath("Desktop")
$link = Join-Path $desktop "Shadow of the Colossus VR.lnk"
if (-not (Test-Path -LiteralPath $link)) {
    $answer = Ask "`nPut a 'Shadow of the Colossus VR' shortcut on the desktop? [Y/n] "
    if ($answer -eq "" -or $answer -match "^[Yy]") {
        try {
            $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
            $shortcut.TargetPath = Join-Path $Mod "play-vr.cmd"
            $shortcut.WorkingDirectory = $Mod
            $gameIcon = Join-Path $port $Exe
            if (Test-Path -LiteralPath $gameIcon) { $shortcut.IconLocation = "$gameIcon,0" }
            $shortcut.Save()
            Write-Host "Shortcut made."
        } catch { Write-Host "The shortcut couldn't be made ($($_.Exception.Message)). Use play-vr.cmd instead." }
    }
}

Write-Host "`nDone. Put on your headset, start its OpenXR runtime (SteamVR, Virtual Desktop or Meta Quest Link),"
Write-Host "then start the game with the desktop shortcut or play-vr.cmd."
Finish 0
