param([string]$Build="build",[string]$Output="dist")
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
Push-Location $root
try {
 if(!(Test-Path "$Build/PrismDock.exe")){throw "Release EXE missing"}
 $version=(Get-Item "$Build/PrismDock.exe").VersionInfo.ProductVersion
 $base="PrismDock-$version-win-x64"
 $target=New-Item -Type Directory -Force $Output
 $stage=New-Item -Type Directory (Join-Path $target ("stage-"+[guid]::NewGuid()))
 $portable=New-Item -Type Directory (Join-Path $stage $base)
 Copy-Item "$Build/PrismDock.exe","README.md","THIRD_PARTY.md","LICENSE" $portable
 Copy-Item licenses,docs $portable -Recurse
 New-Item -Type Directory "$portable/app" | Out-Null
 Copy-Item app/PrismDock.png "$portable/app"
 $name=Join-Path $target "$base.zip"
 Compress-Archive -LiteralPath $portable.FullName -DestinationPath $name -Force
 $lab=New-Item -Type Directory -Path (Join-Path $stage 'PrismDock-Tests')
 Copy-Item "$Build/PrismDock.exe","$Build/OpticalTest.exe","$Build/LiveTest.exe","$Build/FlowTest.exe","$Build/ShellTest.exe","$Build/PolicyTest.exe","tests/smoke.ps1","tests/idle.ps1","LICENSE","THIRD_PARTY.md","docs/VALIDATION.md" $lab
 Copy-Item licenses,docs $lab -Recurse
 $tests=Join-Path $target "$base-tests.zip"
 Compress-Archive -LiteralPath $lab.FullName -DestinationPath $tests -Force
 $verify=Join-Path $stage 'verify'
 Expand-Archive -LiteralPath $name -DestinationPath $verify
 if((Get-FileHash "$Build/PrismDock.exe").Hash -ne (Get-FileHash "$verify/$base/PrismDock.exe").Hash){throw "EXE mismatch"}
 if((Get-ChildItem "$verify/$base" -Recurse -Include '*.ini','*.bmp','*.log','*.dll').Count){throw "Unexpected file"}
 $lines=foreach($file in $name,$tests){$item=Get-Item $file;Write-Host "$($item.Name) $($item.Length) bytes";"$((Get-FileHash $file).Hash)  $($item.Name)"}
 $lines|Set-Content "$target/SHA256SUMS.txt" -Encoding ascii
 $lines
 if($stage.FullName.StartsWith($target.FullName+[IO.Path]::DirectorySeparatorChar) -and $stage.Name -match '^stage-[0-9a-f-]{36}$'){Remove-Item -LiteralPath $stage.FullName -Recurse -Force}
} finally {Pop-Location}
