param([switch]$Build,[string]$ArchivePath='', [string]$Python='')
$ErrorActionPreference='Stop'
$gatewayProject=[IO.Path]::GetFullPath($PSScriptRoot)
$gatewayWork=[IO.Path]::GetFullPath((Join-Path $gatewayProject '.build'))
if(-not $gatewayWork.StartsWith($gatewayProject+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid isolated build path'}
$gatewayLock=Get-Content -LiteralPath (Join-Path $gatewayProject 'upstream.lock.json') -Raw | ConvertFrom-Json
if($gatewayLock.commit -notmatch '^[0-9a-f]{40}$' -or $gatewayLock.archive_sha256 -notmatch '^[0-9a-f]{64}$'){throw 'Invalid upstream lock'}
New-Item -ItemType Directory -Force -Path $gatewayWork | Out-Null
$gatewayArchive=Join-Path $gatewayWork 'firmware.zip'
if(-not (Test-Path -LiteralPath $gatewayArchive)){
    if($ArchivePath){Copy-Item -LiteralPath $ArchivePath -Destination $gatewayArchive}
    else{
        & curl.exe --silent --show-error --location --fail --connect-timeout 15 --max-time 180 "https://api.github.com/repos/meshtastic/firmware/zipball/$($gatewayLock.commit)" --output $gatewayArchive
        if($LASTEXITCODE -ne 0){throw 'Upstream source download failed; any partial archive is preserved for inspection'}
    }
}
if((Get-FileHash -LiteralPath $gatewayArchive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $gatewayLock.archive_sha256){throw 'Archive checksum mismatch; preserve it and inspect before replacing it'}
$gatewaySourceContainer=Join-Path $gatewayWork 'source'
if(-not (Test-Path -LiteralPath $gatewaySourceContainer)){
    Expand-Archive -LiteralPath $gatewayArchive -DestinationPath $gatewaySourceContainer
}
$gatewayCandidates=@(Get-ChildItem -LiteralPath $gatewaySourceContainer -Directory | Where-Object Name -eq ('meshtastic-firmware-'+$gatewayLock.commit.Substring(0,7)))
if($gatewayCandidates.Count -ne 1){throw 'Expected exactly one pinned Meshtastic source directory'}
$gatewaySource=[IO.Path]::GetFullPath($gatewayCandidates[0].FullName)
if(-not $gatewaySource.StartsWith($gatewayWork+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Source escaped isolated build folder'}
$gatewayPatch=Join-Path $gatewayProject 'patches/gateway.patch'
function Test-GatewayPatch([string]$File,[switch]$Reverse){
    $gatewaySavedErrorPolicy=$ErrorActionPreference
    try{
        # PowerShell 5 turns expected native stderr into NativeCommandError
        # with Stop, before LASTEXITCODE can distinguish already-applied files.
        $ErrorActionPreference='Continue'
        $gatewayCheckArgs=@('--check',"--include=$File")
        if($Reverse){$gatewayCheckArgs+='--reverse'}
        $null=& git apply @gatewayCheckArgs $gatewayPatch 2>&1
        return $LASTEXITCODE -eq 0
    }finally{$ErrorActionPreference=$gatewaySavedErrorPolicy}
}
Push-Location $gatewaySource
$gatewayOldCeiling=$env:GIT_CEILING_DIRECTORIES
try{
    # The extracted tree is inside our normal repository. Without this ceiling,
    # git apply can silently skip every source patch as outside its cwd prefix.
    $env:GIT_CEILING_DIRECTORIES=$gatewaySourceContainer
    foreach($gatewayPatchFile in @('src/gps/GPS.cpp','src/modules/SerialModule.cpp','src/modules/SerialModule.h','variants/esp32s3/seeed_xiao_s3/variant.h','bin/readprops.py')){
        if(Test-GatewayPatch -File $gatewayPatchFile){& git apply "--include=$gatewayPatchFile" $gatewayPatch;if($LASTEXITCODE -ne 0){throw 'Patch application failed'}}
        else{
            if(-not (Test-GatewayPatch -File $gatewayPatchFile -Reverse)){throw "Source differs from pinned base and patched state: $gatewayPatchFile; preserve changes and investigate"}
        }
        if(-not (Select-String -LiteralPath $gatewayPatchFile -Pattern 'OFFLINEMAPS_XIAO_GATEWAY' -Quiet)){throw "Source patch was skipped: $gatewayPatchFile"}
    }
    Copy-Item -Path (Join-Path $gatewayProject 'overlay/src/*') -Destination (Join-Path $gatewaySource 'src')
    Copy-Item -LiteralPath (Join-Path $gatewayProject 'overlay/extra_scripts/offlinemaps_windows_paths.py') -Destination (Join-Path $gatewaySource 'extra_scripts/offlinemaps_windows_paths.py')
    Copy-Item -LiteralPath (Join-Path $gatewayProject 'overlay/variants/esp32s3/offlinemaps-gateway.ini') -Destination (Join-Path $gatewaySource 'variants/esp32s3/offlinemaps-gateway.ini')
}finally{$env:GIT_CEILING_DIRECTORIES=$gatewayOldCeiling;Pop-Location}
Write-Output "Prepared separate XIAO source: $gatewaySource"
Write-Output 'This script never uploads and does not modify arduino/OfflineMapNavigator.'
if($Build){
    $gatewayOldCore=$env:PLATFORMIO_CORE_DIR
    $gatewayOldBuild=$env:PLATFORMIO_BUILD_DIR
    $gatewayOldLibdeps=$env:PLATFORMIO_LIBDEPS_DIR
    $gatewayOldBuildCeiling=$env:GIT_CEILING_DIRECTORIES
    $gatewayOldCommit=$env:OFFLINEMAPS_XIAO_GATEWAY_COMMIT
    try{
        # Some upstream archives exceed Windows' legacy path limit with a
        # deeply nested package cache. Keep this project's core short and
        # isolated from the user's normal PlatformIO installation.
        $gatewayHasher=[Security.Cryptography.SHA256]::Create()
        try{$gatewayCoreId=([BitConverter]::ToString($gatewayHasher.ComputeHash([Text.Encoding]::UTF8.GetBytes($gatewayProject.ToLowerInvariant())))).Replace('-','').Substring(0,8).ToLowerInvariant()}
        finally{$gatewayHasher.Dispose()}
        $env:PLATFORMIO_CORE_DIR=Join-Path ([IO.Path]::GetTempPath()) ('omx-pio-'+$gatewayCoreId)
        $env:PLATFORMIO_BUILD_DIR=Join-Path $env:PLATFORMIO_CORE_DIR 'b'
        $env:PLATFORMIO_LIBDEPS_DIR=Join-Path $env:PLATFORMIO_CORE_DIR 'ld-gps'
        $env:GIT_CEILING_DIRECTORIES=$gatewaySourceContainer
        $env:OFFLINEMAPS_XIAO_GATEWAY_COMMIT=$gatewayLock.commit
        Write-Output "Isolated XIAO package cache: $env:PLATFORMIO_CORE_DIR"
        $gatewayPython=Join-Path $env:PLATFORMIO_CORE_DIR 'py/Scripts/python.exe'
        if(-not (Test-Path -LiteralPath $gatewayPython)){
            if($Python){& $Python -m venv (Join-Path $env:PLATFORMIO_CORE_DIR 'py')}
            else{& py.exe -3.10 -m venv (Join-Path $env:PLATFORMIO_CORE_DIR 'py')}
            if($LASTEXITCODE -ne 0){throw 'Provide a stable Python 3.10+ path with -Python; could not create isolated build environment'}
        }
        & $gatewayPython -m pip install --disable-pip-version-check 'platformio==6.1.19' 'protobuf==5.29.5' 'grpcio-tools==1.70.0' 'intelhex==2.3.0'
        if($LASTEXITCODE -ne 0){throw 'Isolated XIAO build dependencies failed to install'}
        & $gatewayPython -m platformio run --project-dir $gatewaySource --environment $gatewayLock.target
        if($LASTEXITCODE -ne 0){throw 'XIAO build failed; do not flash an incomplete output'}
    }finally{
        $env:PLATFORMIO_CORE_DIR=$gatewayOldCore
        $env:PLATFORMIO_BUILD_DIR=$gatewayOldBuild
        $env:PLATFORMIO_LIBDEPS_DIR=$gatewayOldLibdeps
        $env:GIT_CEILING_DIRECTORIES=$gatewayOldBuildCeiling
        $env:OFFLINEMAPS_XIAO_GATEWAY_COMMIT=$gatewayOldCommit
    }
}
