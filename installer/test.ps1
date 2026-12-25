# Installs the app silently, uses the installed copy, and removes it again. Made for GitHub's
# computers: do not run it where the app is really installed, because it removes that one.

param([string] $Build = "$PSScriptRoot\..\build")

$ErrorActionPreference = "Stop"
$Build = (Resolve-Path $Build).Path
$setup = "$Build\installer\AI-Driven-DAW-Setup.exe"
$folder = Join-Path ([IO.Path]::GetTempPath()) ("DAWn t" + [char] 0xE9 + "st")    # a space and an accent, as in user names

function Invoke-Checked([string] $Program, [string[]] $Arguments) {
    $process = Start-Process $Program $Arguments -Wait -PassThru -NoNewWindow
    if ($process.ExitCode -ne 0) { throw "$Program $Arguments failed with exit code $($process.ExitCode)" }
}

# The second time is an update.
foreach ($i in 1..2) { Invoke-Checked $setup @("/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/DIR=`"$folder`"") }

foreach ($file in "LICENSE.txt", "instruments\grand-piano\README.md", "ai_backend\README.md", "ai_backend\python\LICENSE.txt") {
    if (-not (Test-Path "$folder\$file")) { throw "$file is not installed" }
}

if (-not (Test-Path "$([Environment]::GetFolderPath('Programs'))\AI Driven DAW.lnk")) { throw "There is no Start menu entry" }

# The window opens and closes.
$app = Start-Process "$folder\AIDrivenDAW.exe" -WorkingDirectory $env:SystemRoot -PassThru
$null = $app.Handle    # otherwise the exit code is lost
Start-Sleep 15
$app.Refresh()
if ($app.HasExited) { throw "The app closed by itself with exit code $($app.ExitCode)" }
"Window: $($app.MainWindowTitle), responding: $($app.Responding)"

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$picture = New-Object System.Drawing.Bitmap $screen.Width, $screen.Height
[System.Drawing.Graphics]::FromImage($picture).CopyFromScreen($screen.Location, [System.Drawing.Point]::Empty, $screen.Size)
$picture.Save("$Build\installer\screenshot.png")

if ($app.MainWindowTitle -ne "AI Driven DAW" -or -not $app.Responding) { throw "The app has no working window" }
$null = $app.CloseMainWindow()
if (-not $app.WaitForExit(30000)) { throw "The app did not close" }
if ($app.ExitCode -ne 0) { throw "The app closed with exit code $($app.ExitCode)" }

# The co-producer and the grand piano work from the installed folder.
Copy-Item "$Build\AIDrivenDAWTests_artefacts\Release\AIDrivenDAWTests.exe" $folder
Invoke-Checked "$folder\AIDrivenDAWTests.exe" @("`"Installed app`"")
Invoke-Checked "$folder\AIDrivenDAWTests.exe" @("Playback")
Remove-Item "$folder\AIDrivenDAWTests.exe"

Invoke-Checked "$folder\unins000.exe" @("/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART")
Start-Sleep 5    # it finishes from a copy of itself
if (Test-Path $folder) { Get-ChildItem $folder -Recurse | Select-Object -First 20 -ExpandProperty FullName; throw "Files were left behind" }
"The installed app works."
