$ErrorActionPreference = "Stop"

$Repo = if ($env:CAST_REPO) { $env:CAST_REPO } else { "farhaanaliii/cast" }
$Version = if ($env:CAST_VERSION) { $env:CAST_VERSION } else { "v0.1.0-beta.2" }
$InstallDir = if ($env:CAST_INSTALL_DIR) { $env:CAST_INSTALL_DIR } else { "$env:USERPROFILE\.local\bin" }
$Asset = "cast-x86_64-pc-windows-gnu.zip"

if ($env:CAST_DOWNLOAD_BASE) {
    $Base = $env:CAST_DOWNLOAD_BASE
} elseif ($Version -eq "latest") {
    $Base = "https://github.com/$Repo/releases/latest/download"
} else {
    $Base = "https://github.com/$Repo/releases/download/$Version"
}

$Tmp = Join-Path ([System.IO.Path]::GetTempPath()) ([System.Guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $Tmp | Out-Null

try {
    Write-Host "Downloading $Asset from $Base"
    Invoke-WebRequest -Uri "$Base/$Asset" -OutFile "$Tmp\$Asset"
    Invoke-WebRequest -Uri "$Base/SHA256SUMS.txt" -OutFile "$Tmp\SHA256SUMS.txt"

    $Line = Get-Content "$Tmp\SHA256SUMS.txt" | Where-Object { $_ -match " $Asset$" } | Select-Object -First 1
    if (-not $Line) { throw "$Asset not found in SHA256SUMS.txt" }

    $Expected = ($Line -split "\s+")[0].ToLower()
    $Actual = (Get-FileHash -Algorithm SHA256 "$Tmp\$Asset").Hash.ToLower()
    if ($Actual -ne $Expected) { throw "checksum mismatch for $Asset" }

    Expand-Archive -Path "$Tmp\$Asset" -DestinationPath $Tmp -Force
    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    Copy-Item "$Tmp\cast.exe" "$InstallDir\cast.exe" -Force

    Write-Host "Installed cast to $InstallDir\cast.exe"
    & "$InstallDir\cast.exe" --version

    $UserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($UserPath -notlike "*$InstallDir*") {
        [Environment]::SetEnvironmentVariable("Path", "$UserPath;$InstallDir", "User")
        Write-Host "Added $InstallDir to your user PATH. Open a new terminal to use cast."
    }
} finally {
    Remove-Item -Recurse -Force $Tmp -ErrorAction SilentlyContinue
}
