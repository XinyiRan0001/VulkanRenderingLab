param([string]$OutputDirectory='build/handling-final')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location $root
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    & ./build/Release/ManualStairTests.exe assets/models/character/final.glb --handling (Join-Path $OutputDirectory 'metrics.csv') *> (Join-Path $OutputDirectory 'cpu.log')
    if($LASTEXITCODE -ne 0){throw 'Handling CPU acceptance failed'}
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($scenario in @('turns','platform')){
        $count=if($scenario -eq 'turns'){1080}else{2700}
        $mode=if($scenario -eq 'turns'){'--review-handling'}else{'--review-platform-walk'}
        $view=if($scenario -eq 'turns'){'side'}else{'rear-oblique'}
        $prefix=Join-Path $OutputDirectory $scenario;$log=$prefix+'.log';$started=[DateTime]::UtcNow
        & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review $mode --review-view $view --review-keyframes --review-skinning-only --frames $count --width 1280 --height 800 --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Handling renderer failed: $scenario"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $scenario"}
        if(@(Select-String -LiteralPath $log -Pattern '\[Skinning Verify\]').Count -ne $count){throw "GPU skinning trace incomplete: $scenario"}
        $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'));$last=$rows[-1]
        if($rows.Count -ne $count -or [double]$last.speed -ne 0 -or $last.stair_travel_stage -ne '0' -or $last.stop_stage -ne '4'){throw "Handling route did not settle: $scenario"}
        if($scenario -eq 'turns' -and ($rows | Where-Object stair_entries -ne '0')){throw 'Ground turn probe unexpectedly entered stairs'}
        if($scenario -eq 'platform' -and ($last.platform_visits -ne '1' -or $last.platform_descents -ne '1' -or $last.stair_exits -ne '1')){throw 'Platform handling route did not finish traversal'}
        foreach($row in $rows | Where-Object platform -eq '1'){foreach($side in @('left','right')){if([double]$row."${side}_surface_clearance" -lt -.0002 -or [double]$row."${side}_platform_overhang" -gt .0002){throw "Platform support failed: frame $($row.frame)"}}}
        if(@(Get-ChildItem -LiteralPath $OutputDirectory -Filter "$scenario.frame*.png" | Where-Object LastWriteTimeUtc -ge $started).Count -ne 16){throw "Missing handling keyframes: $scenario"}
        Write-Output "Handling native route passed: $scenario ($count frames)"
    }
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync;Pop-Location}
