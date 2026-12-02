param([string]$OutputDirectory='build/reflection-bilinear-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--reflection-motion-scene','--reflection-hit-reprojection','on','--reflection-samples','1','--width','641','--height','361')
    $cases=@()
    foreach($stop in @(8,16,24,32)){
        foreach($mode in @('nearest','bilinear','reference')){
            $extra=if($mode -eq 'reference'){@('--reflection-temporal','off','--reflection-samples','256')}else{@('--reflection-history-sampling',$mode)}
            $cases+=@{name="frame$stop-$mode";frames=$stop;extra=$extra;sampling=$(if($mode -eq 'bilinear'){'bilinear'}else{'nearest'})}
        }
    }
    $cases+=@(
        @{name='inactive-nearest';frames=12;sampling='nearest';extra=@('--reflection-hit-reprojection','off')},
        @{name='inactive-bilinear';frames=12;sampling='bilinear';extra=@('--reflection-hit-reprojection','off','--reflection-history-sampling','bilinear')},
        @{name='stationary';frames=12;sampling='bilinear';extra=@('--reflection-object-offset','0','--reflection-history-sampling','bilinear')},
        @{name='cycle-rebuild';frames=12;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--reflection-history-cycle-test','--resize-after','6','--resize-width','801','--resize-height','451')},
        @{name='split';frames=8;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--ray-blas','split')},
        @{name='step';frames=8;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--reflection-object-step-test')},
        @{name='display-split';frames=8;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--reflection-view','split')},
        @{name='display-age';frames=8;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--reflection-view','history')},
        @{name='disabled';frames=4;sampling='bilinear';extra=@('--reflection-history-sampling','bilinear','--reflection-temporal','off')})
    foreach($case in $cases){
        $prefix=Join-Path $OutputDirectory $case.name
        & .\build\Release\VulkanRenderingLab.exe @common --frames $case.frames --verify-ray-query --reflection-dump $prefix --capture-frame $case.frames --capture "$prefix.png" @($case.extra) *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){
            throw "Bilinear validation failed: $prefix.log"
        }
        $rows=Select-String -Path "$prefix.log" -Pattern '\[Reflection Hit Motion Verify\]'
        if($rows.Count -ne $case.frames -or $rows[-1].Line -notmatch "sampling=$($case.sampling)"){throw "Missing sampling checks: $prefix"}
        if($case.name -eq 'frame32-bilinear' -and $rows[-1].Line -notmatch 'valid_taps=[1-9]\d* partial=[1-9]'){
            throw 'Four-tap and partial-support histories were not exercised'
        }
        if($case.name -eq 'step'){
            $line=$rows[4].Line
            if($line -notmatch 'attempted=(\d+) reused=(\d+)' -or [int]$Matches[2] -ge [int]$Matches[1]){
                throw 'Step did not exercise all-invalid history rejection'
            }
        }
        Write-Output "Passed $($case.name)"
    }
    Remove-Item Env:VK_INSTANCE_LAYERS -ErrorAction SilentlyContinue
    Remove-Item Env:VK_LAYER_VALIDATE_SYNC -ErrorAction SilentlyContinue
    for($run=0;$run -lt 4;++$run){
        $mode=if($run -in @(0,3)){'nearest'}else{'bilinear'}
        $prefix=Join-Path $OutputDirectory "timing-$run-$mode"
        & .\build\Release\VulkanRenderingLab.exe @common --frames 160 --reflection-history-sampling $mode --reflection-motion-timing "$prefix.csv" *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Bilinear timing failed: $prefix"}
    }
    python tools/analyze-reflection-bilinear.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Bilinear analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
