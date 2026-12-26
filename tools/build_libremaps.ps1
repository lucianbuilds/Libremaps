# Builds the Libremaps firmware. Run it again with the same -BuildPath to recompile only what changed.
#   -BuildPath      where compiled files are kept (default: build\ in the repo)
#   -Clean          recompile everything
#   -NoHeaderCache  plain arduino-cli build, without the merged header folder
param(
  [string]$ArduinoCli='arduino-cli',
  [string]$BuildPath,
  [string]$SketchPath,
  [switch]$Clean,
  [switch]$NoHeaderCache
)
$ErrorActionPreference='Stop'
$flockRoot=Split-Path -Parent $PSScriptRoot
if(-not $BuildPath){$BuildPath=Join-Path $flockRoot 'build'}
if(-not $SketchPath){$SketchPath=Join-Path $flockRoot 'arduino/OfflineMapNavigator'}
$fqbn='esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc,FlashMode=qio'
$options=@()

# See make_header_cache.py. If it cannot be made, the build still works, only slower.
if(-not $NoHeaderCache){
  $data=(& $ArduinoCli config get directories.data | Select-Object -First 1)
  if(-not $data){$data=Join-Path $env:LOCALAPPDATA 'Arduino15'}
  $sdk=@(Get-ChildItem "$data\packages\esp32\tools\esp32s3-libs" -Directory -ErrorAction SilentlyContinue)
  $gcc=@(Get-ChildItem "$data\packages\esp32\tools\esp-x32" -Directory -ErrorAction SilentlyContinue)
  # With two versions installed we cannot tell which one arduino-cli will use, so skip the cache.
  if($sdk.Count -eq 1 -and $gcc.Count -eq 1){
    $version="$($sdk[0].Name)-$($gcc[0].Name)"; $sdk=$sdk[0].FullName
    $gxx="$($gcc[0].FullName)\bin\xtensa-esp32s3-elf-g++.exe"
    $cache=Join-Path $flockRoot ".build-cache\headers-$version"
    if(-not (Test-Path "$cache\flags_cpp.txt")){
      try{ & python (Join-Path $PSScriptRoot 'make_header_cache.py') $sdk $gxx $cache }catch{ Write-Warning $_ }
    }
    if((Test-Path "$cache\flags_cpp.txt") -and $cache -notmatch '\s'){
      $slash=$cache -replace '\\','/'
      $options+='--build-property',"compiler.cpp.extra_flags=@$slash/flags_cpp.txt"
      $options+='--build-property',"compiler.c.extra_flags=@$slash/flags_c.txt"
    }
  }
  if(-not $options){Write-Warning 'No header cache; this build will be slower.'}
}
if($Clean){$options+='--clean'}

$timer=[Diagnostics.Stopwatch]::StartNew()
& $ArduinoCli compile --fqbn $fqbn --build-path $BuildPath @options $SketchPath
if($LASTEXITCODE -ne 0){throw 'Libremaps compilation failed'}
'Compiled in {0:n0} s' -f $timer.Elapsed.TotalSeconds
