foreach ($arg in $args) {
    if ($arg -ne "--release") { Write-Error "error: unknown argument '$arg' (only --release is supported)"; exit 1 }
}
$Release = $args -contains "--release"

if ($env:CAST_WERROR -and $env:CAST_WERROR -ne "0" -and $env:CAST_WERROR -ne "1") {
    Write-Error "error: CAST_WERROR must be 0 or 1, got '$env:CAST_WERROR'"
    exit 1
}

$RootDir = Split-Path -Parent $PSScriptRoot
$FlagsFile = Join-Path $PSScriptRoot "build-flags.txt"

function Get-BuildFlags([string]$Section) {
    $flags = @()
    $current = ""
    foreach ($line in Get-Content $FlagsFile) {
        $line = $line.Trim()
        if ($line -eq "" -or $line.StartsWith("#")) { continue }
        if ($line.StartsWith("[") -and $line.EndsWith("]")) {
            $current = $line.Substring(1, $line.Length - 2)
            continue
        }
        if ($current -eq $Section) { $flags += $line }
    }
    return $flags
}

if ($env:CC) {
    $CCParts = $env:CC -split '\s+'
    if (-not (Get-Command $CCParts[0] -ErrorAction SilentlyContinue)) {
        Write-Error "error: CC='$env:CC' was set but not found on PATH"
        exit 1
    }
} elseif (Get-Command gcc -ErrorAction SilentlyContinue) {
    $CCParts = @("gcc")
} elseif (Get-Command clang -ErrorAction SilentlyContinue) {
    $CCParts = @("clang")
} else {
    Write-Error "error: no C compiler found (tried gcc, clang)"
    exit 1
}
$CC = $CCParts[0]
$CCPrefix = @()
if ($CCParts.Count -gt 1) { $CCPrefix = $CCParts[1..($CCParts.Count - 1)] }

$sources = Get-ChildItem (Join-Path $RootDir "src\*.c") | ForEach-Object { $_.FullName }

$WarnFlags = @(Get-BuildFlags "warn")
$CompilerBase = [System.IO.Path]::GetFileNameWithoutExtension($CCParts[$CCParts.Count - 1])
if ($CompilerBase -match 'gcc|g\+\+' -and $CompilerBase -notmatch 'clang') {
    $WarnFlags += @(Get-BuildFlags "warn.gnu")
}
if ($env:CAST_WERROR -eq "1") { $WarnFlags += "-Werror" }

$Defines = @(Get-BuildFlags "defines") + @(Get-BuildFlags "defines.windows")

if ($Release) {
    $ProfileFlags = @(Get-BuildFlags "release") + @(Get-BuildFlags "release.windows")
    $LinkFlags = @(Get-BuildFlags "release.link") + @(Get-BuildFlags "release.link.windows")
} else {
    # MinGW gcc ships no sanitizer runtime, so the Windows debug
    # profile in build-flags.txt carries no sanitizers.
    $ProfileFlags = @(Get-BuildFlags "debug") + @(Get-BuildFlags "debug.windows")
    $LinkFlags = @(Get-BuildFlags "debug.link") + @(Get-BuildFlags "debug.link.windows")
}
$Out = "cast.exe"

# Embed the build commit for `cast --version`.
$CastBuildCommit = $env:CAST_BUILD_COMMIT
if ($CastBuildCommit -notmatch '^[0-9a-fA-F]+$') {
    $CastBuildCommit = (& git -C $RootDir rev-parse HEAD 2>$null)
    if ($LASTEXITCODE -ne 0) { $CastBuildCommit = "unknown" }
}
if ($CastBuildCommit -notmatch '^[0-9a-fA-F]+$') { $CastBuildCommit = "unknown" }

$AllFlags = @("-std=c17") + $WarnFlags + $Defines + @("-DCAST_BUILD_COMMIT=`"$CastBuildCommit`"") + $ProfileFlags + $LinkFlags

# Embed the UTF-8 code page and long-path manifest.
$ResourceObj = $null
if (Get-Command windres -ErrorAction SilentlyContinue) {
    $ResourceObj = Join-Path $env:TEMP "cast-manifest.o"
    & windres (Join-Path $RootDir "windows\cast.rc") -O coff -o $ResourceObj
    if ($LASTEXITCODE -ne 0) { Write-Error "error: windres failed on windows\cast.rc"; exit 1 }
    $sources = $sources + $ResourceObj
}

& $CC @CCPrefix @sources -o $Out @AllFlags
if ($LASTEXITCODE -ne 0) { Write-Error "error: bootstrap compile failed"; exit 1 }

Write-Host ""
Write-Host "Bootstrap binary: .\$Out"
Write-Host "Run 'cast build --release' to self-host."
