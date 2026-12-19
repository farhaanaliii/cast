foreach ($arg in $args) {
    if ($arg -ne "--release") { Write-Error "error: unknown argument '$arg' (only --release is supported)"; exit 1 }
}
$Release = $args -contains "--release"

$CC = if (Get-Command gcc -ErrorAction SilentlyContinue) { "gcc" }
      elseif (Get-Command clang -ErrorAction SilentlyContinue) { "clang" }
      else { Write-Error "error: no C compiler found (tried gcc, clang)"; exit 1 }

$sources = Get-ChildItem src\*.c | ForEach-Object { $_.FullName }

$WarnFlags = @(
    "-Wall", "-Wextra", "-Wpedantic",
    "-Wshadow", "-Wconversion", "-Wsign-conversion",
    "-Wdouble-promotion", "-Wformat=2", "-Wformat-overflow=2", "-Wformat-truncation=2",
    "-Wundef", "-Wuninitialized", "-Wunused",
    "-Wstrict-prototypes", "-Wmissing-prototypes", "-Wmissing-declarations",
    "-Wredundant-decls", "-Wnested-externs", "-Wold-style-definition",
    "-Wwrite-strings", "-Wcast-qual", "-Wcast-align",
    "-Wpointer-arith", "-Wswitch-enum",
    "-Wmissing-field-initializers", "-Wnull-dereference", "-Wimplicit-fallthrough"
)

$Defines = @(
    "-D_POSIX_C_SOURCE=200809L",
    "-D_XOPEN_SOURCE=700",
    "-D__USE_MINGW_ANSI_STDIO=1"
)

if ($Release) {
    $ProfileFlags = @(
        "-O2", "-DNDEBUG",
        "-fstack-protector-strong",
        "-D_FORTIFY_SOURCE=2",
        "-fvisibility=hidden", "-flto",
        "-fno-strict-aliasing"
    )
    $LinkFlags = @("-flto=auto")
    $Out = "cast.exe"
} else {
    $ProfileFlags = @(
        "-Og", "-g3", "-fno-omit-frame-pointer",
        "-fstack-protector-all",
        "-D_FORTIFY_SOURCE=1", "-D_GLIBCXX_DEBUG"
    )
    # MinGW gcc ships no sanitizer runtime, so the Windows debug
    # bootstrap is plain -Og; sanitizer coverage runs on Linux CI.
    $LinkFlags = @()
    $Out = "cast.exe"
}

$AllFlags = @("-std=c17") + $WarnFlags + $Defines + $ProfileFlags + $LinkFlags

# Embed the UTF-8 code page and long-path manifest.
$ResourceObj = $null
if (Get-Command windres -ErrorAction SilentlyContinue) {
    $ResourceObj = Join-Path $env:TEMP "cast-manifest.o"
    & windres windows\cast.rc -O coff -o $ResourceObj
    if ($LASTEXITCODE -ne 0) { Write-Error "error: windres failed on windows\cast.rc"; exit 1 }
    $sources = $sources + $ResourceObj
}

& $CC @sources -o $Out @AllFlags
if ($LASTEXITCODE -ne 0) { Write-Error "error: bootstrap compile failed"; exit 1 }

Write-Host ""
Write-Host "Bootstrap binary: .\$Out"
Write-Host "Run 'cast build --release' to self-host."
