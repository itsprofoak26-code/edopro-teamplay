# Updates a game folder from a local server: with a file taken away, with a program that cannot start, and normally.
# After a Release build. -Build builds the test client first.
param([switch]$Build)
$root=(Split-Path (Split-Path $PSScriptRoot)); $bin="$root\tests\bin"
if($Build){ $o=& "$PSScriptRoot\host.ps1" -Build -Name teamplay_client_test -BuildOnly -Skip utils_gui.obj,joystick_wrapper.obj; $o; if("$o" -match 'failed'){ return } }
Add-Type -AssemblyName System.IO.Compression.FileSystem, System.Drawing
$www="$bin\rooms\update_www"; New-Item -ItemType Directory -Force $www | Out-Null
function Get-Md5([string]$f){ (Get-FileHash -LiteralPath $f -Algorithm MD5).Hash.ToLower() }
$cases='noexe','nodll','badexe','good'
foreach($c in $cases){
 $new="$www\$c"; New-Item -ItemType Directory -Force $new | Out-Null
 # Trailing bytes tell the new files from the old ones, and do not keep them from starting
 foreach($f in @("$bin\teamplay_client_test.exe",'ygoprodll.exe'),@("$root\edopro\bin\release\ocgcore.dll",'ocgcore.dll')){ [IO.File]::WriteAllBytes("$new\$($f[1])",([IO.File]::ReadAllBytes($f[0])+[byte[]](1,2,3,4))) }
 if($c -eq 'noexe'){ [IO.File]::Delete("$new\ygoprodll.exe") }
 if($c -eq 'nodll'){ [IO.File]::Delete("$new\ocgcore.dll") }
 if($c -eq 'badexe'){ [IO.File]::WriteAllText("$new\ygoprodll.exe",'not a program') }
 [IO.File]::Delete("$www\$c.zip"); [IO.Compression.ZipFile]::CreateFromDirectory($new,"$www\$c.zip")
 [IO.File]::WriteAllText("$www\$c.json","[{`"name`":`"$c.zip`",`"url`":`"http://127.0.0.1:21999/$c.zip`",`"md5`":`"$(Get-Md5 "$www\$c.zip")`"}]")
}
$server=Start-Process python -ArgumentList '-I','-m','http.server','21999','--bind','127.0.0.1','--directory',"`"$www`"" -WindowStyle Hidden -PassThru
try {
 foreach($group in @('noexe','nodll','badexe'),@('good')){
  $ps=foreach($c in $group){
   $d="$bin\rooms\update_$c"; robocopy "$bin\rooms\client_base" $d /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
   Copy-Item "$bin\teamplay_client_test.exe" "$d\ygoprodll.exe"; Copy-Item "$root\edopro\bin\release\ocgcore.dll" $d
   $conf="$d\config\system.conf"; [IO.File]::WriteAllText($conf,([IO.File]::ReadAllText($conf) -replace 'noClientUpdates = 1','noClientUpdates = 0'))
   $env:TEAMPLAY_TEST_UPDATE="http://127.0.0.1:21999/$c.json"
   $p=Start-Process "$d\ygoprodll.exe" -ArgumentList $root.Replace('\','/'),2,1,1,1,update -WorkingDirectory $d -WindowStyle Hidden -RedirectStandardOutput "$d\out.txt" -RedirectStandardError "$d\err.txt" -PassThru
   $null=$p.Handle; [pscustomobject]@{Case=$c;Dir=$d;P=$p}
  }
  foreach($x in $ps){
   if(-not $x.P.WaitForExit(80000)){ Stop-Process -Id $x.P.Id -Force; "$($x.Case): TIMED OUT" }
   Start-Sleep -Milliseconds 700
   $want=if($x.Case -eq 'good'){ "$www\good" } else { $null }
   $exe=if($want){"$want\ygoprodll.exe"}else{"$bin\teamplay_client_test.exe"}; $dll=if($want){"$want\ocgcore.dll"}else{"$root\edopro\bin\release\ocgcore.dll"}
   $ok=(Test-Path "$($x.Dir)\ygoprodll.exe") -and (Test-Path "$($x.Dir)\ocgcore.dll") -and (Get-Md5 "$($x.Dir)\ygoprodll.exe") -eq (Get-Md5 $exe) -and (Get-Md5 "$($x.Dir)\ocgcore.dll") -eq (Get-Md5 $dll)
   $left=@(Get-ChildItem $x.Dir -Filter *.old -Name)
   if(-not $want -and $left.Count){ $ok=$false }
   "$($x.Case): exit $($x.P.ExitCode), files $(if($ok){'right'}else{'WRONG'}), left over: $($left -join ' ')"
   Get-Content "$($x.Dir)\out.txt" | Select-String 'FAIL|PASSED|CRASH|HANG|ERROR|vain|cannot|menu|see the top' | ForEach-Object { "   $($_.Line)" }
   foreach($f in Get-ChildItem "$($x.Dir)\shots\*.bmp"){ $b=New-Object Drawing.Bitmap $f.FullName; $k=$b.Clone([Drawing.Rectangle]::new(0,0,$b.Width,$b.Height),[Drawing.Imaging.PixelFormat]::Format24bppRgb); $k.Save($f.FullName.Replace('.bmp','.png'),[Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); $k.Dispose() }
  }
 }
} finally { Stop-Process -Id $server.Id -Force; Remove-Item Env:TEAMPLAY_TEST_UPDATE -ErrorAction SilentlyContinue }
