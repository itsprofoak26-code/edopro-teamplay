# Publishes a new EDOPro Team Play version for friends.
#   .\publish.ps1 -Notes "What changed"
# Steps:
#   1. bumps and pushes TEAMPLAY_VERSION (unless -Rebuild: republish the current number, e.g. the first release)
#   2. builds the client with that version and its update URL baked in (Release; -DebugBuild to use Debug)
#      Meanwhile GitHub builds the Mac version from the pushed branches (-SkipMac: Windows only;
#      -MacRun <id>, with -Rebuild: use that run of the Mac build instead of starting one;
#      -MacOnly -Rebuild -MacRun <id>: add the Mac files to a version published with -SkipMac)
#   3. packages update-v<N>.zip and EDOPro-TeamPlay-v<N>.zip (tools/package.py)
#   4. uploads both as GitHub release v<N> of itsprofoak26-code/teamplay-updates
#   5. pushes the updated check files to that repo's GitHub Pages site, so older clients
#      offer the update next time they start
param([string]$Notes = "", [switch]$Rebuild, [switch]$DebugBuild, [switch]$SkipMac, [string]$MacRun = "", [switch]$MacOnly)
$ErrorActionPreference = 'Stop'
$root  = $PSScriptRoot
$gh    = 'C:\Program Files\GitHub CLI\gh.exe'
$repo  = 'itsprofoak26-code/teamplay-updates'
$site  = Join-Path $root 'updates'           # checkout of the Pages repo (ignored by this repo)
$out   = Join-Path $root 'dist'

# Runs a native command. Its stderr (git/gh progress and warnings) must not abort the script:
# Windows PowerShell turns native stderr into errors under ErrorActionPreference=Stop.
function Invoke-Native([string]$exe, [string[]]$arguments, [switch]$AllowFail) {
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    & $exe @arguments 2>&1 | ForEach-Object { "$_" } | Out-Host
    $code = $LASTEXITCODE
    $ErrorActionPreference = $prev
    if ($code -and -not $AllowFail) { throw "$exe $($arguments -join ' ') failed ($code)" }
}

# 1. version
$verFile = Join-Path $root 'TEAMPLAY_VERSION'
$version = [int](Get-Content $verFile -Raw).Trim()
if (-not $Rebuild) {
    $version++
    Set-Content -Path $verFile -Value $version -NoNewline
}
$display = "$version"   # public version name: the plain build number (v1, v2, ...)
Write-Host "== Publishing Team Play v$display"

$me = 'itsprofoak26-code/edopro-teamplay'
if ($MacOnly -and -not $MacRun) { throw '-MacOnly needs -MacRun' }
if ($MacRun -and -not $Rebuild) { throw '-MacRun needs -Rebuild' }
if (-not $SkipMac -and -not $MacRun) {
    # The Mac version is built on GitHub, from what is pushed there
    if ((git -C $root branch --show-current) -ne 'main') { throw 'publish from the main branch' }
    foreach ($fork in 'edopro', 'ocgcore') {
        Invoke-Native git @('-C', "$root\$fork", 'fetch', '-q', '--no-recurse-submodules', 'fork', 'teamplay')
        if ((git -C "$root\$fork" rev-parse HEAD) -ne (git -C "$root\$fork" rev-parse FETCH_HEAD)) { throw "$fork is not at the pushed teamplay branch" }
    }
    Invoke-Native git @('-C', $root, 'add', 'TEAMPLAY_VERSION')
    Invoke-Native git @('-C', $root, 'commit', '-m', "Publish Team Play v$display") -AllowFail
    Invoke-Native git @('-C', $root, 'push', 'origin', 'main')
    $before = & $gh run list -R $me --workflow mac.yml --event workflow_dispatch -L 1 --json databaseId -q '.[0].databaseId'
    Invoke-Native $gh @('workflow', 'run', 'mac.yml', '-R', $me, '--ref', 'main')
    for ($i = 0; $i -lt 30 -and (-not $macRun -or $macRun -eq $before); $i++) {
        Start-Sleep 3
        $macRun = & $gh run list -R $me --workflow mac.yml --event workflow_dispatch -L 1 --json databaseId -q '.[0].databaseId'
    }
    if (-not $macRun -or $macRun -eq $before) { throw 'the Mac build did not start' }
}

