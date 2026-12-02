param([string]$OutputDirectory='build/reflection-variance-validation',[switch]$TimingOnly)
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'; $env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--reflection-motion-scene','--reflection-hit-reprojection','on','--width','641','--height','361')
    function RunCase($name,$arguments){
        $prefix=Join-Path $OutputDirectory $name
        & .\build\Release\VulkanRenderingLab.exe @common @arguments *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Variance test failed: $prefix"}
        Write-Output "Passed $name"
    }
    if(!$TimingOnly){
    foreach($stop in @(8,16,32)){
        foreach($samples in @(2,4)){
            foreach($method in @('fixed','spatial','temporal')){
                $name="frame$stop-$samples-$method"
                $enabled=if($method -eq 'fixed'){'off'}else{'on'}
                $score=if($method -eq 'spatial'){'spatial'}else{'temporal'}
                RunCase $name @('--frames',"$stop",'--reflection-samples',"$samples",'--reflection-adaptive',$enabled,'--reflection-adaptive-score',$score,'--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
            }
        }
        $name="frame$stop-reference"
        RunCase $name @('--frames',"$stop",'--reflection-samples','256','--reflection-temporal','off','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
    }
    foreach($method in @('fixed','spatial','temporal')){
        $enabled=if($method -eq 'fixed'){'off'}else{'on'}
        $score=if($method -eq 'spatial'){'spatial'}else{'temporal'}
        $name="control-$method"
        RunCase $name @('--frames','8','--reflection-samples','1','--reflection-adaptive',$enabled,'--reflection-adaptive-score',$score,'--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
        $name="step-$method"
        RunCase $name @('--frames','8','--reflection-samples','2','--reflection-adaptive',$enabled,'--reflection-adaptive-score',$score,'--reflection-object-step-test','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name),'--reflection-dump-frames','4,5,8')
    }
    RunCase 'stationary' @('--width','321','--height','181','--frames','64','--reflection-samples','1','--reflection-adaptive','on','--reflection-fixed-phase','--reflection-object-offset','0','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory 'stationary'),'--reflection-dump-frames','1,32,64')
    RunCase 'rebuild' @('--frames','12','--reflection-samples','2','--reflection-adaptive','on','--reflection-view','samples','--resize-after','4','--resize-width','801','--resize-height','451','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory 'rebuild'))
    RunCase 'bilinear' @('--frames','12','--reflection-samples','2','--reflection-adaptive','on','--reflection-history-sampling','bilinear','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory 'bilinear'))
    RunCase 'disabled' @('--frames','8','--reflection-samples','2','--reflection-adaptive','on','--reflection-temporal','off','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory 'disabled'))
    }
    Remove-Item Env:VK_INSTANCE_LAYERS -ErrorAction SilentlyContinue
    Remove-Item Env:VK_LAYER_VALIDATE_SYNC -ErrorAction SilentlyContinue
    $order=@('2-fixed','2-spatial','2-temporal','4-fixed','4-spatial','4-temporal','4-temporal','4-spatial','4-fixed','2-temporal','2-spatial','2-fixed')
    for($i=0;$i -lt $order.Count;++$i){
        $samples,$method=$order[$i].Split('-')
        $enabled=if($method -eq 'fixed'){'off'}else{'on'}
        $score=if($method -eq 'spatial'){'spatial'}else{'temporal'}
        $name="timing-$i-$samples-$method"
        RunCase $name @('--frames','160','--reflection-samples',$samples,'--reflection-adaptive',$enabled,'--reflection-adaptive-score',$score,'--reflection-motion-timing',(Join-Path $OutputDirectory "$name.csv"))
    }
    python tools/analyze-reflection-variance.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Variance analysis failed'}
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers; $env:VK_LAYER_VALIDATE_SYNC=$oldSync; Pop-Location}
