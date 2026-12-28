param([string]$Exe="$PSScriptRoot/../build-release/PrismDock.exe",[int]$Seconds=60,[switch]$Grid)
$ErrorActionPreference='Stop'
if(!$PSBoundParameters.ContainsKey('Exe') -and (Test-Path "$PSScriptRoot/PrismDock.exe")){$Exe="$PSScriptRoot/PrismDock.exe"}
if(Get-Process PrismDock -ErrorAction SilentlyContinue){throw "Exit Prism Dock before testing."}
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class IdleDock {
 [DllImport("user32.dll")]public static extern IntPtr FindWindow(string c,string t);
 [DllImport("user32.dll")]public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")]public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")]public static extern bool PostMessage(IntPtr h,int m,int w,int l);
 [DllImport("user32.dll")]public static extern void keybd_event(byte k,byte s,int f,UIntPtr p);
 [DllImport("user32.dll")]public static extern int GetClassName(IntPtr h,StringBuilder s,int n);
 public static string Foreground(){var s=new StringBuilder(128);GetClassName(GetForegroundWindow(),s,128);return s.ToString();}
 public static void Desktop(){keybd_event(91,0,0,UIntPtr.Zero);keybd_event(68,0,0,UIntPtr.Zero);keybd_event(68,0,2,UIntPtr.Zero);keybd_event(91,0,2,UIntPtr.Zero);}
}
"@
$dir=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("PrismIdle-"+[guid]::NewGuid()))
Copy-Item $Exe "$dir/PrismDock.exe"
$changed=$false
# A disposable test copy must never trigger first-run startup registration.
"[Prism]`nmode=$(if($Grid){2}else{0})"|Set-Content "$dir/PrismDock.ini" -Encoding unicode
if($Grid){
 $gridJob=Start-ThreadJob -ScriptBlock {
 Add-Type -AssemblyName System.Windows.Forms,System.Drawing
 Add-Type 'using System;using System.Runtime.InteropServices;public class ScaleGrid{[DllImport("user32.dll")]public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr ctx);}'
 [void][ScaleGrid]::SetThreadDpiAwarenessContext(-4)
 $f=New-Object Windows.Forms.Form
 $f.FormBorderStyle="None";$f.StartPosition="Manual";$f.Text="Prism static verification"
 $a=[Windows.Forms.Screen]::PrimaryScreen.WorkingArea
 $f.SetBounds(($a.Width/2-700),($a.Bottom-350),1400,350)
 $f.BackColor=[Drawing.Color]::White
 $f.add_Paint({param($sender,$e)
 for($i=0;$i -lt 1400;$i+=40){$e.Graphics.FillRectangle([Drawing.Brushes]::RoyalBlue,$i,0,20,350)}
 for($i=0;$i -lt 350;$i+=28){$e.Graphics.FillRectangle([Drawing.Brushes]::OrangeRed,0,$i,1400,5)}
 })
 $f.Show();$f.TopMost=$true;$f.Activate()
 while(!$f.IsDisposed){[Windows.Forms.Application]::DoEvents();Start-Sleep -Milliseconds 20}
 }
 Start-Sleep -Seconds 2
}
$p=Start-Process "$dir/PrismDock.exe" -ArgumentList '--trace' -PassThru
try{
 Start-Sleep -Seconds 2
 $hub=[IdleDock]::FindWindow("PrismDock.Controller","Prism Dock")
 if(!$hub){throw "No test instance"}
 if(!$Grid -and [IdleDock]::Foreground() -notin 'Progman','WorkerW'){
 [IdleDock]::Desktop();$changed=$true
 }
 Start-Sleep -Seconds 4
 $surface=[IdleDock]::FindWindow("PrismDock.Surface","Prism")
 $log="$dir/glass.log"
 if(![IdleDock]::IsWindowVisible($surface) -or !(Select-String -Path $log -Pattern "texture" -Quiet)){throw "Desktop texture not available"}
 $start=(Get-Content $log).Count
 $p.Refresh();$initialCpu=$p.TotalProcessorTime.TotalMilliseconds
 $clock=[Diagnostics.Stopwatch]::StartNew()
 $gpu=@();$private=@();$ws=@();$active=$true
 Get-Counter -Counter '\GPU Engine(*)\Utilization Percentage' -SampleInterval 1 -MaxSamples $Seconds -ErrorAction SilentlyContinue | ForEach-Object {
 $p.Refresh()
 $vals=@($_.CounterSamples|Where-Object {$_.InstanceName -like "pid_$($p.Id)_*" -and $_.Status -in 0,1})
 if($vals.Count){$gpu+=($vals|Measure-Object CookedValue -Maximum).Maximum}
 $private+=$p.PrivateMemorySize64/1MB;$ws+=$p.WorkingSet64/1MB
 if(![IdleDock]::IsWindowVisible($surface) -or (!$Grid -and [IdleDock]::Foreground() -notin 'Progman','WorkerW')){$active=$false}
 }
 $p.Refresh()
 $cpu=($p.TotalProcessorTime.TotalMilliseconds-$initialCpu)/$clock.Elapsed.TotalMilliseconds*100/[Environment]::ProcessorCount
 $tail=@(Get-Content $log|Select-Object -Skip $start)
 [PSCustomObject]@{Path=$dir.FullName;Grid=[bool]$Grid;VisibleThroughout=$active;Seconds=$clock.Elapsed.TotalSeconds;CPUPercent=$cpu;MeanWSMiB=($ws|Measure-Object -Average).Average;MeanPrivateMiB=($private|Measure-Object -Average).Average;GPUCount=$gpu.Count;BusiestEngineMeanPercent=($gpu|Measure-Object -Average).Average;BusiestEngineMaxPercent=($gpu|Measure-Object -Maximum).Maximum;TextureEvents=@($tail|Where-Object {$_ -match 'texture'}).Count;StateChanges=@($tail|Where-Object {$_ -match 'hide|show|lost|failed'}).Count} | ConvertTo-Json
}finally{
 if($hub){[void][IdleDock]::PostMessage($hub,16,0,0)}
 if(!$p.WaitForExit(4000)){$p.Kill()}
 if($Grid){$window=[IdleDock]::FindWindow([IdleDock]::Foreground(),'Prism static verification');if($window){[void][IdleDock]::PostMessage($window,16,0,0)};Stop-Job $gridJob;Remove-Job $gridJob}
 if($changed -and [IdleDock]::Foreground() -in 'Progman','WorkerW'){[IdleDock]::Desktop()}
}
