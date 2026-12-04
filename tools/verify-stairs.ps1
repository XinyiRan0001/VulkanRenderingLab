param([string]$OutputDirectory='build/stairs-validation',[switch]$SkipCpu)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    if(!$SkipCpu){
        & ./build/Release/AuthoredWalkingTests.exe assets/models/character/final.glb *> (Join-Path $OutputDirectory 'cpu.log')
        if($LASTEXITCODE -ne 0){throw 'CPU stair/flat-ground regression checks failed'}
    }
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $log=Join-Path $OutputDirectory 'renderer.log'
    & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-test --frames 540 --resize-after 150 --resize-width 1200 --resize-height 800 --capture-frame 130 --capture (Join-Path $OutputDirectory 'ascent.png') *> $log
    if($LASTEXITCODE -ne 0){throw 'Stair renderer checks failed'}
    if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Vulkan validation failed'}
    if(!(Select-String -LiteralPath $log -Pattern '\[Stair Complete\] frames=540 time=' -Quiet)){throw 'Stair replay ended early'}
    $inspectLog=Join-Path $OutputDirectory 'inspection.log'
    & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-inspect-test --frames 600 --resize-after 150 --resize-width 1200 --resize-height 800 --capture-frame 180 --capture (Join-Path $OutputDirectory 'inspection.png') *> $inspectLog
    if($LASTEXITCODE -ne 0){throw 'Inspection pause/step/slow-motion checks failed'}
    if(Select-String -LiteralPath $inspectLog -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Inspection Vulkan validation failed'}
    if(!(Select-String -LiteralPath $inspectLog -Pattern '\[Stair Complete\] frames=600 time=' -Quiet)){throw 'Inspection replay ended early'}
    foreach($marker in @(@{Name='lift';Phase='0.08'},@{Name='land';Phase='0.65'},@{Name='transfer';Phase='0.86'},@{Name='push-off';Phase='0.98'},@{Name='flat-foot';Phase='0.98';Flat=$true})){
        $markerLog=Join-Path $OutputDirectory ($marker.Name+'.log')
        $markerArgs=@('--workbench-stairs-inspect','--stair-inspect-move','2','--stair-inspect-phase',$marker.Phase,'--frames','2','--capture-frame','2','--capture',(Join-Path $OutputDirectory ($marker.Name+'.png')))
        if($marker.Flat){$markerArgs+='--stair-flat-foot'}
        & ./build/Release/VulkanRenderingLab.exe @markerArgs *> $markerLog
        if($LASTEXITCODE -ne 0){throw "Marker capture failed: $($marker.Name)"}
        if(Select-String -LiteralPath $markerLog -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Marker Vulkan validation failed'}
    }
    Write-Output "Stair rendering, contacts, inspection and rebuild checks passed. CPU checks skipped: $SkipCpu"
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
