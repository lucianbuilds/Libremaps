param([string[]]$Only=@(),[string]$RoutingDirectory='')
$ErrorActionPreference = 'Stop'
$mapTestRoot = Split-Path -Parent $PSScriptRoot
$mapHostIncludes = Join-Path $PSScriptRoot 'tests/host_support'
$mapFirmware = Join-Path $mapTestRoot 'arduino/OfflineMapNavigator'
$mapTinyGpsSource=Join-Path $env:USERPROFILE 'Documents/Arduino/libraries/TinyGPSPlus/src'
if(-not (Test-Path -LiteralPath (Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))){throw 'Install TinyGPSPlus through Arduino Library Manager before running GPS parser host tests.'}
$mapVsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (-not (Test-Path -LiteralPath $mapVsWhere)) { throw 'Install the Visual Studio C++ build tools to run these host tests.' }
$mapVsPath = & $mapVsWhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $mapVsPath) { throw 'Visual Studio C++ build tools were not found.' }
$mapVsSetup = Join-Path $mapVsPath 'VC/Auxiliary/Build/vcvars64.bat'
# Import the compiler environment only; file operations below use PowerShell.
$mapCompilerEnvironment = & cmd.exe /d /c "call `"$mapVsSetup`" >nul && set"
if ($LASTEXITCODE -ne 0) { throw 'Could not initialize the host compiler.' }
foreach ($mapEnvironmentLine in $mapCompilerEnvironment) {
  $mapEquals = $mapEnvironmentLine.IndexOf('=')
  if ($mapEquals -gt 0) {
    if ($mapEnvironmentLine.StartsWith('Path=',[StringComparison]::Ordinal)) { continue }
    [Environment]::SetEnvironmentVariable($mapEnvironmentLine.Substring(0,$mapEquals),$mapEnvironmentLine.Substring($mapEquals+1),'Process')
  }
}
$mapCompiler = Join-Path $env:VCToolsInstallDir 'bin/HostX64/x64/cl.exe'
if (-not (Test-Path -LiteralPath $mapCompiler)) { throw 'The configured C++ compiler is unavailable.' }
$mapTemporaryRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$mapTestBuild = [IO.Path]::GetFullPath((Join-Path $mapTemporaryRoot ('offlinemaps-host-' + [guid]::NewGuid().ToString('N'))))
if (-not $mapTestBuild.StartsWith($mapTemporaryRoot,[StringComparison]::OrdinalIgnoreCase)) { throw 'Invalid temporary test path.' }
New-Item -ItemType Directory -Path $mapTestBuild | Out-Null
$mapJobs = @(
  @{Name='app_shell'; Sources=@()},
  @{Name='waypoint_actions'; Sources=@('NavigationData.cpp','RouteIndex.cpp','BackcountryTools.cpp')},
  @{Name='search_spatial'; Sources=@('SearchIndex.cpp','BackcountryTools.cpp')},
  @{Name='drive_tools'; Sources=@('DriveTools.cpp');LibrarySources=@((Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))},
  @{Name='driving_dashboard'; Sources=@()},
  @{Name='camera_alerts'; Sources=@('DriveTools.cpp','OfflineRouter.cpp','BackcountryTools.cpp');LibrarySources=@((Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))},
  @{Name='background_service'; Sources=@()},
  @{Name='map_quality'; Sources=@()},
  @{Name='map_tile_cache'; Sources=@()},
  @{Name='offline_router'; Sources=@('OfflineRouter.cpp','VoicePlayer.cpp','BackcountryTools.cpp')},
  @{Name='routing_region'; Sources=@('OfflineRouter.cpp','BackcountryTools.cpp')},
  @{Name='meshtastic'; Sources=@('MeshtasticClient.cpp','MeshStore.cpp')},
  @{Name='gateway_gps'; Sources=@('MeshtasticClient.cpp','GpsNavigation.cpp','GpsFixFilter.cpp','BackcountryTools.cpp','UbxReceiver.cpp');LibrarySources=@((Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))},
  @{Name='gps_configurator'; Sources=@('GpsConfigurator.cpp','UbxReceiver.cpp')},
  @{Name='ui_behavior'; Sources=@('BackcountryTools.cpp')},
  @{Name='capacitive_touch'; Sources=@('CapacitiveTouch.cpp')},
  @{Name='s3_capacitive_touch'; Sources=@('S3CapacitiveTouch.cpp','CapacitiveTouch.cpp')},
  @{Name='gps_fix_filter'; Sources=@('GpsFixFilter.cpp','BackcountryTools.cpp')},
  @{Name='gps_baud_scanner'; Sources=@('GpsBaudScanner.cpp')},
  @{Name='gps_navigation'; Sources=@('GpsNavigation.cpp','GpsFixFilter.cpp','BackcountryTools.cpp','UbxReceiver.cpp');LibrarySources=@((Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))},
  @{Name='ubx_receiver'; Sources=@('GpsNavigation.cpp','GpsFixFilter.cpp','BackcountryTools.cpp','UbxReceiver.cpp','GpsBaudScanner.cpp');LibrarySources=@((Join-Path $mapTinyGpsSource 'TinyGPS++.cpp'))},
  @{Name='backcountry_tools'; Sources=@('BackcountryTools.cpp')},
  @{Name='navigation_data'; Sources=@('NavigationData.cpp','RouteIndex.cpp','BackcountryTools.cpp')},
  @{Name='map_store'; Sources=@('MapStore.cpp')},
  @{Name='map_render'; Sources=@('ScanlineFill.cpp','MapInteraction.cpp')},
  @{Name='search'; Sources=@('SearchIndex.cpp','BackcountryTools.cpp')}
)
Push-Location $mapTestRoot
try {
  foreach($mapRequestedTest in $Only){
    if($mapRequestedTest -notin $mapJobs.Name){throw ('Unknown host test: '+$mapRequestedTest)}
  }
  foreach ($mapJob in $mapJobs) {
    if($Only.Count -and $mapJob.Name -notin $Only){continue}
    $mapObjectDirectory = Join-Path $mapTestBuild $mapJob.Name
    New-Item -ItemType Directory -Path $mapObjectDirectory | Out-Null
    $mapExecutable = Join-Path $mapObjectDirectory ($mapJob.Name + '.exe')
    $mapSources = @((Join-Path $PSScriptRoot ('tests/' + $mapJob.Name + '_host.cpp')))
    $mapSources += $mapJob.Sources | ForEach-Object { Join-Path $mapFirmware $_ }
    $mapSources += Join-Path $mapFirmware 'BackgroundService.cpp'
    if($mapJob.LibrarySources){$mapSources+=$mapJob.LibrarySources}
    & $mapCompiler /nologo /std:c++17 /EHsc /W3 /O2 /DARDUINO=10819 "/I$mapTinyGpsSource" "/I$mapHostIncludes" "/I$mapFirmware" "/Fo$mapObjectDirectory/" "/Fe$mapExecutable" $mapSources
    if ($LASTEXITCODE -ne 0) { throw ($mapJob.Name + ' host compilation failed.') }
    if($mapJob.Name -eq 'routing_region'){
      if(-not $RoutingDirectory){$RoutingDirectory=Join-Path $mapTestRoot 'sdcard/routing'}
      $mapRegionCases=Join-Path $mapObjectDirectory 'cases.txt'
      & py -3.10 (Join-Path $PSScriptRoot 'verify_routing_region.py') $RoutingDirectory --cases $mapRegionCases
      if($LASTEXITCODE -ne 0){throw 'Real routing reference validation failed.'}
      & $mapExecutable $RoutingDirectory $mapRegionCases
    }elseif($mapJob.Name -eq 'offline_router'){
      & py (Join-Path $PSScriptRoot 'test_osm_to_routing.py') --fixture-output $mapObjectDirectory
      if($LASTEXITCODE -ne 0){throw 'Routing converter fixture generation failed.'}
      & $mapExecutable $mapObjectDirectory
    }elseif($mapJob.Name -eq 'search_spatial' -or $mapJob.Name -eq 'drive_tools'){
      & $mapExecutable (Join-Path $mapTestRoot 'sdcard')
    }else {& $mapExecutable}
    if ($LASTEXITCODE -ne 0) { throw ($mapJob.Name + ' host checks failed.') }
  }
} finally {
  Pop-Location
  # This exact GUID-named directory was created here and contains generated tests only.
  $mapResolvedTestBuild = [IO.Path]::GetFullPath($mapTestBuild)
  if ($mapResolvedTestBuild.StartsWith($mapTemporaryRoot,[StringComparison]::OrdinalIgnoreCase) -and
      (Split-Path -Leaf $mapResolvedTestBuild) -match '^offlinemaps-host-[a-f0-9]{32}$') {
    # Windows scanners can briefly retain a just-exited test executable.
    for($mapCleanupAttempt=0;$mapCleanupAttempt -lt 4;++$mapCleanupAttempt){
      try {Remove-Item -LiteralPath $mapResolvedTestBuild -Recurse -Force;break}
      catch {
        if($mapCleanupAttempt -eq 3){Write-Warning ('Tests finished; temporary build cleanup deferred: '+$mapResolvedTestBuild)}
        else {Start-Sleep -Milliseconds 300}
      }
    }
  }
}
