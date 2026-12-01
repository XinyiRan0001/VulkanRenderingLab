param([string]$Variant)
$ErrorActionPreference='Stop'
$env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
$env:VK_LAYER_VALIDATE_SYNC='1'
$cases=@(
 @{Name='fixed';Args=@()},
 @{Name='varying';Args=@('--ao-sampling','varying')},
 @{Name='half';Args=@('--ao-resolution','half','--width','641','--height','361','--ao-sampling','varying')},
 @{Name='samples1';Args=@('--ao-samples','1','--width','643','--height','363')},
 @{Name='samples64';Args=@('--ao-samples','64','--width','643','--height','363')},
 @{Name='temporal';Args=@('--ao-temporal','on','--ao-sampling','varying')}
)
foreach($entry in $cases){
 $options=$entry.Args;$name=$entry.Name
 & .\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene assets/models/character/character.glb --animation Hello --paused --no-animation-panel --ssao --ao-temporal off --ao-sampling fixed @options --frames 6 --capture-every-frame --capture "build/ssao-early-validation/$Variant-$name.png" *> "build/ssao-early-validation/$Variant-$name.log"
 if($LASTEXITCODE -ne 0){throw "$Variant $name failed"}
 if(Select-String -Path "build/ssao-early-validation/$Variant-$name.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "validation $Variant $name failed"}
}
'Validation captures complete'
