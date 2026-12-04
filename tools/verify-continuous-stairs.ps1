param([string]$OutputDirectory='build/continuous-stairs-final')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS;$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location $root
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($view in @('side','front')){
        $prefix=Join-Path $OutputDirectory $view;$log=$prefix+'.log';$started=[DateTime]::UtcNow
        & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review --review-continuous-stairs --review-view $view --review-keyframes --review-skinning-only --frames 1800 --width 1280 --height 800 --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Continuous stair renderer failed: $view"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $view"}
        if(@(Select-String -LiteralPath $log -Pattern '\[Skinning Verify\]').Count -ne 1800){throw "Missing GPU skinning verification: $view"}
        $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'));$last=$rows[-1]
        if($rows.Count -ne 1800 -or $last.stair_entries -ne '1' -or $last.stair_exits -ne '1' -or $last.stair_travel_stage -ne '0' -or $last.stop_stage -ne '4' -or [double]$last.speed -ne 0){throw "Continuous route failed to finish: $view"}
        foreach($stage in 0..6){if(!($rows | Where-Object stair_travel_stage -eq $stage)){throw "Missing transfer stage $stage : $view"}}
        foreach($row in $rows | Where-Object stair_travel_stage -eq '3'){
            foreach($side in @('left','right')){if([double]$row."${side}_stair_clearance" -lt -.0002 -or [double]$row."${side}_stair_error" -gt .01){throw "Stair contact failed: $view frame $($row.frame)"}}
        }
        if(@(Get-ChildItem -LiteralPath $OutputDirectory -Filter "$view.frame*.png" | Where-Object LastWriteTimeUtc -ge $started).Count -ne 16){throw "Missing fresh continuous keyframes: $view"}
        Write-Output "Continuous native route passed: $view (1800 frames)"
    }
} finally {$env:VK_INSTANCE_LAYERS=$previousLayers;$env:VK_LAYER_VALIDATE_SYNC=$previousSync;Pop-Location}
