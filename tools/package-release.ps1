param([string]$Name=('VulkanRenderingLab-win64-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $root
try {
    if($Name -notmatch '^[A-Za-z0-9_-]+$'){throw 'Name must be a simple archive name'}
    $destination=Join-Path $root "build/releases/$Name"
    if(Test-Path -LiteralPath $destination){throw 'Release destination already exists'}
    foreach($required in @('build/Release/VulkanRenderingLab.exe','build/Release/glfw3.dll','build/shaders/triangle.vert.spv','assets/models/character/final.glb')){
        if(!(Test-Path -LiteralPath $required)){throw "Missing runtime input: $required. Build Release first."}
    }
    New-Item -ItemType Directory -Force -Path "$destination/build/Release","$destination/build/shaders","$destination/assets/models","$destination/licenses" | Out-Null
    Copy-Item -LiteralPath 'build/Release/VulkanRenderingLab.exe' -Destination "$destination/build/Release"
    Get-ChildItem -LiteralPath 'build/Release' -Filter '*.dll' -File | Copy-Item -Destination "$destination/build/Release"
    Get-ChildItem -LiteralPath 'build/shaders' -Filter '*.spv' -File | Copy-Item -Destination "$destination/build/shaders"
    foreach($model in @('character','floor','mary','materiallab','testObj')){
        Copy-Item -LiteralPath "assets/models/$model" -Destination "$destination/assets/models" -Recurse
    }
    Copy-Item -LiteralPath 'assets/textures' -Destination "$destination/assets" -Recurse
    Copy-Item -LiteralPath 'Launch Workbench.cmd','Launch Raster.cmd' -Destination $destination
    Copy-Item -LiteralPath 'docs/release.md' -Destination "$destination/README.md"
    foreach($dependency in @('cgltf','imgui','renderdoc')){
        Get-ChildItem -LiteralPath "third_party/$dependency" -File | Where-Object Name -Match 'LICENSE|COPYING' | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination "$destination/licenses/$dependency-$($_.Name)"
        }
    }
    $cache=Get-Content -LiteralPath 'build/CMakeCache.txt'
    $installed=($cache | Select-String '^VCPKG_INSTALLED_DIR:PATH=(.+)$' | Select-Object -First 1)
    $triplet=($cache | Select-String '^VCPKG_TARGET_TRIPLET:STRING=(.+)$' | Select-Object -First 1)
    if(!$installed -or !$triplet){throw 'Cannot locate dependency notices in CMake cache'}
    $share=Join-Path $installed.Matches[0].Groups[1].Value ($triplet.Matches[0].Groups[1].Value+'/share')
    foreach($dependency in @('glfw3','glm','tinyobjloader','stb')){
        $notice=Join-Path $share "$dependency/copyright"
        if(!(Test-Path -LiteralPath $notice)){throw "Missing dependency notice: $notice"}
        Copy-Item -LiteralPath $notice -Destination "$destination/licenses/$dependency-copyright.txt"
    }
    $manifest=@{commit=(git rev-parse HEAD);dirty=[bool](git status --porcelain);createdUtc=(Get-Date).ToUniversalTime().ToString('o');files=@()}
    $manifest.files=@(Get-ChildItem -LiteralPath $destination -Recurse -File | Sort-Object FullName | ForEach-Object {
        @{path=$_.FullName.Substring($destination.Length+1).Replace('\','/');bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
    })
    $manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$destination/manifest.json" -Encoding utf8
    Compress-Archive -LiteralPath $destination -DestinationPath "$destination.zip"
    Get-FileHash -LiteralPath "$destination.zip" -Algorithm SHA256 | Format-List
    Write-Output "Package: $destination.zip"
} finally {Pop-Location}
