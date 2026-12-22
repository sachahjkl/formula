# Formula Zero-C Trusting-Trust Bootstrap — Windows x86-64 PE32+ (PowerShell)
#
# Requires ZERO installed build tools. Decodes hex0.hex0 directly in PowerShell
# and cross-checks against built-in `certutil -decodehex`.
#
# Usage: powershell -ExecutionPolicy Bypass -File bootstrap\windows\bootstrap.ps1 [-Test] [-Quiet] [OutDir]
#   Default OutDir: build\bootstrap

param(
    [string]$OutDir = "",
    [switch]$Test,
    [switch]$Quiet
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

function Say([string]$Message) {
    if (-not $Quiet) { Write-Host $Message }
}

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BootDir = Split-Path -Parent $ScriptDir
$RepoRoot = Split-Path -Parent $BootDir
if (-not $OutDir) { $OutDir = Join-Path $RepoRoot "build\bootstrap" }

$SeedOut = Join-Path $OutDir "seed"
$StagesOut = Join-Path $OutDir "stages"
New-Item -ItemType Directory -Force -Path $SeedOut | Out-Null
New-Item -ItemType Directory -Force -Path $StagesOut | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$SeedOut = (Resolve-Path $SeedOut).Path
$StagesOut = (Resolve-Path $StagesOut).Path

# hex0.exe (decoded from hex0.hex0, cross-checked against certutil, self-checked)
$hex = ((Get-Content (Join-Path $ScriptDir "hex0.hex0")) -replace '[#;].*','') -join '' -replace '[^0-9A-Fa-f]',''
$bytes = [byte[]]::new($hex.Length / 2)
for ($i = 0; $i -lt $bytes.Length; $i++) { $bytes[$i] = [Convert]::ToByte($hex.Substring($i*2, 2), 16) }
$hex0Path = Join-Path $SeedOut "hex0.exe"
[IO.File]::WriteAllBytes($hex0Path, $bytes)

$hex0Cert = Join-Path $SeedOut "hex0_certutil.exe"
$hex0Check = Join-Path $SeedOut "hex0_check.exe"
& certutil -f -decodehex (Join-Path $ScriptDir "hex0.hex") $hex0Cert | Out-Null
$h0 = Get-Sha256Hex $hex0Path
if ($h0 -ne (Get-Sha256Hex $hex0Cert)) { throw "hex0.exe PowerShell vs certutil mismatch" }
& $hex0Path (Join-Path $ScriptDir "hex0.hex0") $hex0Check
if ((Get-Sha256Hex $hex0Check) -ne $h0) { throw "hex0.exe self-reproduction mismatch" }
Remove-Item -Force $hex0Cert, $hex0Check
Say "bootstrap: hex0.exe ($($bytes.Length) B, fixed point ok)"

# hex2.exe + fixed point
$hex2Path = Join-Path $SeedOut "hex2.exe"
$hex2Check = Join-Path $SeedOut "hex2_check.exe"
& $hex0Path (Join-Path $ScriptDir "hex2.hex0") $hex2Path
& $hex2Path (Join-Path $ScriptDir "hex2.hex0") $hex2Check
if ((Get-Sha256Hex $hex2Path) -ne (Get-Sha256Hex $hex2Check)) { throw "hex2.exe fixed-point mismatch" }
Remove-Item -Force $hex2Check
Say "bootstrap: hex2.exe ($((Get-Item $hex2Path).Length) B, fixed point ok)"

# m0.exe
$m0Path = Join-Path $SeedOut "m0.exe"
& $hex2Path (Join-Path $ScriptDir "m0.hex2") $m0Path
Say "bootstrap: m0.exe ($((Get-Item $m0Path).Length) B)"

# proto.exe
$protoHex2 = Join-Path $SeedOut "proto.hex2"
$protoPath = Join-Path $SeedOut "proto.exe"
& $m0Path (Join-Path $BootDir "common\x86_64.def") (Join-Path $ScriptDir "proto.m0") $protoHex2
& $hex2Path $protoHex2 $protoPath
Say "bootstrap: proto.exe ($((Get-Item $protoPath).Length) B)"

# bridge.exe (byte-exact concatenation with zero UTF-8 BOM across PS 5.1 and PS 7)
$osBytes = [IO.File]::ReadAllBytes((Join-Path $BootDir "bridge\os_windows.fm"))
$coreBytes = [IO.File]::ReadAllBytes((Join-Path $BootDir "bridge\core.fm"))
$bridgeSrc = [byte[]]::new($osBytes.Length + $coreBytes.Length)
[Buffer]::BlockCopy($osBytes, 0, $bridgeSrc, 0, $osBytes.Length)
[Buffer]::BlockCopy($coreBytes, 0, $bridgeSrc, $osBytes.Length, $coreBytes.Length)
$bridgeSrcPath = Join-Path $SeedOut "bridge_windows.fm"
$bridgeHex2 = Join-Path $SeedOut "bridge.hex2"
$bridgePath = Join-Path $SeedOut "bridge.exe"
[IO.File]::WriteAllBytes($bridgeSrcPath, $bridgeSrc)
& $protoPath --pe $bridgeSrcPath $bridgeHex2
if ($LASTEXITCODE -ne 0) { throw "proto.exe --pe failed building bridge.hex2" }
& $hex2Path $bridgeHex2 $bridgePath
if ($LASTEXITCODE -ne 0) { throw "hex2.exe failed linking bridge.exe" }
Say "bootstrap: bridge.exe ($((Get-Item $bridgePath).Length) B)"

# seed.exe
$seedDir = Join-Path $BootDir "seed"
$seedFiles = @(
    (Join-Path $seedDir "os_windows.fm"),
    (Join-Path $seedDir "ast.fm"),
    (Join-Path $seedDir "lexer.fm"),
    (Join-Path $seedDir "parser.fm"),
    (Join-Path $seedDir "loader.fm"),
    (Join-Path $seedDir "checker.fm"),
    (Join-Path $seedDir "checker_body.fm"),
    (Join-Path $seedDir "x64.fm"),
    (Join-Path $seedDir "codegen.fm"),
    (Join-Path $seedDir "codegen_expr.fm"),
    (Join-Path $seedDir "output.fm"),
    (Join-Path $seedDir "main.fm")
)
$seedHex2 = Join-Path $SeedOut "seed.hex2"
$seedPath = Join-Path $SeedOut "seed.exe"
& $bridgePath --target windows -o $seedHex2 @seedFiles
if ($LASTEXITCODE -ne 0) { throw "bridge.exe failed building seed.hex2" }
& $hex2Path $seedHex2 $seedPath
if ($LASTEXITCODE -ne 0) { throw "hex2.exe failed linking seed.exe" }
Say "bootstrap: seed.exe ($((Get-Item $seedPath).Length) B)"

# stages\bootstrap.exe (src\bootstrap -> stages\bootstrap.exe)
$bootstrapPath = Join-Path $StagesOut "bootstrap.exe"
Push-Location $RepoRoot
try {
    & $seedPath --target windows build src\bootstrap -o $bootstrapPath
    if ($LASTEXITCODE -ne 0) { throw "seed.exe failed building bootstrap.exe" }
} finally {
    Pop-Location
}
Say "bootstrap: stages\bootstrap.exe ($((Get-Item $bootstrapPath).Length) B)"

# Optional seed verification battery (captures stderr on negative tests so passing runs stay quiet)
if ($Test) {
    $VerifyOut = Join-Path $OutDir "verify"
    New-Item -ItemType Directory -Force -Path $VerifyOut | Out-Null
    $posCount = 0
    $negCount = 0

    foreach ($t in @("hello", "fib", "hex0_proto")) {
        & $protoPath (Join-Path $BootDir "tests\$t.fm") (Join-Path $VerifyOut "$t.hex2") | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "proto.exe failed on tests\$t.fm" }
        $posCount += 1
    }

    foreach ($name in @("seed_limits", "seed_load", "seed_constants", "seed_slice_borrow", "seed_or_forms", "seed_generic_bindings", "seed_alignment", "seed_lexer", "seed_record_default", "seed_windows_imports")) {
        $bin = Join-Path $VerifyOut "$name.exe"
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            $out = & $seedPath --target windows build (Join-Path $BootDir "tests\$name") -o $bin 2>&1
        } finally {
            $ErrorActionPreference = $prevEap
        }
        if ($LASTEXITCODE -ne 0) { throw ("seed.exe failed building {0}: {1}" -f $name, ($out -join "`n")) }
        & $bin
        if ($LASTEXITCODE -ne 0) { throw ("{0}.exe exited with code {1}" -f $name, $LASTEXITCODE) }
        $posCount += 1
    }

    foreach ($refused in Get-ChildItem -Directory (Join-Path $BootDir "tests\seed_constants_refused") | Sort-Object Name) {
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            $null = & $seedPath --target windows build $refused.FullName -o (Join-Path $VerifyOut ("refused_{0}.exe" -f $refused.Name)) 2>&1
        } finally {
            $ErrorActionPreference = $prevEap
        }
        if ($LASTEXITCODE -eq 0) { throw ("seed.exe accepted seed_constants_refused\{0}" -f $refused.Name) }
        $negCount += 1
    }

    $diagnostics = @{
        seed_split_keyword = "cannot split a keyword"
        seed_empty_part = "expected spaces and an identifier part after backslash"
    }
    foreach ($name in @("seed_refuses", "seed_string_order", "seed_split_keyword", "seed_empty_part", "seed_foreign_library")) {
        $sourcePath = Join-Path $BootDir "tests\$name"
        $expected = $diagnostics[$name]
        if ($expected) {
            $sourcePath = Join-Path $VerifyOut "$name.fm"
            Copy-Item -LiteralPath (Join-Path $BootDir "tests\$name.txt") -Destination $sourcePath -Force
        }
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            $output = & $seedPath --target windows build $sourcePath -o (Join-Path $VerifyOut "$name.exe") 2>&1
        } finally {
            $ErrorActionPreference = $prevEap
        }
        if ($LASTEXITCODE -eq 0) { throw "seed.exe accepted $name" }
        if ($expected -and !($output -join "").Contains("error: $expected")) {
            throw "seed.exe: $name expected $expected, got $output"
        }
        $negCount += 1
    }

    Say "bootstrap: seed tests ok ($posCount positive, $negCount negative)"
}

if (-not $Quiet) {
    $relBoot = $bootstrapPath
    if ($relBoot.StartsWith($RepoRoot + "\")) {
        $relBoot = ".\" + $relBoot.Substring($RepoRoot.Length + 1)
    }
    Write-Host ""
    Write-Host "Built $relBoot"
    Write-Host ""
    Write-Host "Next steps:"
    Write-Host "  $relBoot --threads 1 build src\driver -o build\formula-debug.exe"
    Write-Host "  .\build\formula-debug.exe build src\driver -o build\formula.exe --release"
    Write-Host "  .\build\formula.exe build tools\formulatool\build.fm --release --out build"
}
