param([string]$OutputDirectory='build/free-stairs-final')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$previousLayers=$env:VK_INSTANCE_LAYERS;$previousSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location $root
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($view in @('side','rear-oblique')){
        $prefix=Join-Path $OutputDirectory $view;$log=$prefix+'.log';$started=[DateTime]::UtcNow
        & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review --review-free-navigation --review-view $view --review-keyframes --review-skinning-only --frames 3300 --width 1280 --height 800 --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Free navigation renderer failed: $view"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $view"}
        if(@(Select-String -LiteralPath $log -Pattern '\[Skinning Verify\]').Count -ne 3300){throw "Incomplete GPU skinning verification: $view"}
        $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'));$last=$rows[-1]
        if($rows.Count -ne 3300 -or $last.stair_entries -ne '1' -or $last.stair_exits -ne '0' -or $last.navigation_waypoint -ne '5' -or $last.stair_travel_stage -ne '3' -or $last.left_tread -ne '1' -or $last.right_tread -ne '1' -or $last.stair_active -ne '0'){throw "Free navigation did not finish on first tread: $view"}
        if($rows | Where-Object {[int]$_.navigation_waypoint -lt 5 -and [int]$_.stair_entries -ne 0}){throw "Bypass unexpectedly entered stairs: $view"}
        if(!($rows | Where-Object {[double]$_.body_z -gt 2.3}) -or !($rows | Where-Object {[double]$_.body_z -lt -2.3}) -or !($rows | Where-Object {[double]$_.body_x -gt 5})){throw "Free route did not go around staircase: $view"}
        foreach($row in $rows | Where-Object stair_travel_stage -eq '3'){
            foreach($side in @('left','right')){if([double]$row."${side}_stair_clearance" -lt -.0002 -or [double]$row."${side}_stair_error" -gt .01){throw "Offset entry contact failed: $view frame $($row.frame)"}}
        }
        if(@(Get-ChildItem -LiteralPath $OutputDirectory -Filter "$view.frame*.png" | Where-Object LastWriteTimeUtc -ge $started).Count -ne 16){throw "Missing fresh free-navigation images: $view"}
        Write-Output "Free navigation passed: $view (3300 frames)"
    }
} finally {$env:VK_INSTANCE_LAYERS=$previousLayers;$env:VK_LAYER_VALIDATE_SYNC=$previousSync;Pop-Location}
