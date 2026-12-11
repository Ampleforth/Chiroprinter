param (
    [string]$Executable = "build/Release/chiroprinter.exe",
    [string]$Output = "dist"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$outputPath = [IO.Path]::GetFullPath($Output)
$package = Join-Path $outputPath "Chiroprinter"
if (Test-Path $package) { throw "Choose a fresh package output directory." }
New-Item -ItemType Directory -Path $package | Out-Null
$app = Join-Path $package "Chiroprinter.exe"
Copy-Item $Executable $app
& windeployqt --release --no-compiler-runtime --qmldir "$root/src" $app
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed." }

$qt = $env:QT_ROOT_DIR
if (-not $qt) { $qt = Split-Path -Parent (Split-Path -Parent (Get-Command windeployqt).Source) }
Copy-Item (Join-Path "$qt/bin" "Qt6Svg.dll") $package
foreach ($plugin in @("tls/qschannelbackend.dll", "imageformats/qsvg.dll", "iconengines/qsvgicon.dll")) {
    $destination = Join-Path $package $plugin
    New-Item -Force -ItemType Directory (Split-Path -Parent $destination) | Out-Null
    Copy-Item (Join-Path "$qt/plugins" $plugin) $destination
}

$vswhere = Join-Path ([Environment]::GetEnvironmentVariable("ProgramFiles(x86)")) "Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools are needed for the x64 runtime." }
$versions = Get-ChildItem (Join-Path $vs "VC/Redist/MSVC") -Directory | Where-Object {
    $_.Name -match '^\d+\.\d+\.\d+$' -and (Test-Path (Join-Path $_.FullName "x64/Microsoft.VC143.CRT"))
}
$runtime = $versions | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $runtime) { throw "The Visual Studio x64 application-local runtime is missing." }
Copy-Item (Join-Path $runtime.FullName "x64/Microsoft.VC143.CRT/*.dll") $package

foreach ($file in @("Qt6Core.dll", "platforms/qwindows.dll", "tls/qschannelbackend.dll",
                    "msvcp140.dll", "qml/QtQuick/Controls/qmldir")) {
    if (-not (Test-Path (Join-Path $package $file))) { throw "The package is missing $file." }
}
$reader = [IO.BinaryReader]::new([IO.File]::OpenRead($app))
try {
    $reader.BaseStream.Position = 0x3c
    $reader.BaseStream.Position = $reader.ReadInt32()
    if ($reader.ReadUInt32() -ne 0x00004550 -or $reader.ReadUInt16() -ne 0x8664) {
        throw "Chiroprinter.exe is not a Windows x64 executable."
    }
} finally { $reader.Dispose() }

Copy-Item LICENSE (Join-Path $package "LICENSE-Chiroprinter.txt")
Copy-Item THIRD-PARTY-NOTICES (Join-Path $package "THIRD-PARTY-NOTICES.txt")
$revision = & git rev-parse --verify HEAD
if ($LASTEXITCODE -ne 0) { throw "Could not determine the matching Chiroprinter source revision." }
foreach ($license in @("LGPL-3.0-only.txt", "GPL-3.0-only.txt")) {
    Invoke-WebRequest "https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES/$license" -OutFile (Join-Path $package $license)
}
@"
Chiroprinter 1.0.0 for Windows x64

Extract this folder and open Chiroprinter.exe. Keep the DLLs and subfolders
with the executable. Configure Koha and your printer through the Settings gear.
The Windows printer driver must support the label stock you use.

App settings are stored for the current user. Koha secrets are stored in
Windows Credential Manager. To share branches and templates, use
Settings > Share configuration.

Chiroprinter is licensed under GPLv3. Download the corresponding source for this build:
https://github.com/Ampleforth/Chiroprinter/archive/$revision.zip

Qt 6.8.3 is dynamically linked under LGPL v3.
Corresponding Qt source, including Qt Base, Declarative, and SVG:
https://download.qt.io/archive/qt/6.8/6.8.3/submodules/
You can replace the Qt libraries with compatible builds. See the included
license texts for terms.
"@ | Set-Content (Join-Path $package "Read me.txt") -Encoding utf8

# Run the deployed application without a development Qt on PATH.
$smoke = Join-Path $outputPath "smoke.png"
$offscreen = Join-Path $package "platforms/qoffscreen.dll"
$temporaryPlugin = -not (Test-Path $offscreen)
if ($temporaryPlugin) { Copy-Item (Join-Path "$qt/plugins" "platforms/qoffscreen.dll") $offscreen }
$savedPath = $env:PATH
try {
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    Remove-Item Env:QT_PLUGIN_PATH, Env:QML2_IMPORT_PATH, Env:QML_IMPORT_PATH -ErrorAction SilentlyContinue
    $env:QT_QPA_PLATFORM = "offscreen"
    $env:QT_QUICK_BACKEND = "software"
    $env:OMARCHY_LOOK_SCREENSHOT = $smoke
    $process = Start-Process -FilePath $app -WorkingDirectory $package -PassThru
    if (-not $process.WaitForExit(30000)) {
        $process.Kill()
        throw "The portable app did not exit after the startup check."
    }
    if ($process.ExitCode -ne 0 -or -not (Test-Path $smoke)) {
        throw "The portable app failed its standalone startup check."
    }
} finally {
    $env:PATH = $savedPath
    if ($temporaryPlugin) { Remove-Item $offscreen }
}

# Check the staged runtime for unexpected local artifacts and the app's embedded URLs.
$unexpected = Get-ChildItem $package -Recurse -File | Where-Object {
    $_.Name -match '^(libraries\.json|NOTES\.md|Chiroprinter-Source\.zip)$' -or $_.Extension -match '^\.(pdb|xlsx|pem|key)$'
}
if ($unexpected) { throw "Unexpected local data in the portable package." }
$bytes = [IO.File]::ReadAllBytes($app)
foreach ($encoding in @([Text.Encoding]::GetEncoding(28591), [Text.Encoding]::Unicode)) {
    $image = $encoding.GetString($bytes)
    $urls = [regex]::Matches($image, 'https?://[a-zA-Z0-9.-]+') | ForEach-Object Value | Sort-Object -Unique
    $unexpectedUrls = $urls | Where-Object { $_ -notmatch '^https?://(?:www\.w3\.org|www\.qt\.io|qt\.io|qt-project\.org|www\.qt-project\.org|doc\.qt\.io|fsf\.org|www\.gnu\.org|(?:www\.|api\.)?github\.com)$' }
    if ($unexpectedUrls) { throw "Unexpected URL hostname embedded in Chiroprinter.exe." }
}
$archive = Join-Path $outputPath "Chiroprinter-1.0.0-Windows-x64.zip"
Compress-Archive -Path $package -DestinationPath $archive
Get-FileHash -Algorithm SHA256 $archive
