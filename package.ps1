$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$dir='dist'
New-Item -ItemType Directory -Force $dir | Out-Null
$version=(Get-Item out\SkydiveVoice.exe).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Version missing' }
$base="$dir\SkydiveVoice-$version-x64"
Copy-Item out\SkydiveVoice.exe,README.md,LICENSE -Destination $dir
Compress-Archive -LiteralPath "$dir\SkydiveVoice.exe","$dir\README.md","$dir\LICENSE" -DestinationPath "$base.zip" -Force
$mapping=@"
[Files]
"AppxManifest.xml" "AppxManifest.xml"
"out\SkydiveVoice.exe" "SkydiveVoice.exe"
"assets\logo44.png" "assets\logo44.png"
"assets\logo50.png" "assets\logo50.png"
"assets\logo150.png" "assets\logo150.png"
"LICENSE" "LICENSE"
"README.md" "README.md"
"@
Set-Content -LiteralPath out\files.map -Value $mapping -Encoding ascii
$make=Get-Command makeappx.exe -ErrorAction SilentlyContinue
if(!$make){
    $make=Get-ChildItem -Path "$([Environment]::GetFolderPath('ProgramFilesX86'))\Windows Kits\10\bin\10.*\x64\makeappx.exe" | Sort-Object FullName -Descending | Select-Object -First 1
    $exe=$make.FullName
}else{$exe=$make.Source}
& $exe pack /o /f out\files.map /p "$base-unsigned.msix"
if($LASTEXITCODE){throw 'MSIX creation failed'}
Get-FileHash "$dir\SkydiveVoice.exe","$base.zip","$base-unsigned.msix" | ForEach-Object { $_.Hash+'  '+(Split-Path $_.Path -Leaf) } | Set-Content -Encoding ascii "$dir\SHA256SUMS.txt"