# 2. build
$cfg = if ($DebugBuild) { 'debug' } else { 'release' }
if ($MacOnly) { Write-Host '== Only the Mac files' } elseif ($DebugBuild) { & "$root\build.ps1" -NoCopy } else { & "$root\build.ps1" -Release -NoCopy }

# keep this version's exe, dll and debug symbols, so crash dumps from players can be read later
$sym = Join-Path $root "symbols\v$display"
New-Item -ItemType Directory -Force $sym | Out-Null
if (-not $MacOnly) { Copy-Item "$root\edopro\bin\$cfg\ygoprodll.exe", "$root\edopro\bin\$cfg\ocgcore.dll",
    "$root\edopro\bin\$cfg\ygoprodll.pdb", "$root\edopro\bin\$cfg\ocgcore.pdb" $sym -Force }

# 3. package
if (-not (Test-Path $site)) { Invoke-Native $gh @('repo', 'clone', $repo, $site) }
Invoke-Native git @('-C', $site, 'pull', '--ff-only')
Remove-Item -Recurse -Force $out -ErrorAction SilentlyContinue
$mac = @()
if ($macRun) {
    Write-Host "== Waiting for the Mac build"
    # GitHub gives up after 15 minutes without a free Mac: then ask again, for that job only
    for ($try = 1; ; $try++) {
        Invoke-Native $gh @('run', 'watch', "$macRun", '-R', $me, '--interval', '30') -AllowFail
        $run = & $gh api "repos/$me/actions/runs/$macRun" | ConvertFrom-Json
        if ($run.status -ne 'completed') { Start-Sleep 15; continue } # the watch itself was cut off
        if ($run.conclusion -eq 'success') { break }
        $bad = @((& $gh api "repos/$me/actions/runs/$macRun/jobs" | ConvertFrom-Json).jobs | Where-Object { $_.conclusion -ne 'success' })
        $noMac = @($bad | Where-Object { $_.runner_name -or @($_.steps).Count }).Count -eq 0 -and $bad.Count
        if (-not $noMac) { throw 'the Mac build or its tests failed' }
        if ($try -ge 8) { throw 'GitHub had no free Mac' }
        Write-Host "== No free Mac at GitHub, asking again"
        Invoke-Native $gh @('run', 'rerun', "$macRun", '-R', $me, '--failed')
        Start-Sleep 20
    }
    Invoke-Native $gh @('run', 'download', "$macRun", '-R', $me, '-n', 'mac', '-D', "$out\mac")
    $mac = @('--mac', "$out\mac\mac.tar.gz")
    if ($MacOnly) { $mac += '--mac-only' }
}
Invoke-Native python (@('-I', "$root\tools\package.py", '--version', "$version", '--bin', "$root\edopro\bin\$cfg",
    '--run', "$root\run", '--cardscripts', "$root\CardScripts", '--out', $out, '--site', $site) + $(if ($Notes) { @('--notes', $Notes) } else { @() }) + $mac)

# 4. release assets
$title = "Team Play v$display"
$macZips = if ($macRun) { @((Join-Path $out "update-mac-v$display.zip"), (Join-Path $out "EDOPro-TeamPlay-v$display-mac.zip")) } else { @() }
$relNotes = if ($Notes) { $Notes } else { $title }
if ($MacOnly) { Invoke-Native $gh (@('release', 'upload', "v$display", '--repo', $repo, '--clobber') + $macZips) }
else { Invoke-Native $gh (@('release', 'create', "v$display", '--repo', $repo, '--title', $title, '--notes', $relNotes,
    (Join-Path $out "update-v$display.zip"), (Join-Path $out "EDOPro-TeamPlay-v$display.zip")) + $macZips) }

# 5. Pages site
Invoke-Native git @('-C', $site, 'add', '-A')
Invoke-Native git @('-C', $site, 'commit', '-m', "Team Play v$display$(if ($MacOnly) { ' for Mac' })")
Invoke-Native git @('-C', $site, 'push')

# 6. record the version in this repo (already done for the Mac build, and nothing new on -Rebuild)
Invoke-Native git @('-C', $root, 'add', 'TEAMPLAY_VERSION')
Invoke-Native git @('-C', $root, 'commit', '-m', "Publish Team Play v$display") -AllowFail
Write-Host "== Published v$display"
Write-Host "   Download page: https://itsprofoak26-code.github.io/teamplay-updates/"
exit 0
