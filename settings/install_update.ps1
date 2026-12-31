
# The running instance supplies version, ownerPid, controller, panel and statusFile.
$ErrorActionPreference = 'Stop'
$mutex = [Threading.Mutex]::new($false, 'Local\PrismDock.InstallUpdate')
$locked = $false
$stage = $null
$stopped = $false
$failure = $null
$currentStep = 0
$utf8NoBom = [Text.UTF8Encoding]::new($false)

function Write-UpdateProgress {
    param(
        [int]$Step,
        [string]$State,
        [int]$Percent = -1,
        [long]$Downloaded = 0,
        [long]$Total = 0,
        [long]$Speed = 0,
        [string]$Detail = ''
    )
    if (-not $statusFile) { return }
    $script:currentStep = $Step
    $safeDetail = ($Detail -replace "[\r\n]+", ' ').Trim()
    $lines = @(
        "step=$Step"
        "state=$State"
        "percent=$Percent"
        "downloaded=$Downloaded"
        "total=$Total"
        "speed=$Speed"
        "detail=$safeDetail"
        "end=1"
    ) -join "`n"
    try {
        [IO.File]::WriteAllText($statusFile, $lines, $utf8NoBom)
        if ($panel -and ([Management.Automation.PSTypeName]'PrismDockUpdater').Type) {
            [void][PrismDockUpdater]::PostMessage([IntPtr]$panel, 0x803E, [IntPtr]::Zero, [IntPtr]::Zero)
        }
    } catch {}
}

