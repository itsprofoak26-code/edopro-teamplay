# Compiles the headless team-play tests (32-bit, to match ocgcore.dll) and runs them against run/ocgcore.dll
#   teamplay_core_test.cpp    draws, hand limit, deck-out, card moves, effect scope, duelist choice
#   teamplay_choice_test.cpp  duelist choice for mill costs, Deck-top reveals and per-team discards
#   teamplay_linger_test.cpp  lingering effects from a hand effect stay with that duelist, and so do its restrictions
#   teamplay_lock_test.cpp    restrictions lock the duelist who used the card, and their monsters
#   teamplay_practice_test.cpp  3-duelist teams against an empty practice team (3 vs 0)
#   teamplay_multiway_test.cpp  three teams: turn order, attacks, battle tokens, responses, elimination, several opponents
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$out = Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Force $out | Out-Null
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars32.bat'
$inc = Join-Path $root 'ocgcore'
$dll = Join-Path $root 'run\ocgcore.dll'
$failed = 0
foreach ($name in 'teamplay_core_test', 'teamplay_choice_test', 'teamplay_linger_test', 'teamplay_lock_test', 'teamplay_practice_test', 'teamplay_multiway_test') {
    $src = Join-Path $PSScriptRoot "$name.cpp"
    $exe = Join-Path $out "$name.exe"
    cmd /c "`"$vcvars`" >nul 2>nul && cl /nologo /std:c++17 /EHsc /W3 /I`"$inc`" `"$src`" /Fe`"$exe`" /Fo`"$out/`""
    if ($LASTEXITCODE) { throw "compile failed: $name" }
    Write-Host "== $name"
    & $exe $dll
    if ($LASTEXITCODE) { $failed++ }
}
exit $failed
