param([string[]]$Names=@('multiway'),[int]$Lines=80)
$env:TEAMPLAY_ROOT=Split-Path (Split-Path $PSScriptRoot) # background jobs inherit it
Set-Location $env:TEAMPLAY_ROOT
$vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -latest -property installationPath
$js = foreach($n in $Names){ Start-Job -ArgumentList $n,$vs -ScriptBlock { param($n,$vs) Set-Location $env:TEAMPLAY_ROOT; New-Item -ItemType Directory -Force "tests\bin\obj_$n" | Out-Null
 "#### $n"; & cmd /c "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul 2>nul && cl /nologo /std:c++17 /EHsc /W3 /I ocgcore tests\teamplay_${n}_test.cpp /Fe:tests\bin\teamplay_${n}_test.exe /Fo:tests\bin\obj_$n\ && tests\bin\teamplay_${n}_test.exe edopro\bin\release\ocgcore.dll 2>&1" } }
$null = $js | Wait-Job -Timeout 90; foreach($j in $js){ $j | Receive-Job | ForEach-Object { "$_" } | Select-Object -Last $Lines }; $js | Remove-Job -Force
