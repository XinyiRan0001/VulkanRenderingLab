param([string]$OutputDirectory = 'build/reflection-reprojection-validation')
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
        '--animation','Hello','--paused','--verify-ray-query','--width','640','--height','360','--frames','24')
    $cases=@(
        @{name='static';extra=@('--animation-time','0.5')},
        @{name='animated';extra=@()},
        @{name='camera';extra=@('--animation-time','0.5','--camera-sweep','1.5')},
        @{name='combined';extra=@('--camera-sweep','1.5')})
    foreach($case in $cases) {
        foreach($reference in @($false,$true)) {
            $name=$case.name+$(if($reference){'-reference'}else{'-motion'})
            $prefix=Join-Path $OutputDirectory $name
            $sampling=if($reference){@('--reflection-samples','256','--reflection-temporal','off')}else{
                @('--reflection-samples','1','--reflection-temporal','on','--reflection-temporal-mode','motion')}
            & .\build\Release\VulkanRenderingLab.exe @common @($case.extra) @sampling --reflection-dump $prefix --capture-frame 24 --capture "$prefix.png" *> "$prefix.log"
            if($LASTEXITCODE -ne 0) {throw "Reflection case failed: $name (see $prefix.log)"}
            if(Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet) {
                throw "Validation failed: $name"
            }
            $records=Select-String -Path "$prefix.log" -Pattern '\[Reflection Temporal Verify\]'
            if($records.Count -ne 24){throw "Missing completed frames: $name"}
            if(!$reference -and !($records[-1].Line -match 'previous=23 .*mode=motion reused=[1-9]')) {
                throw "Motion history was not reused: $name"
            }
            Write-Output "Passed $name"
        }
    }
    foreach($mode in @('static','motion')) {
        $prefix=Join-Path $OutputDirectory "cycle-$mode"
        & .\build\Release\VulkanRenderingLab.exe @common --reflection-temporal-mode $mode --reflection-temporal-cycle-test --animation-controls-test --resize-after 12 --resize-width 800 --resize-height 450 *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)) {
            throw "History toggle/configuration/resize failed: $mode"
        }
        $last=(Select-String -Path "$prefix.log" -Pattern '\[Reflection Temporal Verify\]')[-1].Line
        if($last -notmatch "mode=$mode"){throw "Resize lost temporal mode: $mode"}
        Write-Output "Passed cycle-$mode"
    }
    python tools/analyze-reflection-reprojection.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Reflection quality analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
