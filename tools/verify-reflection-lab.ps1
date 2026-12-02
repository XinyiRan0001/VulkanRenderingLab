param([string]$OutputDirectory='build/reflection-lab-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'; $env:VK_LAYER_VALIDATE_SYNC='1'
    $prefix=Join-Path $OutputDirectory 'workbench'
    & .\build\Release\VulkanRenderingLab.exe --workbench-lab-test --frames 40 --resize-after 24 --resize-width 1000 --resize-height 640 --capture "$prefix.png" *> "$prefix.log"
    if($LASTEXITCODE -ne 0){throw "Lab workbench failed: $prefix.log"}
    if((Select-String -Path "$prefix.log" -Pattern '\[Reflection Lab\]').Count -ne 8){throw 'Missing settled lab/timing checks'}
    foreach($frame in @(3,7,11,15,20,28,35,39)){
        if(!(Test-Path "$prefix.png.lab-frame$frame.png")){throw "Missing lab capture $frame"}
    }
    foreach($method in @('fixed','spatial','temporal')){
        $enabled=if($method -eq 'fixed'){'off'}else{'on'}
        $score=if($method -eq 'spatial'){'spatial'}else{'temporal'}
        $prefix=Join-Path $OutputDirectory "variance-$method"
        & .\build\Release\VulkanRenderingLab.exe --reflection-motion-scene --reflection-hit-reprojection on --reflection-adaptive $enabled --reflection-adaptive-score $score --reflection-samples 2 --reflection-view variance --width 321 --height 181 --frames 8 --verify-ray-query --reflection-dump $prefix *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "Variance presentation check failed: $method"}
    }
    Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.log' | ForEach-Object {
        if(Select-String -LiteralPath $_.FullName -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation error: $($_.Name)"}
    }
    Write-Output 'Three policies, three presets, timing provenance, variance presentation, scene transitions and rebuilds passed.'
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers; $env:VK_LAYER_VALIDATE_SYNC=$oldSync; Pop-Location}
