# Inspects the built executable, then creates the portable ZIP.
param([string]$BuildDir = "build", [string]$OutDir = "dist")
$ErrorActionPreference = "Stop"
$exe = Join-Path $BuildDir "Release/AetherPaint3D.exe"
if (-not (Test-Path $exe)) { throw "Executable not found: $exe" }

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Select-Object -Last 1
if (-not $dumpbin) { throw "dumpbin not found" }

$headers = & $dumpbin /nologo /headers $exe
if (-not ($headers -match "8664 machine \(x64\)")) { throw "Executable is not x64" }

$deps = & $dumpbin /nologo /dependents $exe |
  ForEach-Object { if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1] } } | Sort-Object -Unique
if (-not $deps) { throw "Could not read the import table" }

New-Item -ItemType Directory -Force $OutDir | Out-Null
$report = @("AetherPaint3D dependency audit", "Imports of AetherPaint3D.exe:")
$bad = @()
foreach ($d in $deps) {
  # Allowed: DLLs that ship with Windows. Redistributable runtimes are not.
  $isApiSet = $d -match '^(api|ext)-ms-'
  $inSystem = Test-Path (Join-Path $env:SystemRoot "System32\$d")
  $redist = $d -match '^(python|qt\d|vcruntime|msvcp|concrt|vcomp|ucrtbased|assimp|zlib)'
  $ok = ($isApiSet -or $inSystem) -and -not $redist
  $report += "  {0,-48} {1}" -f $d, $(if ($ok) { "Windows component" } else { "NOT ALLOWED" })
  if (-not $ok) { $bad += $d }
}
$report | Set-Content (Join-Path $OutDir "dependency-report.txt")
$report | Write-Host
if ($bad) { throw "Executable depends on non-system DLLs: $($bad -join ', ')" }

$stage = Join-Path $OutDir "AetherPaint3D-Portable"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force "$stage/licenses" | Out-Null
Copy-Item $exe $stage
Copy-Item README.md, LICENSE $stage
Copy-Item docs/THIRD_PARTY.md "$stage/licenses/"
Get-ChildItem "$BuildDir/vcpkg_installed/x64-win-static-rel/share/*/copyright" | ForEach-Object {
  Copy-Item $_.FullName "$stage/licenses/$($_.Directory.Name).txt"
}
$zip = Join-Path $OutDir "AetherPaint3D-Portable-win64.zip"
Compress-Archive -Path $stage -DestinationPath $zip -Force
Write-Host "Created $zip"
