param([string]$OutputDirectory = 'build/rough-workbench-validation')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $projectRoot
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $capture=Join-Path $OutputDirectory 'rough.png'
    $log=Join-Path $OutputDirectory 'rough.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-rough-test --frames 32 --resize-after 24 --capture-frame 31 --capture $capture *> $log
    if($LASTEXITCODE -ne 0) { throw "Rough workbench regression failed. See $log" }
    if(Select-String -Path $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet) {
        throw "Rough workbench validation error. See $log"
    }
    if((Select-String -Path $log -Pattern '\[Resize\] rebuilt complete renderer').Count -ne 2) {
        throw 'Expected AO-resolution and window rebuilds while the pose is pinned'
    }
    if((Select-String -Path $log -Pattern '\[Rough Workbench\] frame=').Count -ne 5) {
        throw 'Missing settled rough-reflection GPU timing checks'
    }
    foreach($case in 0..4) {
        if(!(Test-Path -LiteralPath "$capture.rough-case$case.png")) { throw "Missing rough comparison $case" }
    }
    # Compare only the visible scene, excluding profiler text and changing UI.
    @'
from PIL import Image, ImageChops
import sys
prefix = sys.argv[1]
images = [Image.open(prefix + '.rough-case' + str(i) + '.png').convert('RGB') for i in range(5)]
assert all(image.size == (1600, 900) for image in images), 'Unexpected comparison capture size'
views = [image.crop((232, 94, 1300, 706)) for image in images]
assert ImageChops.difference(views[0], views[4]).getbbox() is None, 'Repeated raw/1 reference changed'
for first, second in [(0, 1), (2, 3), (0, 2), (1, 3)]:
    assert ImageChops.difference(views[first], views[second]).getbbox() is not None, (first, second)
print('Four viewport comparisons differ; repeated raw/1 reference is RGB-identical')
'@ | python - $capture
    if($LASTEXITCODE -ne 0) { throw 'Rough viewport comparison failed (requires Python + Pillow)' }
    Write-Output 'Rough presets, GPU intervals, pinned-pose rebuilds, unlock and reset passed.'
    Write-Output "Images and synchronization log: $OutputDirectory"
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
