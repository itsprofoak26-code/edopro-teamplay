param([int]$Teams=2,[int]$Duelists=2,[int]$Jobs=4,[int]$Count=6,[int]$First=0,[string]$Compare='',[switch]$Build,[int]$Lines=60,[int]$Wait=100,[string]$Dll='edopro\bin\release\ocgcore.dll',[string]$Cards='cards.txt')
$env:TEAMPLAY_ROOT=Split-Path (Split-Path $PSScriptRoot) # background jobs inherit it
Set-Location $env:TEAMPLAY_ROOT
if($Build){ $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -latest -property installationPath
 cmd /c "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul 2>nul && cl /nologo /O2 /std:c++17 /EHsc /W3 /I ocgcore tests\teamplay_fuzz.cpp /Fe:tests\bin\teamplay_fuzz.exe /Fo:tests\bin\obj_fuzz\"; if($LASTEXITCODE){ return } }
$js = foreach($i in 0..($Jobs-1)){ Start-Job -ArgumentList $Teams,$Duelists,($First+$i*1000),$Count,$Dll,$Compare,$Cards -ScriptBlock { param($t,$d,$f,$c,$dll,$cmp,$cards) Set-Location $env:TEAMPLAY_ROOT; & cmd /c "tests\bin\teamplay_fuzz.exe tests\bin\$cards run\repositories\cardscripts $t $d $f $c $dll $cmp 2>&1" } }
$null = $js | Wait-Job -Timeout $Wait; "running after wait: $(@($js | Where-Object State -eq Running).Count)"
$js | Receive-Job | ForEach-Object { "$_".Substring(0,[Math]::Min(300,"$_".Length)) } | Select-Object -First $Lines
$js | Stop-Job; $js | Remove-Job -Force
