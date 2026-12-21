param([string]$Sdk)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$Sdk = $Sdk.TrimEnd('\')
$root = ".work\projection-$Sdk"
if (Test-Path "$root\winrt\Windows.Media.SpeechSynthesis.h") { exit 0 }
New-Item -ItemType Directory -Force .work | Out-Null
$zip = '.work\cppwinrt.zip'
if (!(Test-Path $zip)) {
    Invoke-WebRequest -UseBasicParsing 'https://api.nuget.org/v3-flatcontainer/microsoft.windows.cppwinrt/2.0.250303.1/microsoft.windows.cppwinrt.2.0.250303.1.nupkg' -OutFile $zip
}
if ((Get-FileHash $zip).Hash -ne '955E3051B35DB1C00177ED14AB6B7B995C3B32A53FDB6C184EA53B1DBA66E439') { throw 'Unexpected C++/WinRT package checksum' }
Expand-Archive $zip .work\cppwinrt -Force
& .work\cppwinrt\bin\cppwinrt.exe -input $Sdk -output $root
exit $LASTEXITCODE
