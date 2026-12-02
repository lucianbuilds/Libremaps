param([string]$OutputDirectory=(Join-Path $PSScriptRoot '../sdcard/audio'))
$ErrorActionPreference='Stop'
# Run with Windows PowerShell 5.1 (powershell.exe), using the installed offline
# Windows voice. No speech service, API key, or location upload is involved.
Add-Type -AssemblyName System.Speech
$mapVoiceFolder=[IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $mapVoiceFolder | Out-Null
$mapPrompts=[ordered]@{
  'geofence'='You are near a saved reminder.'
  'speed_limit'='You are above the stored speed limit. Check road signs.'
  'alpr_camera'='ALPR camera nearby.'
  'speed_camera'='Speed camera nearby.'
  'turn_left'='Turn left.'
  'turn_right'='Turn right.'
  'prepare_left'='In a short distance, turn left.'
  'prepare_right'='In a short distance, turn right.'
  'u_turn'='Make a U turn, when safe and permitted.'
  'roundabout'='Enter the roundabout. Follow the highlighted route.'
  'exit_roundabout'='Exit the roundabout.'
  'maneuver_ahead'='A maneuver is ahead. Check the highlighted route.'
  'continue'='Continue along the highlighted route.'
  'off_route'='You are off route. Stop safely to recalculate.'
  'route_ends'='The mapped route ends here. Check your destination.'
}
$mapSynth=New-Object System.Speech.Synthesis.SpeechSynthesizer
try {
  if(-not @($mapSynth.GetInstalledVoices() | Where-Object Enabled).Count){throw 'No enabled Windows speech voice is available. Install an English text-to-speech voice in Windows Speech settings, then run this script again.'}
  $mapFormat=New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000,[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,[System.Speech.AudioFormat.AudioChannel]::Mono)
  $mapSynth.Rate=0
  foreach($mapPrompt in $mapPrompts.GetEnumerator()){
    $mapVoicePath=Join-Path $mapVoiceFolder ($mapPrompt.Key+'.wav')
    if(Test-Path -LiteralPath $mapVoicePath){Write-Host ('Preserving existing clip: '+$mapVoicePath);continue}
    $mapVoiceStaging=$mapVoicePath+'.tmp.wav'
    $mapSynth.SetOutputToWaveFile($mapVoiceStaging,$mapFormat)
    $mapSynth.Speak($mapPrompt.Value)
    $mapSynth.SetOutputToNull()
    Move-Item -LiteralPath $mapVoiceStaging -Destination $mapVoicePath
    Write-Host ('Created '+$mapVoicePath)
  }
} finally {$mapSynth.Dispose()}
