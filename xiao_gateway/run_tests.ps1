$ErrorActionPreference='Stop'
$gatewayVsWhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$gatewayVsRoot=& $gatewayVsWhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(-not $gatewayVsRoot){throw 'Visual Studio C++ build tools are required for host tests'}
$gatewayVsSetup=Join-Path $gatewayVsRoot 'VC/Auxiliary/Build/vcvars64.bat'
$gatewayCompilerEnvironment=& cmd.exe /d /c "call `"$gatewayVsSetup`" >nul && set"
if($LASTEXITCODE -ne 0){throw 'Could not initialize test compiler environment'}
foreach($gatewayLine in $gatewayCompilerEnvironment){
    $gatewayEquals=$gatewayLine.IndexOf('=')
    if($gatewayEquals -gt 0 -and -not $gatewayLine.StartsWith('Path=',[StringComparison]::Ordinal)){
        [Environment]::SetEnvironmentVariable($gatewayLine.Substring(0,$gatewayEquals),$gatewayLine.Substring($gatewayEquals+1),'Process')
    }
}
$gatewayCompiler=Join-Path $env:VCToolsInstallDir 'bin/HostX64/x64/cl.exe'
$gatewayTestRoot=Join-Path ([IO.Path]::GetTempPath()) ('offlinemaps-xiao-tests-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $gatewayTestRoot | Out-Null
Push-Location $gatewayTestRoot
try{
    & $gatewayCompiler /nologo /EHsc /std:c++17 /W4 /DOFFLINEMAPS_XIAO_GATEWAY /DSEEED_XIAO_S3 "/I$(Join-Path $PSScriptRoot 'tests/stubs')" "/I$(Join-Path $PSScriptRoot 'overlay/src')" "/Fe$(Join-Path $gatewayTestRoot 'gateway_tests.exe')" (Join-Path $PSScriptRoot 'tests/gateway_host.cpp') (Join-Path $PSScriptRoot 'tests/gps_producer_host.cpp') (Join-Path $PSScriptRoot 'overlay/src/OfflineMapsGateway.cpp')
    if($LASTEXITCODE -ne 0){throw 'XIAO host test compilation failed'}
    & (Join-Path $gatewayTestRoot 'gateway_tests.exe')
    if($LASTEXITCODE -ne 0){throw 'XIAO host tests failed'}
}finally{Pop-Location}
