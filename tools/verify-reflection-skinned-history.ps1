param([string]$Executable='build/Release/VulkanRenderingLab.exe',[switch]$Quality,[string]$CaseFilter='.*',[string[]]$QualityModes=@('baseline','tracked','guarded','reference'),[float]$VarianceStrength=4)
$ErrorActionPreference='Stop'
if('variance' -in $QualityModes -and 'variance-legacy' -notin $QualityModes){$QualityModes+=@('variance-legacy')}
$projectRoot=Split-Path -Parent $PSScriptRoot
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $projectRoot
try {
    $output='build/reflection-skinned-history-validation'
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $cases=@(
        @{name='baseline';extra=@('--reflection-hit-reprojection','off')},
        @{name='animated';extra=@()},
        @{name='variance';extra=@('--reflection-variance','on')},
        @{name='variance-legacy';extra=@('--reflection-variance','on','--reflection-variance-mode','legacy')},
        @{name='variance-cycle';extra=@('--reflection-variance-cycle-test','--frames','16')},
        @{name='variance-view';extra=@('--reflection-variance','on','--reflection-view','reconstruction-variance')},
        @{name='variance-source';extra=@('--reflection-variance','on','--reflection-view','variance-source')},
        @{name='variance-disabled';extra=@('--reflection-variance','on','--reflection-temporal','off','--reflection-view','variance-source')},
        @{name='variance-resize';extra=@('--reflection-variance','on','--resize-after','3','--resize-width','721','--resize-height','401')},
        @{name='variance-bilinear';extra=@('--reflection-variance','on','--reflection-history-sampling','bilinear')},
        @{name='guarded';extra=@('--reflection-boundary-filter','on')},
        @{name='guard-disabled';extra=@('--reflection-boundary-filter','on','--reflection-temporal','off','--reflection-view','split')},
        @{name='guard-static';extra=@('--reflection-boundary-filter','on','--reflection-temporal-mode','static','--animation-time','.52')},
        @{name='guard-hits';extra=@('--reflection-boundary-filter','on','--reflection-view','hits')},
        @{name='guard-confidence';extra=@('--reflection-boundary-filter','on','--reflection-view','confidence')},
        @{name='guard-disocclusion';extra=@('--reflection-boundary-filter','on','--reflection-view','disocclusion')},
        @{name='guard-resize';extra=@('--reflection-boundary-filter','on','--resize-after','3','--resize-width','721','--resize-height','401')},
        @{name='final';extra=@('--animated-scene','assets/models/character/final.glb','--animation','walking','--no-animation-panel')},
        @{name='rigid';extra=@()},
        @{name='orbit';extra=@('--camera-sweep','1.5')},
        @{name='bilinear';extra=@('--reflection-history-sampling','bilinear')},
        @{name='linear';extra=@('--skinning','linear','--skinning-normals','transformed')},
        @{name='split';extra=@('--ray-blas','split')},
        @{name='gather-all';extra=@('--ray-gather','all')},
        @{name='resize';extra=@('--resize-after','3','--resize-width','721','--resize-height','401')},
        @{name='seek-toggle';extra=@('--frames','16','--animation-controls-test','--reflection-hit-cycle-test')})
    foreach($case in $cases){
        if($case.name -notmatch $CaseFilter){continue}
        $log=Join-Path $output ($case.name+'.log')
        if($case.name -eq 'rigid'){
            & $Executable --reflection-motion-scene --reflection-hit-reprojection on --reflection-history-sampling bilinear --verify-ray-query --width 641 --height 361 --frames 8 --reflection-samples 1 *> $log
            if($LASTEXITCODE -ne 0 -or (Select-String -Path $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Rigid regression failed: $log"}
            if((Get-Content -Raw $log) -notmatch '\[Reflection Hit Motion Verify\] enabled=1 attempted=[1-9]\d* reused=[1-9]\d* .*mode=rigid'){throw "Rigid history not reused: $log"}
            Write-Host 'PASS rigid: translation history and bilinear CPU reference unchanged'
            continue
        }
        & $Executable --rough-reflection-scene --animated-scene assets/models/character/character.glb --animation Hello --paused --verify-ray-query --width 641 --height 361 --frames 8 --reflection-samples 1 --reflection-temporal on --reflection-temporal-mode motion --reflection-hit-reprojection on --capture-frame 8 --capture "$output/$($case.name).png" @($case.extra) *> $log
        if($LASTEXITCODE -ne 0){throw "Skinned history case failed: $log"}
        $content=Get-Content -Raw -LiteralPath $log
        if($content -match 'VUID-|SYNC-HAZARD|Validation Error|Application error'){throw "Validation failed: $log"}
        $rows=[regex]::Matches($content,'\[Ray Previous Geometry Verify\] triangles=(\d+) previous_position_error=([\d.eE+-]+) max_vertex_motion=([\d.eE+-]+)')
        if($rows.Count -lt 6){throw "Missing previous-pose GPU checks: $log"}
        $moving=$false
        foreach($row in $rows){
            $errorValue=[double]::Parse($row.Groups[2].Value,[cultureinfo]::InvariantCulture)
            $motion=[double]::Parse($row.Groups[3].Value,[cultureinfo]::InvariantCulture)
            if($errorValue -gt .0003){throw "Incorrect previous triangle positions: $log"}
            if($motion -gt .00001){$moving=$true}
        }
        if(!$moving -and $case.name -ne 'guard-static'){throw "Animation never produced distinct previous/current positions: $log"}
        if($content -notmatch '\[Reflection Temporal Verify\]'){throw "Existing temporal path not verified: $log"}
        if($case.name -notin @('baseline','seek-toggle','guard-static','guard-disabled','variance-disabled') -and $content -notmatch '\[Reflection Hit Motion Verify\] enabled=1 attempted=[1-9]\d* reused=[1-9]\d* .*mode=skinned'){
            throw "Skinned hit history never reused: $log"
        }
        if($case.name -like 'guard*' -and $case.name -notin @('guard-static','guard-disabled') -and $content -notmatch '\[Reflection Boundary Verify\] configured=1 active=1 fallbacks=[1-9]\d* current_frame_only=OK'){
            throw "Boundary fallback was not exercised: $log"
        }
        if($case.name -in @('guard-static','guard-disabled') -and $content -match '\[Reflection Boundary Verify\] configured=1 active=1'){
            throw "Boundary filter must bypass disabled/static history: $log"
        }
        if($case.name -like 'variance*' -and $case.name -ne 'variance-disabled' -and $content -notmatch '\[Reflection Variance Verify\] enabled=1 mature=[1-9]\d*'){
            throw "Variance statistics never matured (check cached history copy commands): $log"
        }
        if($case.name -eq 'variance-cycle' -and $content -notmatch '\[Reflection Variance Verify\] enabled=0 mature=0'){
            throw "Variance cycle did not exercise the disabled state: $log"
        }
        Write-Host "PASS $($case.name): skinned triangle history, temporal lookup/rejection/blend and sync"
    }
    if($Quality){
        foreach($sequence in @('animated','orbit')){
            $cameraArgs=if($sequence -eq 'orbit'){@('--camera-sweep','1.5')}else{@()}
            foreach($mode in $QualityModes){
                if($mode -notin @('baseline','tracked','guarded','variance','variance-legacy','reference')){throw "Unknown quality mode: $mode"}
                $prefix=Join-Path $output "$sequence-$mode"
                $samples=if($mode -eq 'reference'){256}else{1}
                $tracking=if($mode -in @('tracked','guarded','variance','variance-legacy')){'on'}else{'off'}
                $variance=if($mode -like 'variance*'){'on'}else{'off'}
                $varianceMode=if($mode -eq 'variance-legacy'){'legacy'}else{'noise-aware'}
                $guard=if($mode -eq 'guarded'){'on'}else{'off'}
                $temporal=if($mode -eq 'reference'){'off'}else{'on'}
                & $Executable --rough-reflection-scene --animated-scene assets/models/character/character.glb --animation Hello --paused --verify-ray-query --width 641 --height 361 --frames 24 --reflection-samples $samples --reflection-temporal $temporal --reflection-temporal-mode motion --reflection-hit-reprojection $tracking --reflection-boundary-filter $guard --reflection-variance $variance --reflection-variance-mode $varianceMode --reflection-variance-strength $VarianceStrength --reflection-dump $prefix --reflection-dump-frames '8,16,24' @cameraArgs *> "$prefix.log"
                if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Quality run failed: $prefix"}
            }
        }
        python tools/analyze-reflection-skinned-history.py $output
        if($LASTEXITCODE -ne 0){throw 'Skinned reflection quality analysis failed'}
        python tools/analyze-reflection-boundaries.py $output
        if($LASTEXITCODE -ne 0){throw 'Reflection boundary analysis failed'}
        if('variance' -in $QualityModes){
            python tools/analyze-reflection-variance.py $output
            if($LASTEXITCODE -ne 0){throw 'Reflection variance analysis failed'}
        }
    }
} finally {
    Pop-Location
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
}
