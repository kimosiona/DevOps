[CmdletBinding()]
param(
    [string]$BuildDir = "build-package-windows",
    [string]$DistDir = "",
    [string]$VcpkgRoot = $env:VCPKG_ROOT
)

$ErrorActionPreference = "Stop"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "CMake is required. Install Visual Studio 2022 with Desktop development with C++."
}

if ([string]::IsNullOrWhiteSpace($VcpkgRoot)) {
    throw "Set VCPKG_ROOT to a bootstrapped vcpkg directory."
}

$vcpkg = Join-Path $VcpkgRoot "vcpkg.exe"
if (-not (Test-Path $vcpkg)) {
    throw "vcpkg.exe was not found at $vcpkg. Run bootstrap-vcpkg.bat first."
}

if ([string]::IsNullOrWhiteSpace($DistDir)) {
    $DistDir = Join-Path $BuildDir "dist"
}

& $vcpkg install curl:x64-windows-static nlohmann-json:x64-windows-static
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$toolchain = Join-Path $VcpkgRoot "scripts/buildsystems/vcpkg.cmake"
& cmake -S . -B $BuildDir -A x64 -DBUILD_TESTING=OFF `
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain" -DVCPKG_TARGET_TRIPLET=x64-windows-static
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& cmake --build $BuildDir --config Release --target devops_app
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& cpack --config (Join-Path $BuildDir "CPackConfig.cmake") -C Release -B $DistDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Windows package created in $DistDir"
