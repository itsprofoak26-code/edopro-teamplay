# Everything; or with -Part build, then clients and rest at the same time (they share no files or ports)
param([string]$Part='')
$s=$PSScriptRoot
if($Part -in '','build'){
$b=@((Start-Job {param($s) & "$s\host.ps1" -Build -BuildOnly} -ArgumentList $s),(Start-Job {param($s) & "$s\host.ps1" -Build -BuildOnly -Name teamplay_client_test -Skip utils_gui.obj,joystick_wrapper.obj} -ArgumentList $s),(Start-Job {param($s) & "$s\fuzz.ps1" -Build -Jobs 1 -Count 1 -Teams 3 -Lines 3} -ArgumentList $s))
$null=$b|Wait-Job -Timeout 200; $o=$b|Receive-Job; $o|Select-Object -Last 8; if("$o" -match 'failed|error C'){return}
}
if($Part -in '','clients'){
"--- client"; & "$s\clients.ps1" -Prompts 60 -Runs '3,2,51,click;3,2,52,play;2,2,53,click;3,2,54,observe;3,3,55,click;3,1,56,observe' | Select-String '===|FAIL|PASS|TIMED|undo:|CRASH|HANG|cpp|DIFF|zones clicked|ended|client:|open:|same question'
& "$s\clients.ps1" -Prompts 60 -Runs '4,2,61,click;4,2,62,play;4,3,63,click;4,2,64,observe;4,1,65,observe' | Select-String '===|FAIL|PASS|TIMED|undo:|CRASH|HANG|cpp|DIFF|zones clicked|ended|client:|open:|same question'
"--- face-down banished cards"; & "$s\clients.ps1" -Prompts 90 -Runs '2,2,902,click;3,2,906,click;4,2,911,click' | Select-String '===|FAIL|PASS|TIMED|CRASH|HANG|cpp|DIFF|not the ones|face-down'
"--- players leaving, then undo"; & "$s\clients.ps1" -Prompts 200 -Runs '4,2,302,gone;4,2,303,gone;3,2,307,gone' | Select-String '===|FAIL|PASS|TIMED|undone|CRASH|HANG|cpp|ended'
}
if($Part -in '','rest'){
"--- card scripts as changed for three and four teams"
Set-Location (Split-Path (Split-Path $s)); New-Item -ItemType Directory -Force tests\bin\adapted | Out-Null
Get-ChildItem run\repositories\cardscripts\official,run\repositories\cardscripts\pre-release -Filter c*.lua | ForEach-Object { $_.FullName.Substring($PWD.Path.Length+1).Replace('\','/') } | Out-File -Encoding ascii tests\bin\scripts.txt
tests\bin\lua.exe tests\check_scripts.lua tests/bin/scripts.txt tests/bin/adapted; python -I tests\return_cards.py each
$j=foreach($x in @(3,1),@(3,2),@(4,1),@(4,2)){ Start-Job {param($s,$t,$d) "$t teams of $d, only cards every opponent takes part in"; & "$s\fuzz.ps1" -Teams $t -Duelists $d -Jobs 3 -Count 20 -First (40000+$t*100+$d*10000) -Cards cards_each.txt -Lines 40} -ArgumentList $s,$x[0],$x[1] }
$null=$j|Wait-Job -Timeout 200; $j|Receive-Job; $j|Remove-Job -Force
$j=foreach($t in 3,4){ Start-Job {param($s,$t) "host, $t teams, players leaving"; & "$s\host.ps1" -Extra gone -Teams $t -Duelists 1 -Rooms 5 -Jobs 3 -First (30000+$t*100) -Wait 90 -Lines 200 | Select-String 'FAIL|exit|CRASH|undone after' | % Line} -ArgumentList $s,$t }
$null=$j|Wait-Job -Timeout 130; $j|Receive-Job; $j|Remove-Job -Force
"--- nobody answers an undo request: the clock runs on"
$j=foreach($t in 2,3,4){ Start-Job {param($s,$t) "clock, $t teams"; & "$s\host.ps1" -Extra clock -Teams $t -Duelists 1 -Rooms 1 -Jobs 3 -First (45001+$t*10) -Wait 60 -Lines 60 | Select-String 'FAIL|exit|CRASH|clock|no undo' | % Line} -ArgumentList $s,$t }
$null=$j|Wait-Job -Timeout 100; $j|Receive-Job; $j|Remove-Job -Force
"--- who chooses, and where cards go back to"
Set-Location (Split-Path (Split-Path $s)); python -I tests\return_cards.py; $env:FUZZ_ASKED='1'
$j=foreach($x in @(3,1),@(3,2),@(4,2),@(2,2)){ Start-Job {param($s,$t,$d) "$t teams of $d"; & "$s\fuzz.ps1" -Teams $t -Duelists $d -Jobs 2 -Count 20 -First (20000+$t*100) -Cards cards_returns.txt -Lines 40 | Select-String 'duels,|ASKED|choices|FAIL|CRASH|HANG|SetOperationInfo' | % Line} -ArgumentList $s,$x[0],$x[1] }
$null=$j|Wait-Job -Timeout 130; $j|Receive-Job; $j|Remove-Job -Force; $env:FUZZ_ASKED=$null
"--- host, engine, random duels"
$j=foreach($x in @(3,2),@(3,1),@(3,3),@(4,1),@(4,2),@(4,3),@(2,2),@(2,3)){ Start-Job {param($s,$t,$d) "host $t teams of $d"; & "$s\host.ps1" -Teams $t -Duelists $d -Rooms 1 -First (3000+$t*100+$d) -Wait 90 -Lines 40} -ArgumentList $s,$x[0],$x[1] }
$j+=Start-Job {param($s) "2-team duels against v18"; & "$s\fuzz.ps1" -Teams 2 -Jobs 3 -Count 5 -First 7000 -Compare 'symbols\v18\ocgcore.dll' -Lines 30} -ArgumentList $s
$j+=Start-Job {param($s) "3-team duels"; & "$s\fuzz.ps1" -Teams 3 -Jobs 3 -Count 4 -First 7000 -Lines 30} -ArgumentList $s
$null=$j|Wait-Job -Timeout 130; $j|Receive-Job; $j|Remove-Job -Force; $j=@()
$j+=Start-Job {param($s) "4-team duels"; & "$s\fuzz.ps1" -Teams 4 -Jobs 3 -Count 3 -First 7000 -Lines 30} -ArgumentList $s
$j+=Start-Job {param($s) "suites"; & "$s\suites.ps1" -Names core,choice,droll,linger,lock,practice,multiway -Lines 2} -ArgumentList $s
$null=$j|Wait-Job -Timeout 130; $j|Receive-Job; $j|Remove-Job -Force
}
