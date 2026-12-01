param([string]$OutputDirectory = 'build/workbench-validation')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $projectRoot
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $capture=Join-Path $OutputDirectory 'workbench.png'
    $log=Join-Path $OutputDirectory 'workbench.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-smoke-test --frames 34 --capture-frame 33 --capture $capture *> $log
    if($LASTEXITCODE -ne 0) { throw "Workbench regression failed. See $log" }
    if(Select-String -Path $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet) {
        throw "Workbench validation error. See $log"
    }
    $rebuilds=(Select-String -Path $log -Pattern '\[Resize\] rebuilt complete renderer').Count
    if($rebuilds -ne 3) { throw "Expected three AO-resolution rebuilds, got $rebuilds" }
    foreach($scene in 0..2) {
        foreach($step in 0..2) {
            foreach($variant in @('baseline','technique')) {
                $image="$capture.scene$scene.step$step.$variant.png"
                if(!(Test-Path -LiteralPath $image)) { throw "Missing comparison image: $image" }
            }
        }
    }
    Write-Output 'Nine guided comparisons, three AO-resolution rebuilds and three showcase resets passed.'
    Write-Output "Images and synchronization log: $OutputDirectory"
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
