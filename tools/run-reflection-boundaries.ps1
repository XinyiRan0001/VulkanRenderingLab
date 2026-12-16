$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$executable=Join-Path $projectRoot 'build/Release/VulkanRenderingLab.exe'
if(!(Test-Path -LiteralPath $executable)){throw 'Build Release first: cmake --build build --config Release'}
Push-Location -LiteralPath $projectRoot
try {
    & $executable --rough-reflection-scene --animated-scene assets/models/character/final.glb --animation walking --paused --no-animation-panel --reflection-samples 1 --reflection-temporal on --reflection-temporal-mode motion --reflection-hit-reprojection on --reflection-boundary-filter on @args
    if($LASTEXITCODE -ne 0){throw "Renderer exited with code $LASTEXITCODE"}
} finally {Pop-Location}
