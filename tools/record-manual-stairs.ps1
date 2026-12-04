param([string]$OutputDirectory='build/manual-stair-review',[switch]$Turn,[switch]$VerifySkinning,[int]$Width=1280,[int]$Height=800)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $prefix=Join-Path $OutputDirectory 'frame'
    $log=Join-Path $OutputDirectory 'renderer.log'
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $count=if($Turn){1020}else{600}
    $reviewOption=if($Turn){'--review-stair-turn'}else{'--review-manual-stairs'}
    $extra=@(if($VerifySkinning){'--review-skinning-only'})
    & ./build/Release/VulkanRenderingLab.exe --workbench-stairs-review $reviewOption --frames $count --width $Width --height $Height --capture-every-frame --capture $prefix @extra *> $log
    if($LASTEXITCODE -ne 0){throw "Manual stair recording failed: $log"}
    if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation failed: $log"}
    $video=if($Turn){'turn-forward-descent.mp4'}else{'manual-up-down.mp4'}
    & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v $count -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart (Join-Path $OutputDirectory $video)
    if($LASTEXITCODE -ne 0){throw 'Manual stair video encoding failed'}
    $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'))
    if($rows.Count -ne $count){throw 'Incomplete manual stair trace'}
    if(!($rows | Where-Object {$_.left_tread -eq '4' -and $_.right_tread -eq '4' -and $_.stair_active -eq '0'})){throw 'Did not stand at top landing'}
    $last=$rows[-1]
    if($last.left_tread -ne '0' -or $last.right_tread -ne '0' -or $last.stair_active -ne '0'){throw 'Did not return to ground'}
    if($Turn -and [Math]::Abs([int]$last.turn_sector) -ne 4){throw 'Did not face downstairs'}
    $previous=$null
    $armSamples=0;$oppositeArms=0
    foreach($row in $rows){
        if($row.manual_stairs -ne '1'){throw 'Manual mode was lost'}
        foreach($side in @('left','right')){
            if([double]$row."${side}_stair_clearance" -lt -.005 -or [double]$row."${side}_stair_error" -gt .01){throw 'Stair clearance or reach failed'}
        }
        if([int]$row.descent_drops -gt 0 -and $row.stair_active -eq '1' -and [Math]::Abs([double]$row.leg_lead) -gt .15){++$armSamples;if([double]$row.leg_lead*[double]$row.opposite_arm_lead -gt 0){++$oppositeArms}}
        foreach($side in @('left','right')){
            $index=if($side -eq 'left'){'0'}else{'1'}
            $planted=$row.stair_active -eq '0' -or $row.stair_side -ne $index -or ([int]$row.descent_drops -gt 0 -and [double]$row.stair_phase -ge .8)
            if($planted -and ([double]$row."${side}_support_gap" -gt .005 -or [double]$row."${side}_support_coverage" -lt .18)){throw 'Shoe not supported by selected tread'}
        }
        if($Turn -and $previous -and $row.stair_active -eq '1' -and $previous.stair_active -eq '1' -and $row.stair_kind -eq '2' -and $previous.stair_kind -eq '2' -and $row.stair_side -eq $previous.stair_side){
            $support=if($row.stair_side -eq '0'){'right'}else{'left'}
            $squared=0
            foreach($axis in @('x','y','z')){$delta=[double]$row."${support}_pivot_$axis"-[double]$previous."${support}_pivot_$axis";$squared+=$delta*$delta}
            if($squared -gt .000001){throw 'Planted foot slid during turn'}
        }
        $previous=$row
    }
    if($armSamples -lt 100 -or $oppositeArms -lt $armSamples*.98){throw 'Descent contralateral arm check failed'}
    Write-Output "Manual stair review passed (turn=$Turn); native geometry, reach, end state and validation checked."
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
