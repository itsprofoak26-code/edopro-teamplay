param([int]$Teams=3,[int]$Size=2,[int]$Seed=1,[int]$Prompts=120,[string]$Mode='play',[switch]$Build,[int]$Wait=80,[int]$Lines=400,[string]$Dir='client1')
$root=(Split-Path (Split-Path $PSScriptRoot)); $bin="$root\tests\bin"
if($Build){ $r = & "$PSScriptRoot\host.ps1" -Build -Name teamplay_client_test -BuildOnly -Skip utils_gui.obj,joystick_wrapper.obj; $r; if("$r" -match 'build failed'){ return } }
robocopy "$bin\rooms\client_base" "$bin\rooms\$Dir" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
Copy-Item "$root\edopro\bin\release\ocgcore.dll" "$bin\rooms\$Dir\"
Set-Location "$bin\rooms\$Dir"
$p=Start-Process "$bin\teamplay_client_test.exe" -ArgumentList ($root.Replace('\','/')),$Teams,$Size,$Seed,$Prompts,$Mode -WindowStyle Hidden -RedirectStandardOutput out.txt -RedirectStandardError err.txt -PassThru
$null=$p.Handle
if(-not $p.WaitForExit($Wait*1000)){ "TIMED OUT" | Add-Content out.txt -ErrorAction SilentlyContinue; Write-Output "TIMED OUT"; Stop-Process -Id $p.Id -Force; Start-Sleep 1 }
Get-Content out.txt | Select-Object -First $Lines
"exit code {0:x}" -f $p.ExitCode
Add-Type -AssemblyName System.Drawing
foreach($f in Get-ChildItem shots\*.bmp){ $b=New-Object Drawing.Bitmap $f.FullName; $c=$b.Clone([Drawing.Rectangle]::new(0,0,$b.Width,$b.Height),[Drawing.Imaging.PixelFormat]::Format24bppRgb); $c.Save($f.FullName.Replace('.bmp','.png'),[Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); $c.Dispose() }
Set-Location $root
