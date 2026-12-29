param([string]$File,[string]$Dir='client6',[int]$Wait=60)
$root=(Split-Path (Split-Path $PSScriptRoot)); $bin="$root\tests\bin"
robocopy "$bin\rooms\client_base" "$bin\rooms\$Dir" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
Copy-Item "$root\edopro\bin\release\ocgcore.dll" "$bin\rooms\$Dir\"; New-Item -ItemType Directory -Force "$bin\rooms\$Dir\replay" | Out-Null; Copy-Item $File "$bin\rooms\$Dir\replay\a.yrpX"
Set-Location "$bin\rooms\$Dir"; $env:TP_DEBUG='1'
$p=Start-Process "$bin\teamplay_client_test.exe" -ArgumentList ($root.Replace('\','/')),3,2,1,1,replay -WindowStyle Hidden -RedirectStandardOutput out.txt -RedirectStandardError err.txt -PassThru; $null=$p.Handle
if(-not $p.WaitForExit($Wait*1000)){ "TIMED OUT"; Stop-Process -Id $p.Id -Force }
Set-Location $root; "== $Dir exit $($p.ExitCode)"
