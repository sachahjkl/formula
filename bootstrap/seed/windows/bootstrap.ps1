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
function Get-Sha256Hex([string]$Path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        return ([BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($Path))) -replace '-', '')
    } finally {
        $sha.Dispose()
    }
}
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$SeedDir = Split-Path -Parent $ScriptDir
$RepoRoot = Split-Path -Parent (Split-Path -Parent $SeedDir)
if (-not $OutDir) { $OutDir = Join-Path $SeedDir "out_windows" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

# 3-line pure PowerShell decoder directly from commented hex0.hex0 (zero certutil needed):
$hex = ((Get-Content (Join-Path $ScriptDir "hex0.hex0")) -replace '[#;].*','') -join '' -replace '[^0-9A-Fa-f]',''
$bytes = [byte[]]::new($hex.Length / 2); for ($i = 0; $i -lt $bytes.Length; $i++) { $bytes[$i] = [Convert]::ToByte($hex.Substring($i*2, 2), 16) }
[IO.File]::WriteAllBytes((Join-Path $OutDir "hex0.exe"), $bytes)

# Cross-check against built-in certutil -decodehex on pure hex0.hex
& certutil -f -decodehex (Join-Path $ScriptDir "hex0.hex") (Join-Path $OutDir "hex0_certutil.exe") | Out-Null
$h0 = Get-Sha256Hex (Join-Path $OutDir "hex0.exe")
$hC = Get-Sha256Hex (Join-Path $OutDir "hex0_certutil.exe")
if ($h0 -ne $hC) { throw "hex0.exe PowerShell vs certutil mismatch" }

# Self-reproduction check: hex0.exe(hex0.hex0) == hex0.exe
& (Join-Path $OutDir "hex0.exe") (Join-Path $ScriptDir "hex0.hex0") (Join-Path $OutDir "hex0_gen2.exe")
if ((Get-Sha256Hex (Join-Path $OutDir "hex0_gen2.exe")) -ne $h0) {
    throw "hex0.exe self-reproduction mismatch"
}
Write-Host "OK [Stage 0]: hex0.exe verified ($($bytes.Length) bytes, SHA256=$h0)"

# Stage 1: hex2.exe + self-rebuild fixed point
& (Join-Path $OutDir "hex0.exe") (Join-Path $ScriptDir "hex2.hex0") (Join-Path $OutDir "hex2.exe")
& (Join-Path $OutDir "hex2.exe") (Join-Path $ScriptDir "hex2.hex0") (Join-Path $OutDir "hex2_gen2.exe")
$h2a = Get-Sha256Hex (Join-Path $OutDir "hex2.exe")
$h2b = Get-Sha256Hex (Join-Path $OutDir "hex2_gen2.exe")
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
    if ($LASTEXITCODE -ne 0) { throw "fm0.exe failed on tests\$t.fm" }
}

# Stage 4: fm1.exe (byte-exact concatenation with zero UTF-8 BOM across PS 5.1 and PS 7)
$osBytes = [IO.File]::ReadAllBytes((Join-Path $SeedDir "fm1\fm1_os_windows.fm"))
$coreBytes = [IO.File]::ReadAllBytes((Join-Path $SeedDir "fm1\fm1_core.fm"))
$fm1Src = [byte[]]::new($osBytes.Length + $coreBytes.Length)
[Buffer]::BlockCopy($osBytes, 0, $fm1Src, 0, $osBytes.Length)
[Buffer]::BlockCopy($coreBytes, 0, $fm1Src, $osBytes.Length, $coreBytes.Length)
$fm1SrcPath = Join-Path $OutDir "fm1_windows.fm"
[IO.File]::WriteAllBytes($fm1SrcPath, $fm1Src)
& (Join-Path $OutDir "fm0.exe") --pe $fm1SrcPath (Join-Path $OutDir "fm1.hex2")
if ($LASTEXITCODE -ne 0) { throw "fm0.exe --pe failed building fm1.hex2" }
& (Join-Path $OutDir "hex2.exe") (Join-Path $OutDir "fm1.hex2") (Join-Path $OutDir "fm1.exe")
if ($LASTEXITCODE -ne 0) { throw "hex2.exe failed linking fm1.exe" }
Write-Host "OK [Stage 4]: fm1.exe built"

