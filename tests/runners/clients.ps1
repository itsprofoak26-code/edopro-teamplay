param([switch]$Build,[string]$Runs='3,2,11,play;3,2,12,click;3,2,13,observe;2,2,14,click',[int]$Prompts=160,[int]$Skip=7)
$r=(Split-Path (Split-Path $PSScriptRoot))
if($Build){ $o=& "$PSScriptRoot\host.ps1" -Build -Name teamplay_client_test -BuildOnly -Skip utils_gui.obj,joystick_wrapper.obj; $o; if("$o" -match 'failed'){ return } }
# At most three at a time: more only fight over the disk and the graphics card
$i=0; $all=$Runs -split ';'
for($k=0; $k -lt $all.Count; $k+=3){
 $js=foreach($a in $all[$k..([Math]::Min($k+2,$all.Count-1))]){ $i++; Start-Job -ArgumentList "$PSScriptRoot\client.ps1",$a,$i,$Prompts,$Skip -ScriptBlock { param($c,$a,$i,$n,$k) "=== $a"; $a=$a -split ','; & $c -Teams $a[0] -Size $a[1] -Seed $a[2] -Mode $a[3] -Prompts $n -Dir "client$i" -Wait 220 | Select-String -NotMatch "^(robocopy|Using:)" } }
 $null=$js | Wait-Job -Timeout 260; $js | Receive-Job; $js | Remove-Job -Force
}
