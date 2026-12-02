param([string]$ArduinoCli='arduino-cli')
$ErrorActionPreference='Stop'
$flockRoot=Split-Path -Parent $PSScriptRoot
& $ArduinoCli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc,FlashMode=qio' --build-path (Join-Path $flockRoot 'build') (Join-Path $flockRoot 'arduino/OfflineMapNavigator')
if($LASTEXITCODE -ne 0){throw 'FlockMapper compilation failed'}