# Stage 5: fm2.exe
$fm2Dir = Join-Path $SeedDir "fm2"
$fm2Files = @(
    (Join-Path $fm2Dir "os_windows.fm"),
    (Join-Path $fm2Dir "ast.fm"),
    (Join-Path $fm2Dir "lexer.fm"),
    (Join-Path $fm2Dir "parser.fm"),
    (Join-Path $fm2Dir "loader.fm"),
    (Join-Path $fm2Dir "checker.fm"),
    (Join-Path $fm2Dir "checker_body.fm"),
    (Join-Path $fm2Dir "x64.fm"),
    (Join-Path $fm2Dir "codegen.fm"),
    (Join-Path $fm2Dir "codegen_expr.fm"),
    (Join-Path $fm2Dir "output.fm"),
    (Join-Path $fm2Dir "main.fm")
)
& (Join-Path $OutDir "fm1.exe") --target windows -o (Join-Path $OutDir "fm2.hex2") @fm2Files
if ($LASTEXITCODE -ne 0) { throw "fm1.exe failed building fm2.hex2" }
& (Join-Path $OutDir "hex2.exe") (Join-Path $OutDir "fm2.hex2") (Join-Path $OutDir "fm2.exe")
if ($LASTEXITCODE -ne 0) { throw "hex2.exe failed linking fm2.exe" }
Write-Host "OK [Stage 5]: fm2.exe built"

# fm2.exe reads #load and constant aggregates, and refuses a constant that it cannot evaluate, an element of a constant
# aggregate that it does not write, an order of strings and a procedure of another DLL (bootstrap/seed/tests/fm2_load,
# fm2_constants, fm2_constants_refused, fm2_refuses, fm2_string_order, fm2_foreign_library).
& (Join-Path $OutDir "fm2.exe") --target windows build (Join-Path $SeedDir "tests\fm2_load") -o (Join-Path $OutDir "fm2_load.exe")
if ($LASTEXITCODE -ne 0) { throw "fm2.exe failed building fm2_load.exe" }
& (Join-Path $OutDir "fm2_load.exe")
if ($LASTEXITCODE -ne 0) { throw ("fm2_load.exe stopped with exit code {0}: fm2.exe misreads #load" -f $LASTEXITCODE) }
& (Join-Path $OutDir "fm2.exe") --target windows build (Join-Path $SeedDir "tests\fm2_constants") -o (Join-Path $OutDir "fm2_constants.exe")
if ($LASTEXITCODE -ne 0) { throw "fm2.exe failed building fm2_constants.exe" }
& (Join-Path $OutDir "fm2_constants.exe")
if ($LASTEXITCODE -ne 0) { throw ("fm2_constants.exe stopped with exit code {0}: fm2.exe misreads a constant aggregate" -f $LASTEXITCODE) }
Write-Host "  (fm2.exe must refuse each program of fm2_constants_refused; their errors follow)"
foreach ($refused in Get-ChildItem -Directory (Join-Path $SeedDir "tests\fm2_constants_refused") | Sort-Object Name) {
    & (Join-Path $OutDir "fm2.exe") --target windows build $refused.FullName -o (Join-Path $OutDir ("fm2_refused_{0}.exe" -f $refused.Name))
    if ($LASTEXITCODE -eq 0) { throw ("fm2.exe built fm2_constants_refused\{0}, an element of a constant aggregate that it does not write" -f $refused.Name) }
}
Write-Host "  (fm2.exe must refuse the next three programs; their errors follow)"
& (Join-Path $OutDir "fm2.exe") --target windows build (Join-Path $SeedDir "tests\fm2_refuses") -o (Join-Path $OutDir "fm2_refuses.exe")
if ($LASTEXITCODE -eq 0) { throw "fm2.exe built a program with a constant that it cannot evaluate" }
& (Join-Path $OutDir "fm2.exe") --target windows build (Join-Path $SeedDir "tests\fm2_string_order") -o (Join-Path $OutDir "fm2_string_order.exe")
if ($LASTEXITCODE -eq 0) { throw "fm2.exe built a program that orders strings" }
& (Join-Path $OutDir "fm2.exe") --target windows build (Join-Path $SeedDir "tests\fm2_foreign_library") -o (Join-Path $OutDir "fm2_foreign_library.exe")
if ($LASTEXITCODE -eq 0) { throw "fm2.exe imported from kernel32.dll a procedure of another library" }
Write-Host "OK [Verify]: fm2.exe reads #load and constant aggregates, and refuses what it cannot evaluate, write or import"

# Stage 6: stage1.exe (src\stage1 -> stage1.exe)
Push-Location $RepoRoot
try {
    & (Join-Path $OutDir "fm2.exe") --target windows build src\stage1 -o (Join-Path $OutDir "stage1.exe")
    if ($LASTEXITCODE -ne 0) { throw "fm2.exe failed building stage1.exe" }
} finally {
    Pop-Location
}
Write-Host "OK [Stage 6]: stage1.exe built"
Write-Host "All Windows PE32+ zero-C bootstrap stages verified in $OutDir."
