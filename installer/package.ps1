# Collects the built app, its instruments and the co-producer with its own Python, and makes the
# installer from them. Build the app in Release first. Needs Inno Setup 6 and the internet.

param([string] $Build = "$PSScriptRoot\..\build")

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"    # it makes downloads very slow

# The official Python package for Windows, from the Python developers. The checksum is of this exact file.
$pythonUrl = "https://api.nuget.org/v3-flatcontainer/python/3.11.9/python.3.11.9.nupkg"
$pythonSha256 = "9283876d58c017e0e846f95b490da3bca0fc0a6ee1134b2870677cfb7eec3c67"

function Invoke-Checked([string] $Program, [string[]] $Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE" }
}

$repository = (Resolve-Path "$PSScriptRoot\..").Path
$Build = (Resolve-Path $Build).Path
$output = "$Build\installer"
$app = "$output\app"
$backend = "$app\ai_backend"
$python = "$backend\python"

if (Test-Path $output) { Remove-Item $output -Recurse -Force }
New-Item $backend -ItemType Directory | Out-Null

# The app
Copy-Item "$Build\AIDrivenDAW_artefacts\Release\AIDrivenDAW.exe" $app
Copy-Item "$repository\instruments" $app -Recurse
Copy-Item "$repository\LICENSE" "$app\LICENSE.txt"
Copy-Item "$repository\README.md" $app
Copy-Item "$repository\ai_backend\*" $backend -Include *.py, *.npz, README.md

# Its Python
$package = "$output\python.zip"
Invoke-WebRequest $pythonUrl -OutFile $package -UseBasicParsing
if ((Get-FileHash $package -Algorithm SHA256).Hash -ne $pythonSha256) { throw "The Python download is not the expected file" }
Expand-Archive $package "$output\python"
Move-Item "$output\python\tools" $python
Invoke-Checked "$python\python.exe" @("-I", "-m", "pip", "install", "--disable-pip-version-check", "--no-warn-script-location",
    "--no-compile", "--only-binary=:all:", "-r", "$repository\ai_backend\requirements.txt")

# Not needed to run the service
foreach ($unused in "include", "libs", "Scripts", "Tools", "Lib\ensurepip", "Lib\site-packages\pip*", "Lib\site-packages\setuptools*",
                    "Lib\site-packages\pkg_resources", "Lib\site-packages\_distutils_hack", "Lib\site-packages\distutils-precedence.pth") {
    if (Test-Path "$python\$unused") { Remove-Item "$python\$unused" -Recurse -Force }
}

# With this file, Python ignores other Python installations and their settings.
Set-Content "$python\python311._pth" @("Lib", "DLLs", "Lib\site-packages") -Encoding ASCII

# Compiled now, so that the first start is fast.
Invoke-Checked "$python\python.exe" @("-m", "compileall", "-q", "-j", "0", "--invalidation-mode", "unchecked-hash", "$python\Lib")

$compiler = Get-ChildItem "${env:ProgramFiles(x86)}\Inno Setup *\ISCC.exe", "$env:ProgramFiles\Inno Setup *\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup *\ISCC.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $compiler) { throw "Inno Setup 6 was not found. Install it from https://jrsoftware.org/isdl.php" }
Invoke-Checked $compiler.FullName @("/Qp", "/DApp=$app", "/O$output", "$PSScriptRoot\AIDrivenDAW.iss")
