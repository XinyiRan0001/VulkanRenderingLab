param([string]$OutputDirectory='build/reflection-adaptive-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--reflection-motion-scene','--reflection-hit-reprojection','on','--width','641','--height','361','--reflection-adaptive-score','spatial')
    function RunCase($name,$arguments){
        $prefix=Join-Path $OutputDirectory $name
        & .\build\Release\VulkanRenderingLab.exe @common @arguments *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Adaptive test failed: $prefix"}
        Write-Output "Passed $name"
    }
    foreach($stop in @(8,16,32)){
        foreach($samples in @(1,2,4)){
            foreach($mode in @('off','on')){
                $name="frame$stop-$samples-$mode"
                RunCase $name @('--frames',"$stop",'--reflection-samples',"$samples",'--reflection-adaptive',$mode,'--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
            }
        }
        $name="frame$stop-reference"
        RunCase $name @('--frames',"$stop",'--reflection-samples','256','--reflection-temporal','off','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
    }
    RunCase 'heatmap' @('--frames','12','--reflection-samples','2','--reflection-adaptive','on','--reflection-view','samples','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory 'heatmap'),'--capture',(Join-Path $OutputDirectory 'heatmap.png'),'--capture-frame','11','--resize-after','4','--resize-width','801','--resize-height','451')
    foreach($mode in @('off','on')){
        $name="step-$mode"
        RunCase $name @('--frames','8','--reflection-samples','2','--reflection-adaptive',$mode,'--reflection-object-step-test','--verify-ray-query','--reflection-dump',(Join-Path $OutputDirectory $name))
    }
    Remove-Item Env:VK_INSTANCE_LAYERS -ErrorAction SilentlyContinue
    Remove-Item Env:VK_LAYER_VALIDATE_SYNC -ErrorAction SilentlyContinue
    $modes=@(@(1,'off'),@(2,'off'),@(4,'off'),@(2,'on'),@(4,'on'),@(4,'on'),@(2,'on'),@(4,'off'),@(2,'off'),@(1,'off'))
    for($i=0;$i -lt $modes.Count;++$i){
        $samples,$mode=$modes[$i]
        $name="timing-$i-$samples-$mode"
        RunCase $name @('--frames','160','--reflection-samples',"$samples",'--reflection-adaptive',$mode,'--reflection-motion-timing',(Join-Path $OutputDirectory "$name.csv"))
    }
    python tools/analyze-reflection-adaptive.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Adaptive analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
