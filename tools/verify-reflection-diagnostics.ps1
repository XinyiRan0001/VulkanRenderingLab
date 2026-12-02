param([string]$OutputDirectory='build/reflection-diagnostics-validation')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $projectRoot
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--rough-reflection-scene','--animated-scene','assets/models/character/character.glb',
        '--animation','Hello','--paused','--no-animation-panel','--verify-ray-query',
        '--width','641','--height','361','--reflection-samples','1','--reflection-temporal','on',
        '--reflection-temporal-mode','motion','--frames','8')
    $cases=@(
        @{name='result';view='result';extra=@('--camera-sweep','1.5')},
        @{name='history';view='history';extra=@('--camera-sweep','1.5')},
        @{name='rejection';view='rejection';extra=@('--camera-sweep','1.5')},
        @{name='split';view='split';extra=@('--camera-sweep','1.5')},
        @{name='disabled';view='split';extra=@('--reflection-temporal','off')},
        @{name='static';view='history';extra=@('--reflection-temporal-mode','static','--animation-time','.5')},
        @{name='resize';view='rejection';extra=@('--resize-after','4','--resize-width','801','--resize-height','451')},
        @{name='resolution';view='split';extra=@('--ao-resolution-cycle-test')})
    foreach($case in $cases){
        $prefix=Join-Path $OutputDirectory $case.name
        & .\build\Release\VulkanRenderingLab.exe @common --reflection-view $case.view --reflection-dump $prefix --capture-frame 8 --capture "$prefix.png" @($case.extra) *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){
            throw "Reflection diagnostics failed: $($case.name), see $prefix.log"
        }
        $rows=Select-String -Path "$prefix.log" -Pattern '\[Reflection Display Verify\]'
        if($rows.Count -ne 8){throw "Missing diagnostic pixel checks: $prefix"}
        Write-Output "Passed $($case.name): reasons, ages, colors, split selection and sync"
    }
    python tools/analyze-reflection-diagnostics.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Diagnostic invariance analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
