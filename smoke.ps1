# Focused native UI checks for our own executable. Never touches other windows.
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class VoiceUi {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c,string t);
 [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h,out int p);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int cmd);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out System.Drawing.Rectangle r);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, int flags);
 [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h,int msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll",EntryPoint="SendMessageW")] public static extern IntPtr ReadText(IntPtr h,int msg,IntPtr w,[MarshalAs(UnmanagedType.LPWStr)] StringBuilder l);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@ -ReferencedAssemblies System.Drawing
[void][VoiceUi]::SetProcessDPIAware()
if (Get-Process -Name SkydiveVoice -ErrorAction SilentlyContinue) { throw "Exit SkydiveVoice before the UI test" }
function Read-ControlText([int]$id) {
    $s=[Text.StringBuilder]::new(500)
    [void][VoiceUi]::ReadText([VoiceUi]::GetDlgItem($h,$id),13,500,$s)
    $s.ToString()
}
function Invoke-Button([int]$id) {
    [void][VoiceUi]::SendMessageW($h,273,$id,[VoiceUi]::GetDlgItem($h,$id))
}
$p=Start-Process -FilePath "$PWD\out\SkydiveVoice.exe" -WindowStyle Hidden -PassThru
try {
    for($i=0;$i -lt 50;$i++){
        Start-Sleep -Milliseconds 100
        $p.Refresh()
        if($p.HasExited){throw "Startup exit $($p.ExitCode)"}
        $h=[VoiceUi]::FindWindow("#32770","SkydiveVoice")
        $owner=0
        [void][VoiceUi]::GetWindowThreadProcessId($h,[ref]$owner)
        if($owner -eq $p.Id){ [void][VoiceUi]::ShowWindow($h,4); break }else{$h=[IntPtr]::Zero}
        if($h -and $p.MainWindowTitle -eq 'SkydiveVoice'){break}
    }
    if(!$h -or $owner -ne $p.Id){throw 'No main window'}
    Start-Sleep -Milliseconds 450
    $r=[Drawing.Rectangle]::Empty
    [void][VoiceUi]::GetWindowRect($h,[ref]$r)
    $b=[Drawing.Bitmap]::new(($r.Width-$r.X),($r.Height-$r.Y))
    $g=[Drawing.Graphics]::FromImage($b)
    $dc=$g.GetHdc()
    [void][VoiceUi]::PrintWindow($h,$dc,2)
    $g.ReleaseHdc($dc)
    $b.Save("$PWD\out\ui.png",[Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose();$b.Dispose()
    $combo=[VoiceUi]::GetDlgItem($h,104)
    $count=[VoiceUi]::SendMessageW($combo,326,0,0).ToInt32()
    if($count -lt 1){throw 'No voices'}
    Write-Output "Voices $count, status $(Read-ControlText 103)"
    Invoke-Button 115
    if((Read-ControlText 115) -ne '恢复监听'){throw 'Pause failed'}
    Invoke-Button 115
    if((Read-ControlText 115) -ne '暂停监听'){throw 'Resume failed'}
    [void][VoiceUi]::SendMessageW($combo,334,($count-1),0)
    [void][VoiceUi]::SendMessageW([VoiceUi]::GetDlgItem($h,107),1029,1,0)
    Invoke-Button 105
    Start-Sleep -Milliseconds 650
    Write-Output "Muted preview $(Read-ControlText 103)"
    if((Read-ControlText 103) -ne '正在试听'){throw "Preview failed $(Read-ControlText 116)"}
    Invoke-Button 114
    Invoke-Button 2
    if([VoiceUi]::IsWindowVisible($h)){throw 'Tray hide failed'}
    $other=Start-Process -FilePath "$PWD\out\SkydiveVoice.exe" -WindowStyle Hidden -PassThru
    if(!$other.WaitForExit(4500)){throw "Duplicate instance"}
    Start-Sleep -Milliseconds 400
    if(![VoiceUi]::IsWindowVisible($h)){throw "Tray restore failed"}
    Write-Output 'PASS pause, resume, muted preview, stop, hide, single-instance restore'
}finally{
    if($h -and !$p.HasExited){Invoke-Button 118}
    if(!$p.WaitForExit(5000)){throw 'Shutdown timed out'}
}



