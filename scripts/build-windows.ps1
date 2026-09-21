$ErrorActionPreference = 'Stop'
$projectDir = Split-Path -Parent $PSScriptRoot
# Run from a Visual Studio x64 developer shell with Qt's bin folder on PATH.
& cmake -S $projectDir -B "$projectDir/build-windows" -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
& cmake --build "$projectDir/build-windows"
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
& ctest --test-dir "$projectDir/build-windows" --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
$bundleDir = "$projectDir/dist/windows"
New-Item -ItemType Directory -Force $bundleDir | Out-Null
Copy-Item "$projectDir/build-windows/ClipMind.exe" $bundleDir -Force
Copy-Item "$projectDir/build-windows/AIClipboardMCP.exe" $bundleDir -Force
Copy-Item "$projectDir/build-windows/ClipMindLocalInference.exe" $bundleDir -Force
$qtPluginDir = & qtpaths --query QT_INSTALL_PLUGINS
if ($LASTEXITCODE -ne 0) { throw 'Cannot locate Qt plugins' }
New-Item -ItemType Directory -Force "$bundleDir/platforms" | Out-Null
Copy-Item "$qtPluginDir/platforms/qoffscreen.dll" "$bundleDir/platforms" -Force
& windeployqt --release --qmldir "$projectDir/qml" "$bundleDir/ClipMind.exe"
if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed' }
& windeployqt --release "$bundleDir/ClipMindLocalInference.exe"
if ($LASTEXITCODE -ne 0) { throw 'Local inference deployment failed' }
$previousQtPlatform = $env:QT_QPA_PLATFORM
$env:QT_QPA_PLATFORM = 'offscreen'
try {
    $smoke = Start-Process -FilePath "$bundleDir/ClipMind.exe" -ArgumentList "--smoke-test" -Wait -PassThru
    if ($smoke.ExitCode -ne 0) { throw 'Packaged application smoke test failed' }
} finally {
    if ($null -eq $previousQtPlatform) { Remove-Item Env:QT_QPA_PLATFORM }
    else { $env:QT_QPA_PLATFORM = $previousQtPlatform }
}
# Remove only the previous main executable produced by this packaging script.
if (Test-Path "$bundleDir/AIClipboard.exe") { Remove-Item "$bundleDir/AIClipboard.exe" }
Write-Output "Built: $bundleDir/ClipMind.exe"
