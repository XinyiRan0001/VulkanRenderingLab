param([string]$OutputDirectory='build/authored-walk-validation')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    & .\build\Release\AuthoredWalkingTests.exe assets/models/character/final.glb (Join-Path $OutputDirectory 'foot-tracks.csv') (Join-Path $OutputDirectory 'shoe-tracks.csv') (Join-Path $OutputDirectory 'route-contact.csv') *> (Join-Path $OutputDirectory 'cpu.log')
    if($LASTEXITCODE -ne 0){throw 'Authored walk CPU checks failed'}
    python tools/analyze-route-contact.py (Join-Path $OutputDirectory 'route-contact.csv') (Join-Path $OutputDirectory 'route-contact-report.json')
    if($LASTEXITCODE -ne 0){throw 'Route contact measurements failed'}
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $log=Join-Path $OutputDirectory 'workbench.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-character-test --frames 145 --capture-frame 89 --capture (Join-Path $OutputDirectory 'walking.png') *> $log
    if($LASTEXITCODE -ne 0){throw 'Authored walk workbench checks failed'}
    if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Vulkan validation failed'}
    if(!(Select-String -LiteralPath $log -Pattern '\[Skinning Verify\]' -Quiet)){throw 'GPU skinning verification was not exercised'}
    $loopLog=Join-Path $OutputDirectory 'loop-inspector.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-loop-test --frames 80 --capture-frame 79 --capture (Join-Path $OutputDirectory 'loop-inspector.png') *> $loopLog
    if($LASTEXITCODE -ne 0){throw 'Walk loop inspector checks failed'}
    if(Select-String -LiteralPath $loopLog -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Loop inspector Vulkan validation failed'}
    $contactLog=Join-Path $OutputDirectory 'contact-inspector.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-contact-test --frames 80 --capture-frame 79 --capture (Join-Path $OutputDirectory 'contact-inspector.png') *> $contactLog
    if($LASTEXITCODE -ne 0){throw 'Contact calibration checks failed'}
    if(Select-String -LiteralPath $contactLog -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Contact inspector Vulkan validation failed'}
    $lockLog=Join-Path $OutputDirectory 'foot-lock.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-foot-lock-test --frames 480 --capture-frame 141 --capture (Join-Path $OutputDirectory 'foot-lock.png') *> $lockLog
    if($LASTEXITCODE -ne 0){throw 'Authored foot lock smoke failed'}
    if(!(Select-String -LiteralPath $lockLog -Pattern '\[Authored Lock Complete\] frames=480 gpu_reference=0' -Quiet)){throw 'Foot lock run ended early'}
    $gpuLockLog=Join-Path $OutputDirectory 'foot-lock-gpu.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-foot-lock-gpu-test --width 1000 --height 640 --frames 150 *> $gpuLockLog
    if($LASTEXITCODE -ne 0){throw 'Authored foot lock GPU reference checks failed'}
    if(!(Select-String -LiteralPath $gpuLockLog -Pattern '\[Authored Lock Complete\] frames=150 gpu_reference=1' -Quiet)){throw 'GPU foot lock run ended early'}
    foreach($path in @($lockLog,$gpuLockLog)){
        if(Select-String -LiteralPath $path -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Foot lock validation failed: $path"}
    }
    $routeLog=Join-Path $OutputDirectory 'route.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-route-test --frames 800 --capture-frame 367 --capture (Join-Path $OutputDirectory 'route.png') *> $routeLog
    if($LASTEXITCODE -ne 0){throw 'Locomotion route checks failed'}
    $routeGpuLog=Join-Path $OutputDirectory 'route-gpu.log'
    & .\build\Release\VulkanRenderingLab.exe --workbench-route-gpu-test --width 1000 --height 640 --frames 150 *> $routeGpuLog
    if($LASTEXITCODE -ne 0){throw 'Locomotion turn GPU references failed'}
    foreach($path in @($routeLog,$routeGpuLog)){
        if(Select-String -LiteralPath $path -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Route validation failed: $path"}
    }
    if(!(Select-String -LiteralPath $routeLog -Pattern '\[Route Complete\] frames=800' -Quiet)){throw 'Replay ended early'}
    if(!(Select-String -LiteralPath $routeGpuLog -Pattern '\[Route Complete\] frames=150.*gpu_reference=1' -Quiet)){throw 'GPU replay ended early'}
    Write-Output 'Authored walking, releases, replay routes, GPU references and inspector checks passed.'




} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
