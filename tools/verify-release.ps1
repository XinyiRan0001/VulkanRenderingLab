param([Parameter(Mandatory=$true)][string]$Directory)
$ErrorActionPreference='Stop'
$package=(Resolve-Path -LiteralPath $Directory).Path
$manifest=Get-Content -LiteralPath (Join-Path $package 'manifest.json') -Raw | ConvertFrom-Json
$output=Join-Path $PSScriptRoot ('../build/release-package-acceptance/'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$output=(Resolve-Path -LiteralPath $output).Path
$reportPath=Join-Path $output 'report.json'
$report=@{status='running';package=$package;checks=@()}
$report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $reportPath -Encoding utf8
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath $package
try {
    foreach($file in $manifest.files){
        $path=Join-Path $package $file.path
        if((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $file.sha256){throw "Package checksum mismatch: $($file.path)"}
    }
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($case in @(
        @{name='workbench';options=@('--workbench')},
        @{name='rough';options=@('--no-workbench','--rough-reflection-scene')},
        @{name='character';options=@('--workbench-character')},
        @{name='stairs';options=@('--workbench-stairs')},
        @{name='lab';options=@('--workbench-lab')},
        @{name='raster';options=@('--no-workbench')})){
        $log=Join-Path $output ($case.name+'.log')
        $image=Join-Path $output ($case.name+'.png')
        $arguments=$case.options+@('--frames','8','--capture-frame','7','--capture',$image)
        if($case.name -in @('workbench','raster')){
            $launcher=Join-Path $package $(if($case.name -eq 'raster'){'Launch Raster.cmd'}else{'Launch Workbench.cmd'})
            Push-Location -LiteralPath $output
            try {
                & $env:ComSpec /d /c "call `"$launcher`" --frames 8 --capture-frame 7 --capture `"$image`"" *> $log
            } finally {Pop-Location}
        } else {
            & './build/Release/VulkanRenderingLab.exe' @arguments *> $log
        }
        if($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $image) -or (Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){
            throw "Packaged scene failed: $($case.name). See $log"
        }
        $report.checks+=@{name=$case.name;status='passed'}
        Write-Output "Passed packaged $($case.name)"
    }
    $report.status='passed'
} catch {$report.status='failed';$report.error=$_.Exception.Message;throw}
finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync
    $report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $reportPath -Encoding utf8
    Pop-Location
}
