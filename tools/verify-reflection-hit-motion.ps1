param([string]$OutputDirectory='build/reflection-hit-motion-validation',[switch]$SequenceQuality)
$ErrorActionPreference='Stop'
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--reflection-motion-scene','--reflection-samples','1','--width','641','--height','361')
    $cases=@(
        @{name='baseline';frames=32;extra=@('--reflection-hit-reprojection','off')},
        @{name='hit';frames=32;extra=@('--reflection-hit-reprojection','on')},
        @{name='reference';frames=32;extra=@('--reflection-temporal','off','--reflection-samples','256')},
        @{name='zero-baseline';frames=12;extra=@('--reflection-object-offset','0')},
        @{name='zero-hit';frames=12;extra=@('--reflection-object-offset','0','--reflection-hit-reprojection','on')},
        @{name='resize';frames=16;extra=@('--reflection-hit-reprojection','on','--resize-after','8','--resize-width','801','--resize-height','451')},
        @{name='resolution';frames=8;extra=@('--reflection-hit-reprojection','on','--ao-resolution-cycle-test')},
        @{name='split';frames=8;extra=@('--reflection-hit-reprojection','on','--ray-blas','split')},
        @{name='cycle-rebuild';frames=12;extra=@('--reflection-hit-reprojection','on','--reflection-hit-cycle-test','--resize-after','6','--resize-width','801','--resize-height','451')},
        @{name='cycle';frames=12;extra=@('--reflection-hit-reprojection','on','--reflection-hit-cycle-test')})
    if($SequenceQuality){
        foreach($stop in @(8,16,24)){
            $cases+=@(
                @{name="frame$stop-baseline";frames=$stop;extra=@('--reflection-hit-reprojection','off')},
                @{name="frame$stop-hit";frames=$stop;extra=@('--reflection-hit-reprojection','on')},
                @{name="frame$stop-reference";frames=$stop;extra=@('--reflection-temporal','off','--reflection-samples','256')})
        }
    }
    foreach($case in $cases){
        $prefix=Join-Path $OutputDirectory $case.name
        & .\build\Release\VulkanRenderingLab.exe @common --frames $case.frames --verify-ray-query --reflection-dump $prefix --capture-frame $case.frames --capture "$prefix.png" @($case.extra) *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){
            throw "Hit motion validation failed: $($case.name), see $prefix.log"
        }
        if((Select-String -Path "$prefix.log" -Pattern '\[Reflection Hit Motion Verify\]').Count -ne $case.frames){throw "Missing hit projection checks: $prefix"}
        if($case.name -in @('hit','resize','resolution','split','cycle-rebuild','cycle') -or $case.name -like 'frame*-hit'){
            $last=(Select-String -Path "$prefix.log" -Pattern '\[Reflection Hit Motion Verify\]')[-1].Line
            if($last -notmatch 'enabled=1 attempted=[1-9]\d* reused=[1-9]'){throw "Hit projection was not exercised: $prefix"}
        }
        Write-Output "Passed $($case.name): projection, rejection, blend, raster/ray geometry and sync"
    }
    # Balanced order; performance runs omit CPU/GPU readback verification. Skip
    # 32 completed warmup frames in the analyzer and retain individual samples.
    Remove-Item Env:VK_INSTANCE_LAYERS -ErrorAction SilentlyContinue
    Remove-Item Env:VK_LAYER_VALIDATE_SYNC -ErrorAction SilentlyContinue
    for($run=0;$run -lt 4;++$run){
        $mode=if($run -in @(0,3)){'off'}else{'on'}
        $prefix=Join-Path $OutputDirectory "timing-$run-$mode"
        & .\build\Release\VulkanRenderingLab.exe @common --frames 160 --reflection-hit-reprojection $mode --reflection-motion-timing "$prefix.csv" *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Hit motion timing failed: $prefix"}
    }
    $sequenceFlag=if($SequenceQuality){'sequence'}else{'final'}
    python tools/analyze-reflection-hit-motion.py $OutputDirectory $sequenceFlag
    if($LASTEXITCODE -ne 0){throw 'Hit motion analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
