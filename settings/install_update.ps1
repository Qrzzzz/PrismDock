
# The running instance supplies version, ownerPid and controller.
$ErrorActionPreference = 'Stop'
$mutex = [Threading.Mutex]::new($false, 'Local\PrismDock.InstallUpdate')
$locked = $false
$stage = $null
$stopped = $false
try {
    try { $locked = $mutex.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { return }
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
    $manifest = Invoke-WebRequest -Uri "$root/SHA256SUMS.txt" -UseBasicParsing -TimeoutSec 30
    $checksumText = [Text.Encoding]::ASCII.GetString($manifest.RawContentStream.ToArray())
    $checksum = @($checksumText -split '\r?\n' | Where-Object {
        $_ -match ('^[0-9a-fA-F]{64}\s+' + [regex]::Escape($archive) + '$')
    })
    if ($checksum.Count -ne 1) { throw '发布包缺少唯一的 SHA-256 校验值。' }
    Invoke-WebRequest -Uri "$root/$archive" -UseBasicParsing -TimeoutSec 120 -OutFile $zip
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

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $next = Join-Path $stage 'PrismDock.exe'
    $backup = Join-Path $stage 'previous.exe'
    $payload = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $entry = $payload.GetEntry("PrismDock-$version-win-x64/PrismDock.exe")
        if (!$entry) { throw '发布包中缺少 PrismDock.exe。' }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $next)
    } finally {
        $payload.Dispose()
    }
    $candidate = [Diagnostics.FileVersionInfo]::GetVersionInfo($next)
    if ($candidate.ProductName -ne 'PrismDock' -or $candidate.ProductVersion -ne $version) {
        throw '发布包内的程序版本与所选版本不一致。'
    }

    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class PrismDockUpdater {
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
}
'@
    if (!$owner.HasExited) {
        $windowPid = [uint32]0
        $window = [IntPtr]$controller
        [void][PrismDockUpdater]::GetWindowThreadProcessId($window, [ref]$windowPid)
        if ($windowPid -ne $owner.Id -or
            ![PrismDockUpdater]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) -or
            !$owner.WaitForExit(10000)) {
            throw '无法关闭正在运行的 PrismDock。'
        }
    }
    $stopped = $true
    [IO.File]::Replace($next, $exe, $backup)
    $restarted = Start-Process -FilePath $exe -PassThru
    if ($restarted.WaitForExit(2500)) { throw '新版启动后意外退出。' }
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
    $failure = "更新失败。$([Environment]::NewLine)$reason"
} finally {
    if ($stage -and [IO.Directory]::Exists($stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
if ($failure) {
    Add-Type -AssemblyName System.Windows.Forms
    [void][Windows.Forms.MessageBox]::Show($failure, 'PrismDock', 'OK', 'Error')
}
