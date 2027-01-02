param([int]$Teams=3,[int]$Duelists=2,[int]$Jobs=1,[int]$Rooms=1,[int]$First=0,[switch]$Build,[int]$Wait=100,[int]$Lines=80,[string]$Name='teamplay_host_test',[switch]$BuildOnly,[string[]]$Skip=@(),[string]$Extra="")
$root=(Split-Path (Split-Path $PSScriptRoot)); $bin="$root\tests\bin"
if($Build){
 $obj="$root\edopro\obj\Win32\Release\ygoprodll"; $rel="$root\edopro\bin\release"; $vc="$root\deps\vcpkg\installed\x86-windows-static"
 $log=[IO.File]::ReadAllText((Get-ChildItem "$obj\ygoprodll.tlog\CL.command.1.tlog").FullName,[Text.Encoding]::Unicode)
 $line=($log -split "`r?`n" | Where-Object { $_ -match '^/c ' } | Select-Object -First 1)
 $defs=([regex]::Matches($line,'/D (?:"(?:[^"\\]|\\.)*"|\S+)') | ForEach-Object Value) -join ' '
 New-Item -ItemType Directory -Force "$bin\obj_$Name" | Out-Null
 $objs=Get-ChildItem "$obj\*.obj" | Where-Object { $_.Name -notin (@('edopro_main.obj','netserver.obj')+$Skip) } | ForEach-Object { '"'+$_.FullName+'"' }
 $sys='wbemuuid opengl32 ws2_32 winmm gdi32 kernel32 user32 imm32 wldap32 crypt32 advapi32 rpcrt4 ole32 oleaut32 uuid winhttp iphlpapi secur32 winspool comdlg32 shell32 dbghelp d3d9' -split ' ' | ForEach-Object { "$_.lib" }
 @("$defs /nologo /std:c++17 /EHsc /MT /O1 /Oy- /Zi /GR- /W3 /I`"$root\ocgcore`" /I`"$root\edopro\gframe`" /I`"$root\edopro\irrlicht\include`" /I`"$vc\include`"") | Set-Content "$bin\obj_$Name\cl.rsp" -Encoding ascii
 $inc=[regex]::Matches($line,'/I ?(?:"[^"]*"|\S+)') | ForEach-Object Value
 ($inc -replace '\.\.\\',"$root\edopro\" ) -join ' ' | Add-Content "$bin\obj_$Name\cl.rsp" -Encoding ascii
 @($objs + "`"$rel\clzma.lib`"","`"$rel\Irrlicht.lib`"","`"$rel\lua.lib`"","`"$rel\ocgcore.lib`"" + ((Get-ChildItem "$vc\lib\*.lib") | ForEach-Object { '"'+$_.FullName+'"' }) + $sys) | Set-Content "$bin\obj_$Name\link.rsp" -Encoding ascii
 $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -latest -property installationPath
 Set-Location "$bin\obj_$Name"
 cmd /c "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul 2>nul && cl /c @cl.rsp $root\tests\$Name.cpp && link /NOLOGO /LTCG /DEBUG /OPT:REF /LARGEADDRESSAWARE /OUT:$bin\$Name.exe $Name.obj @link.rsp" > cl.log 2>&1
 $code=$LASTEXITCODE; Get-Content cl.log | Select-String 'error|unresolved' | Select-Object -First 25 | ForEach-Object { $_.Line }
 if($code){ "build failed"; return }
}
if($BuildOnly){ "built"; return }
$js = foreach($i in 0..($Jobs-1)){ $d="$bin\rooms\$Name$Teams$Duelists$i"; New-Item -ItemType Directory -Force $d | Out-Null
 Start-Job -ArgumentList $d,"$bin\$Name.exe",$root.Replace('\','/'),$Teams,$Duelists,($First+$i*1000),$Rooms,$Extra -ScriptBlock { param($d,$e,$r,$t,$n,$f,$c,$x) Set-Location $d; & cmd /c "$e $r $t $n $f $c $x 2>&1"; "exit $LASTEXITCODE" } }
$null=$js | Wait-Job -Timeout $Wait; "running after wait: $(@($js | Where-Object State -eq Running).Count)"
$js | Receive-Job | ForEach-Object { "$_".Substring(0,[Math]::Min(900,"$_".Length)) } | Select-Object -First $Lines
$js | Stop-Job; $js | Remove-Job -Force


