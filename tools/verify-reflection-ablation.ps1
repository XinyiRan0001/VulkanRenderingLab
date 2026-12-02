param([string]$OutputDirectory='build/reflection-ablation-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $modes=@(
        @{name='nearest';sampling='nearest';support='off'},
        @{name='interpolation';sampling='bilinear';support='off'},
        @{name='support';sampling='nearest';support='on'},
        @{name='combined';sampling='bilinear';support='on'})
    $common=@('--reflection-motion-scene','--reflection-hit-reprojection','on','--reflection-samples','1','--width','641','--height','361')
    foreach($stop in @(8,16,24,32)){
        foreach($mode in $modes){
            $prefix=Join-Path $OutputDirectory "frame$stop-$($mode.name)"
            & .\build\Release\VulkanRenderingLab.exe @common --frames $stop --reflection-history-sampling $mode.sampling --reflection-history-support $mode.support --verify-ray-query --reflection-dump $prefix *> "$prefix.log"
            if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Ablation failed: $prefix"}
            Write-Output "Passed frame$stop-$($mode.name)"
        }
        $prefix=Join-Path $OutputDirectory "frame$stop-reference"
        & .\build\Release\VulkanRenderingLab.exe @common --frames $stop --reflection-temporal off --reflection-samples 256 --verify-ray-query --reflection-dump $prefix *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Moving reference failed: $prefix"}
    }
    foreach($mode in $modes){
        $prefix=Join-Path $OutputDirectory "step-$($mode.name)"
        & .\build\Release\VulkanRenderingLab.exe @common --frames 8 --reflection-history-sampling $mode.sampling --reflection-history-support $mode.support --reflection-object-step-test --verify-ray-query --reflection-dump $prefix *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Step ablation failed: $prefix"}
    }
    $prefix=Join-Path $OutputDirectory 'support-cycle'
    & .\build\Release\VulkanRenderingLab.exe @common --frames 12 --reflection-history-sampling bilinear --reflection-history-support on --reflection-support-cycle-test --resize-after 2 --resize-width 801 --resize-height 451 --verify-ray-query --reflection-dump $prefix *> "$prefix.log"
    if($LASTEXITCODE -ne 0){throw 'Support policy did not survive rebuilding'}

    # A constant 256-spp image isolates feedback changes from new sampling noise.
    # Dumps are sparse; readback verification still runs on every submitted frame.
    foreach($mode in $modes){
        $prefix=Join-Path $OutputDirectory "stationary-$($mode.name)"
        & .\build\Release\VulkanRenderingLab.exe --reflection-motion-scene --reflection-hit-reprojection on --reflection-history-sampling $mode.sampling --reflection-history-support $mode.support --reflection-object-offset 0 --reflection-fixed-phase --reflection-samples 256 --width 321 --height 181 --frames 512 --verify-ray-query --reflection-dump $prefix --reflection-dump-frames '1,64,256,512' *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Stationary feedback test failed: $prefix"}
        Write-Output "Passed stationary-$($mode.name): 512 verified frames"
    }
    $prefix=Join-Path $OutputDirectory 'stationary-reference'
    & .\build\Release\VulkanRenderingLab.exe --reflection-motion-scene --reflection-hit-reprojection off --reflection-object-offset 0 --reflection-temporal-mode static --reflection-history-support off --reflection-samples 256 --width 321 --height 181 --frames 32 --verify-ray-query --reflection-dump $prefix --reflection-dump-frames '1,32' *> "$prefix.log"
    if($LASTEXITCODE -ne 0){throw 'Stationary 32x256 reference failed'}
    Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.log' | ForEach-Object {
        if(Select-String -LiteralPath $_.FullName -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation failure in $($_.Name)"}
    }
    Remove-Item Env:VK_INSTANCE_LAYERS -ErrorAction SilentlyContinue
    Remove-Item Env:VK_LAYER_VALIDATE_SYNC -ErrorAction SilentlyContinue
    $order=@(0,1,2,3,3,2,1,0)
    for($run=0;$run -lt $order.Count;++$run){
        $mode=$modes[$order[$run]]
        $prefix=Join-Path $OutputDirectory "timing-$run-$($mode.name)"
        & .\build\Release\VulkanRenderingLab.exe @common --frames 160 --reflection-history-sampling $mode.sampling --reflection-history-support $mode.support --reflection-motion-timing "$prefix.csv" *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Ablation timing failed: $prefix"}
    }
    python tools/analyze-reflection-ablation.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Ablation analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
