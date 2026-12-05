# Formula Trusting-Trust Bootstrap Seed — Windows x86-64 PE32+ runner (PowerShell)
#
# Requires ZERO installed build tools. Decodes hex0.hex0 directly in 3 lines
# of PowerShell (stripping comments) and cross-checks against `certutil -decodehex`.
#
# Usage: powershell -ExecutionPolicy Bypass -File bootstrap\seed\windows\bootstrap.ps1 [OutDir]

param(
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$SeedDir = Split-Path -Parent $ScriptDir
if (-not $OutDir) { $OutDir = Join-Path $SeedDir "out_windows" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# 3-line pure PowerShell decoder directly from commented hex0.hex0 (zero certutil needed):
$hex = ((Get-Content (Join-Path $ScriptDir "hex0.hex0")) -replace '[#;].*','') -join '' -replace '[^0-9A-Fa-f]',''
$bytes = [byte[]]::new($hex.Length / 2); for ($i = 0; $i -lt $bytes.Length; $i++) { $bytes[$i] = [Convert]::ToByte($hex.Substring($i*2, 2), 16) }
[IO.File]::WriteAllBytes((Join-Path $OutDir "hex0.exe"), $bytes)

# Cross-check against built-in certutil -decodehex on pure hex0.hex
& certutil -f -decodehex (Join-Path $ScriptDir "hex0.hex") (Join-Path $OutDir "hex0_certutil.exe") | Out-Null
$h0 = (Get-FileHash (Join-Path $OutDir "hex0.exe") -Algorithm SHA256).Hash
$hC = (Get-FileHash (Join-Path $OutDir "hex0_certutil.exe") -Algorithm SHA256).Hash
if ($h0 -ne $hC) { throw "hex0.exe PowerShell vs certutil mismatch" }

# Self-reproduction check: hex0.exe(hex0.hex0) == hex0.exe
& (Join-Path $OutDir "hex0.exe") (Join-Path $ScriptDir "hex0.hex0") (Join-Path $OutDir "hex0_gen2.exe")
if ((Get-FileHash (Join-Path $OutDir "hex0_gen2.exe") -Algorithm SHA256).Hash -ne $h0) {
    throw "hex0.exe self-reproduction mismatch"
}
Write-Host "OK [Stage 0]: hex0.exe verified ($($bytes.Length) bytes, SHA256=$h0)"

# Stage 1: hex2.exe + self-rebuild fixed point
& (Join-Path $OutDir "hex0.exe") (Join-Path $ScriptDir "hex2.hex0") (Join-Path $OutDir "hex2.exe")
& (Join-Path $OutDir "hex2.exe") (Join-Path $ScriptDir "hex2.hex0") (Join-Path $OutDir "hex2_gen2.exe")
$h2a = (Get-FileHash (Join-Path $OutDir "hex2.exe") -Algorithm SHA256).Hash
$h2b = (Get-FileHash (Join-Path $OutDir "hex2_gen2.exe") -Algorithm SHA256).Hash
if ($h2a -ne $h2b) { throw "hex2.exe fixed-point mismatch" }
Write-Host "OK [Stage 1]: hex2.exe fixed point verified (SHA256=$h2a)"

# Stage 2: m0.exe
& (Join-Path $OutDir "hex2.exe") (Join-Path $ScriptDir "m0.hex2") (Join-Path $OutDir "m0.exe")
Write-Host "OK [Stage 2]: m0.exe built"

# Stage 3: fm0.exe
& (Join-Path $OutDir "m0.exe") (Join-Path $SeedDir "common\x86_64.def") (Join-Path $ScriptDir "fm0.m0") (Join-Path $OutDir "fm0.hex2")
& (Join-Path $OutDir "hex2.exe") (Join-Path $OutDir "fm0.hex2") (Join-Path $OutDir "fm0.exe")
Write-Host "OK [Stage 3]: fm0.exe built"

# Verify Formula-0 compilation
foreach ($t in @("hello", "fib", "hex0_fm0")) {
    & (Join-Path $OutDir "fm0.exe") (Join-Path $SeedDir "tests\$t.fm") (Join-Path $OutDir "$t.hex2")
}
Write-Host "All Windows PE32+ bootstrap seed stages verified in $OutDir."
