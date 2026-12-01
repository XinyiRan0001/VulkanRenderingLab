param([string]$OutputDirectory = 'build/visibility-workbench-validation')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $projectRoot
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $capture=Join-Path $OutputDirectory 'visibility.png'
    $log=Join-Path $OutputDirectory 'visibility.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-visibility-test --frames 24 --resize-after 15 --capture-frame 23 --capture $capture *> $log
    if($LASTEXITCODE -ne 0) { throw "Visibility workbench regression failed. See $log" }
    if(Select-String -Path $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet) {
        throw "Visibility validation error. See $log"
    }
    if((Select-String -Path $log -Pattern '\[Resize\] rebuilt complete renderer').Count -ne 2) {
        throw 'Expected both an AO-resolution rebuild and a window resize'
    }
    foreach($frame in @(1,4,7,9,11,15,17)) {
        if(!(Test-Path -LiteralPath "$capture.visibility-frame$frame.png")) {
            throw "Missing visibility capture for frame $frame"
        }
    }
    Write-Output 'Completed GPU count partitions, bypass modes, inspector controls, rebuild persistence and reset passed.'
    Write-Output "Images and synchronization log: $OutputDirectory"
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
