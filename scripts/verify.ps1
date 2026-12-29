# Extracts the ZIP into an empty folder and runs the program's own smoke test.
param([string]$Zip = "dist/AetherPaint3D-Portable-win64.zip", [switch]$WithMesa)
$ErrorActionPreference = "Stop"
$work = Join-Path $env:RUNNER_TEMP ("verify-" + [guid]::NewGuid())
Expand-Archive $Zip $work
$app = Join-Path $work "AetherPaint3D-Portable"
if (-not (Test-Path "$app/AetherPaint3D.exe")) { throw "ZIP does not contain AetherPaint3D.exe" }

if ($WithMesa) {
  # Software OpenGL for the GPU-less runner. Test copy only, never shipped.
  $archive = Join-Path $work "mesa.7z"
  Invoke-WebRequest "https://github.com/pal1000/mesa-dist-win/releases/download/26.3.3/mesa3d-26.3.3-release-msvc.7z" -OutFile $archive
  $hash = (Get-FileHash $archive -Algorithm SHA256).Hash
  if ($hash -ne "13e1eac06eae95235d9fc539479e76249aae620073db2a9f3724c25a4d92f48c") { throw "Mesa checksum mismatch" }
  7z x $archive "-o$work/mesa" -y | Out-Null
  Copy-Item "$work/mesa/x64/*.dll" $app
  $env:GALLIUM_DRIVER = "llvmpipe"
}

$out = Join-Path $env:RUNNER_TEMP $(if ($WithMesa) { "smoke-gl" } else { "smoke-nogpu" })
$smokeArgs = @("--smoke-test", "`"$out`"")
if ($WithMesa) { $smokeArgs += "--require-gl" }
$p = Start-Process "$app/AetherPaint3D.exe" -ArgumentList $smokeArgs -WorkingDirectory $app -PassThru
if (-not $p.WaitForExit(300000)) { $p.Kill(); throw "Smoke test timed out" }
if (Test-Path "$out/smoke.log") { Get-Content "$out/smoke.log" } else { Write-Host "No smoke log was written" }
if ($p.ExitCode -ne 0) { throw "Smoke test failed with exit code $($p.ExitCode)" }
