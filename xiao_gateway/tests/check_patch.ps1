param([string]$ArchivePath=(Join-Path $PSScriptRoot '../.build/firmware.zip'))
$ErrorActionPreference='Stop'
$gatewayProject=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$gatewayLock=Get-Content -LiteralPath (Join-Path $gatewayProject upstream.lock.json) -Raw | ConvertFrom-Json
if((Get-FileHash -LiteralPath $ArchivePath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $gatewayLock.archive_sha256){throw 'Wrong upstream archive'}
$gatewayTestRoot=Join-Path ([IO.Path]::GetTempPath()) ('omx-patch-'+[guid]::NewGuid().ToString('N').Substring(0,8))
New-Item -ItemType Directory -Path $gatewayTestRoot | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$gatewayZip=[IO.Compression.ZipFile]::OpenRead([IO.Path]::GetFullPath($ArchivePath))
$gatewayFiles=@('src/gps/GPS.cpp','src/modules/SerialModule.cpp','src/modules/SerialModule.h','variants/esp32s3/seeed_xiao_s3/variant.h','bin/readprops.py')
try{
    foreach($gatewayFile in $gatewayFiles){
        $gatewayEntry=$gatewayZip.Entries | Where-Object FullName -eq ('meshtastic-firmware-'+$gatewayLock.commit.Substring(0,7)+'/'+$gatewayFile)
        if(-not $gatewayEntry){throw "Missing upstream file: $gatewayFile"}
        $gatewayDestination=Join-Path $gatewayTestRoot $gatewayFile
        New-Item -ItemType Directory -Force -Path ([IO.Path]::GetDirectoryName($gatewayDestination)) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($gatewayEntry,$gatewayDestination)
    }
}finally{$gatewayZip.Dispose()}
$gatewayOldCeiling=$env:GIT_CEILING_DIRECTORIES
Push-Location $gatewayTestRoot
try{
    $env:GIT_CEILING_DIRECTORIES=[IO.Path]::GetDirectoryName($gatewayTestRoot)
    $gatewayPatch=Join-Path $gatewayProject 'patches/gateway.patch'
    & git apply --check $gatewayPatch
    if($LASTEXITCODE -ne 0){throw 'Patch does not match pristine pinned source'}
    & git apply $gatewayPatch
    if($LASTEXITCODE -ne 0){throw 'Patch application failed'}
    & git apply --reverse --check $gatewayPatch
    if($LASTEXITCODE -ne 0){throw 'Applied patch is not reversible'}
    foreach($gatewayFile in $gatewayFiles){
        if(-not (Select-String -LiteralPath (Join-Path $gatewayTestRoot $gatewayFile) -Pattern 'OFFLINEMAPS_XIAO_GATEWAY' -Quiet)){throw "Skipped patch: $gatewayFile"}
    }
    if(-not (Select-String -LiteralPath (Join-Path $gatewayTestRoot 'bin/readprops.py') -Pattern '17-character limit' -Quiet)){throw 'Missing API version-length guard'}
    Write-Output 'Pristine upstream checksum + all 5 source patches + reverse check: PASS'
}finally{$env:GIT_CEILING_DIRECTORIES=$gatewayOldCeiling;Pop-Location}
