param([string]$OutputDirectory='build/stair-acceptance',[switch]$SkipCpu)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$previousLayers=$env:VK_INSTANCE_LAYERS;$previousSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    if(!$SkipCpu){
        & ./build/Release/ManualStairTests.exe assets/models/character/final.glb --acceptance (Join-Path $OutputDirectory 'interruptions.csv') *> (Join-Path $OutputDirectory 'cpu.log')
        if($LASTEXITCODE -ne 0){throw 'CPU stair interruption acceptance failed'}
    }
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($view in @('side','front','rear-oblique')){
        $directory=Join-Path $OutputDirectory $view;New-Item -ItemType Directory -Force -Path $directory | Out-Null
        $prefix=Join-Path $directory 'frame';$log=Join-Path $directory 'renderer.log'
        $captureStarted=[DateTime]::UtcNow
        $extra=@(if($view -eq 'side'){'--review-skinning-only'})
        & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review --review-stair-acceptance --review-view $view --review-keyframes --frames 1200 --width 1280 --height 800 --capture $prefix @extra *> $log
        if($LASTEXITCODE -ne 0){throw "Native stair acceptance failed: $view"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $view"}
        $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'))
        if($rows.Count -ne 1200 -or $rows[-1].left_tread -ne '0' -or $rows[-1].right_tread -ne '0' -or $rows[-1].stair_active -ne '0'){throw "Incomplete acceptance path: $view"}
        foreach($row in $rows){foreach($side in @('left','right')){if([double]$row."${side}_stair_clearance" -lt -.0002 -or [double]$row."${side}_stair_error" -gt .01){throw "Shoe penetration / reach failed: $view frame $($row.frame)"}}}
        if(@(Get-ChildItem -LiteralPath $directory -Filter '*.png' | Where-Object {$_.LastWriteTimeUtc -ge $captureStarted}).Count -ne 16){throw "Missing fresh inspection images: $view"}
        Write-Output "Native acceptance passed: $view"
    }
} finally {$env:VK_INSTANCE_LAYERS=$previousLayers;$env:VK_LAYER_VALIDATE_SYNC=$previousSync;Pop-Location}
