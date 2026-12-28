param([string]$Exe="$PSScriptRoot/../build/PrismDock.exe",[int]$Seconds=3)
$ErrorActionPreference='Stop'
if(!$PSBoundParameters.ContainsKey('Exe') -and (Test-Path "$PSScriptRoot/PrismDock.exe")){$Exe="$PSScriptRoot/PrismDock.exe"}
if(Get-Process PrismDock -ErrorAction SilentlyContinue){throw "Exit Prism Dock before testing."}
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class PrismSmoke {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c,string title);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,int m,int w,int l);
 [DllImport("user32.dll")] public static extern int SendMessage(IntPtr h,int m,int w,int l);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h,int id);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h,int m,int w,string s);
}
"@
$dir=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("PrismTest-"+[guid]::NewGuid()))
Copy-Item $Exe "$dir/PrismDock.exe"
function Wait-PrismWindow($c,$title){
 for($i=0;$i -lt 60;$i++){
 $handle=[PrismSmoke]::FindWindow($c,$title)
 if($handle -ne [IntPtr]::Zero){return $handle}
 Start-Sleep -Milliseconds 100
 }
 throw "No $c $title"
}
function Save-PrismPage([int]$tab){
 [void][PrismSmoke]::PostMessage([PrismSmoke]::GetDlgItem($dialog,$tab),245,0,0)
 $prompt=Wait-PrismWindow '#32770' '有尚未保存的设置'
 [void][PrismSmoke]::SendMessage([PrismSmoke]::GetDlgItem($prompt,6),245,0,0)
}
function Measure-Prism([string]$label){
 Start-Sleep -Milliseconds 1000
 $p.Refresh()
 $base=$p.TotalProcessorTime.TotalMilliseconds
 $watch=[Diagnostics.Stopwatch]::StartNew()
 Start-Sleep -Seconds $Seconds
 $p.Refresh()
 $cpu=($p.TotalProcessorTime.TotalMilliseconds-$base)/$watch.Elapsed.TotalMilliseconds*100/[Environment]::ProcessorCount
 "$label CPU {0:N3}% WS {1:N2} MiB private {2:N2} MiB" -f $cpu,($p.WorkingSet64/1MB),($p.PrivateMemorySize64/1MB)
}
# Start from a known light theme so switching to dark always changes the draft.
"[Prism]`r`nappearance=0" | Set-Content "$dir/PrismDock.ini" -Encoding Unicode
"Path $dir"
$p=Start-Process "$dir/PrismDock.exe" -ArgumentList '--trace' -PassThru
try {
 $hub=Wait-PrismWindow 'PrismDock.Controller' 'Prism Dock'
 $surface=Wait-PrismWindow 'PrismDock.Surface' 'Prism'
 "Desktop visible $([PrismSmoke]::IsWindowVisible($surface))"
 Measure-Prism "Desktop mode"
 $p2=Start-Process "$dir/PrismDock.exe" -PassThru
 if(!$p2.WaitForExit(4000) -or $p2.ExitCode -ne 0){throw "Single instance failure"}
 $dialog=Wait-PrismWindow '#32770' 'Prism Dock 设置'
 Start-Sleep -Milliseconds 350; $combo=[PrismSmoke]::GetDlgItem($dialog,10)
 if([PrismSmoke]::SendMessage($combo,0x14E,2,0) -ne 2){throw 'Mode not set'}
 Save-PrismPage 82
 [void][PrismSmoke]::SendMessage([PrismSmoke]::GetDlgItem($dialog,15),0x14E,2,0)
 [void][PrismSmoke]::SendMessage([PrismSmoke]::GetDlgItem($dialog,16),245,0,0)
 Save-PrismPage 81
 [void][PrismSmoke]::SendMessage([PrismSmoke]::GetDlgItem($dialog,35),245,0,0)
 [void][PrismSmoke]::SendMessage([PrismSmoke]::GetDlgItem($dialog,20),1029,1,56)
 [void][PrismSmoke]::PostMessage($dialog,273,1,0)
 Start-Sleep -Milliseconds 1400
 $surface=Wait-PrismWindow 'PrismDock.Surface' 'Prism'
 $ini=Get-Content "$dir/PrismDock.ini" -Raw
 if(!$ini.Contains("size=56") -or !$ini.Contains("mode=2") -or !$ini.Contains("appearance=3")){throw "Settings not persisted"}
 "Settings saved. Always visible $([PrismSmoke]::IsWindowVisible($surface))"
 Measure-Prism "Always mode"
 if($p.HasExited){throw "Unexpected exit $($p.ExitCode)"}
}finally{
 if($hub){[void][PrismSmoke]::PostMessage($hub,16,0,0)}
 if(!$p.WaitForExit(3500)){$p.Kill();Write-Warning "Exit timeout"}
 "Process exit $($p.ExitCode)"
 Get-Content "$dir/glass.log" -Tail 14 -ErrorAction SilentlyContinue
}
if($p.ExitCode){throw 'Nonzero exit'}