try {
    try { $locked = $mutex.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) {
        Write-UpdateProgress 0 'error' -1 0 0 0 '已有更新任务正在进行中，请等待完成。'
        return
    }
    Write-UpdateProgress 0 'running' -1 0 0 0 '正在准备更新环境并校验目标版本…'

    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class PrismDockUpdater {
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint flags, uint ms, out IntPtr result);
    public static bool Request(IntPtr h, uint process, uint message) {
        uint pid;
        IntPtr result;
        return h != IntPtr.Zero && GetWindowThreadProcessId(h, out pid) != 0 && pid == process &&
               SendMessageTimeout(h, message, IntPtr.Zero, IntPtr.Zero, 2, 1500, out result) != IntPtr.Zero &&
               result != IntPtr.Zero;
    }
}
'@

    $owner = Get-Process -Id $ownerPid
    $exe = $owner.MainModule.FileName
    $ownerHandle = $owner.Handle
    $current = $owner.MainModule.FileVersionInfo
    if ($current.ProductName -ne 'PrismDock' -or [version]$version -le [version]$current.ProductVersion) {
        throw '安装目标与更新版本不匹配。'
    }

    $stage = Join-Path ([IO.Path]::GetDirectoryName($exe)) ('.PrismDock-update-' + [guid]::NewGuid())
    [void][IO.Directory]::CreateDirectory($stage)
    $archive = "PrismDock-$version-win-x64.zip"
    $root = "https://github.com/Qrzzzz/PrismDock/releases/download/v$version"
    $zip = Join-Path $stage $archive
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

    Write-UpdateProgress 0 'running' -1 0 0 0 '正在从 GitHub 获取 SHA256SUMS.txt 校验清单…'
    $manifest = Invoke-WebRequest -Uri "$root/SHA256SUMS.txt" -UseBasicParsing -TimeoutSec 30
    $checksumText = [Text.Encoding]::ASCII.GetString($manifest.RawContentStream.ToArray())
    $checksum = @($checksumText -split '\r?\n' | Where-Object {
        $_ -match ('^[0-9a-fA-F]{64}\s+' + [regex]::Escape($archive) + '$')
    })
    if ($checksum.Count -ne 1) { throw '发布包缺少唯一的 SHA-256 校验值。' }

    Write-UpdateProgress 1 'running' 0 0 0 0 "正在连接并下载 $archive…"
    $req = [Net.HttpWebRequest]::Create("$root/$archive")
    $req.UserAgent = 'PrismDock'
    $req.Timeout = 30000
    $req.ReadWriteTimeout = 30000
    $resp = $req.GetResponse()
    $total = [long]$resp.ContentLength
    $downloaded = [long]0
    $inStream = $null
    $outStream = $null
    try {
        $inStream = $resp.GetResponseStream()
        $outStream = [IO.File]::Create($zip)
        $buffer = New-Object byte[] 65536
        $watch = [Diagnostics.Stopwatch]::StartNew()
        $lastReport = -1000.0
        $initPct = if ($total -gt 0) { 0 } else { -1 }
        Write-UpdateProgress 1 'running' $initPct 0 $(if ($total -gt 0) { $total } else { 0 }) 0 "正在下载 $archive"
        while (($read = $inStream.Read($buffer, 0, $buffer.Length)) -gt 0) {
            $outStream.Write($buffer, 0, $read)
            $downloaded += $read
            $elapsedMs = $watch.ElapsedMilliseconds
            if ($elapsedMs - $lastReport -ge 100) {
                $lastReport = $elapsedMs
                $pct = if ($total -gt 0) { [int][Math]::Min(100, [Math]::Floor(($downloaded * 100.0) / $total)) } else { -1 }
                $sec = [Math]::Max(0.1, $watch.Elapsed.TotalSeconds)
                $spd = [long][Math]::Floor($downloaded / $sec)
                Write-UpdateProgress 1 'running' $pct $downloaded $(if ($total -gt 0) { $total } else { 0 }) $spd "正在下载 $archive"
            }
        }
        $sec = [Math]::Max(0.05, $watch.Elapsed.TotalSeconds)
        $spd = [long][Math]::Floor($downloaded / $sec)
        $finalTotal = if ($total -gt 0) { $total } else { $downloaded }
        Write-UpdateProgress 1 'running' 100 $downloaded $finalTotal $spd '更新包下载完成'
    } finally {
        if ($outStream) { $outStream.Dispose() }
        if ($inStream) { $inStream.Dispose() }
        if ($resp) { $resp.Dispose() }
    }

    Write-UpdateProgress 2 'running' -1 $downloaded $finalTotal 0 '正在计算并核对安装包 SHA-256 校验值…'
    $stream = [IO.File]::OpenRead($zip)
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        $actual = [BitConverter]::ToString($sha256.ComputeHash($stream)).Replace('-', '')
    } finally {
        $stream.Dispose()
        $sha256.Dispose()
    }
    if ($actual -ne $checksum[0].Substring(0, 64)) {
        throw '发布包 SHA-256 校验失败。'
    }

    Write-UpdateProgress 3 'running' -1 $downloaded $finalTotal 0 '正在解压 PrismDock.exe 并核验版本号…'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $next = Join-Path $stage 'PrismDock.exe'
    $backup = Join-Path $stage 'previous.exe'
    $payload = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $entry = @($payload.Entries | Where-Object {
            $_.FullName.Replace('\','/') -ceq "PrismDock-$version-win-x64/PrismDock.exe"
        })
        if ($entry.Count -ne 1) { throw '发布包中应有且仅有一个 PrismDock.exe。' }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry[0], $next)
    } finally {
        $payload.Dispose()
    }
    $candidate = [Diagnostics.FileVersionInfo]::GetVersionInfo($next)
    if ($candidate.ProductName -ne 'PrismDock' -or $candidate.ProductVersion -ne $version) {
        throw '发布包内的程序版本与所选版本不一致。'
    }

    Write-UpdateProgress 4 'running' -1 $downloaded $finalTotal 0 '正在安全退出当前实例并替换为新版本…'
    # WM_APP + 13 asks the running instance to exit only if there is no unsaved draft.
    if ($owner.HasExited -or ![PrismDockUpdater]::Request([IntPtr]$controller, $owner.Id, 0x800D)) {
        throw '无法安全重启 PrismDock。请保存设置并关闭其他对话框后重试。'
    }
    if (!$owner.WaitForExit(10000)) { throw '等待 PrismDock 退出超时。' }
    $stopped = $true
    [IO.File]::Replace($next, $exe, $backup)
    $restarted = Start-Process -FilePath $exe -PassThru
    # WM_APP + 14 confirms a functioning message loop, including a start during screen lock.
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        if ($restarted.WaitForExit(150)) { throw '新版启动后意外退出。' }
        $hub = [PrismDockUpdater]::FindWindow('PrismDock.Controller', 'Prism Dock')
        $ready = [PrismDockUpdater]::Request($hub, $restarted.Id, 0x800E)
    } until ($ready -or $clock.Elapsed.TotalSeconds -ge 12)
    if (!$ready) {
        if (![PrismDockUpdater]::Request($hub, $restarted.Id, 0x800D) -or !$restarted.WaitForExit(5000)) {
            $reason = "新版尚未就绪，已保留更新备份 $stage"
            $stage = $null
            $stopped = $false
            throw $reason
        }
        throw '新版未能就绪。'
    }
    if ($restarted.WaitForExit(1200)) { throw '新版启动后意外退出。' }
} catch {
    $reason = $_.Exception.Message
    if ($stopped) {
        try {
            if ($backup -and [IO.File]::Exists($backup)) {
                if ([IO.File]::Exists($exe)) {
                    [IO.File]::Replace($backup, $exe, (Join-Path $stage 'failed.exe'))
                } else {
                    [IO.File]::Move($backup, $exe)
                }
            }
            Start-Process -FilePath $exe
        } catch {
            $reason += [Environment]::NewLine + "旧版恢复失败。更新备份位于 $stage"
            $stage = $null
        }
    }
    Write-UpdateProgress $currentStep 'error' -1 0 0 0 $reason
    $failure = "更新失败。$([Environment]::NewLine)$reason"
} finally {
    if ($stage -and [IO.Directory]::Exists($stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
    $panelAlive = $false
    if ($panel -and ([Management.Automation.PSTypeName]'PrismDockUpdater').Type) {
        $panelAlive = [PrismDockUpdater]::IsWindow([IntPtr]$panel)
    }
    if ($statusFile -and [IO.File]::Exists($statusFile) -and (!$failure -or !$panelAlive)) {
        Remove-Item -LiteralPath $statusFile -Force -ErrorAction SilentlyContinue
    }
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
if ($failure) {
    $panelAlive = $false
    if ($panel -and ([Management.Automation.PSTypeName]'PrismDockUpdater').Type) {
        $panelAlive = [PrismDockUpdater]::IsWindow([IntPtr]$panel)
    }
    if (!$panelAlive) {
        Add-Type -AssemblyName System.Windows.Forms
        [void][Windows.Forms.MessageBox]::Show($failure, 'PrismDock', 'OK', 'Error')
    }
}
