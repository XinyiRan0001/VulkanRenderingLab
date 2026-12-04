param([string]$OutputDirectory='build/platform-final')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location $root
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($view in @('side','rear-oblique')){
        $prefix=Join-Path $OutputDirectory $view;$log=$prefix+'.log';$started=[DateTime]::UtcNow
        & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review --review-platform-walk --review-view $view --review-keyframes --review-skinning-only --frames 2700 --width 1280 --height 800 --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Platform walk failed: $view"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $view"}
        if(@(Select-String -LiteralPath $log -Pattern '\[Skinning Verify\]').Count -ne 2700){throw "GPU skinning trace incomplete: $view"}
        $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'));$last=$rows[-1]
        if($rows.Count -ne 2700 -or $last.stair_entries -ne '1' -or $last.stair_exits -ne '1' -or $last.platform_visits -ne '1' -or $last.platform_descents -ne '1' -or $last.stair_travel_stage -ne '0' -or [double]$last.speed -ne 0){throw "Platform route did not finish on ground: $view"}
        foreach($stage in 0..6){if(!($rows | Where-Object stair_travel_stage -eq $stage)){throw "Missing travel stage $stage : $view"}}
        $platform=@($rows | Where-Object platform -eq '1')
        if(!($platform | Where-Object {[double]$_.body_z -gt .25}) -or !($platform | Where-Object {[double]$_.body_z -lt -.25})){throw "Missing platform lateral travel: $view"}
        foreach($row in $rows){foreach($side in @('left','right')){
            if($row.platform -eq '1'){
                if([double]$row."${side}_surface_clearance" -lt -.0002 -or [double]$row."${side}_platform_overhang" -gt .0002){throw "Platform contact failed: $view frame $($row.frame)"}
                if([math]::Abs([double]$row.body_y-.64) -gt .0001){throw "Platform body support height lost: $view"}
            }
            if($row.stair_travel_stage -eq '2' -and $row.left_tread -eq '4' -and $row.right_tread -eq '4' -and [double]$row."${side}_surface_clearance" -lt -.0002){throw "Descending transfer penetrated shoe: $view frame $($row.frame)"}
            if($row.stair_travel_stage -eq '3' -and ([double]$row."${side}_stair_clearance" -lt -.0002 -or [double]$row."${side}_stair_error" -gt .01)){throw "Stair placement failed: $view frame $($row.frame)"}
        }}
        if(@(Get-ChildItem -LiteralPath $OutputDirectory -Filter "$view.frame*.png" | Where-Object LastWriteTimeUtc -ge $started).Count -ne 16){throw "Missing platform images: $view"}
        Write-Output "Platform native route passed: $view (2700 frames)"
    }
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync;Pop-Location}
