#requires -Version 5.1
<#
.SYNOPSIS
  Static architecture guards for native Unity/IL2CPP calls.
.DESCRIPTION
  GameplayEventData based capture methods use Unity.Collections Allocator.Temp.
  Unity rejects those allocations on the Android UI thread (nativePump); they
  must only run from the PlayerLoop updateFunction callback on UnityMain.
  These checks fail the native build if a future edit reintroduces a direct
  nativePump-thread call or removes the dispatcher readiness / action lock.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$srcPath = Join-Path $root 'src\native\wrapper.c'
if (-not (Test-Path -LiteralPath $srcPath)) { throw "missing $srcPath" }
$src = [IO.File]::ReadAllText($srcPath)

function Get-FunctionBody([string]$text, [string]$signature) {
    $i = $text.IndexOf($signature, [StringComparison]::Ordinal)
    if ($i -lt 0) { return $null }
    $open = $text.IndexOf('{', $i + $signature.Length)
    if ($open -lt 0) { return $null }
    $depth = 0
    for ($j = $open; $j -lt $text.Length; $j++) {
        $ch = $text[$j]
        if ($ch -eq '{') { $depth++ }
        elseif ($ch -eq '}') {
            $depth--
            if ($depth -eq 0) { return $text.Substring($open, $j - $open + 1) }
        }
    }
    return $null
}

function Assert-Contains([string]$body, [string]$needle, [string]$label) {
    if ($null -eq $body -or -not $body.Contains($needle)) { throw "guard failed: $label (missing '$needle')" }
}

function Assert-NotContains([string]$body, [string]$needle, [string]$label) {
    if ($null -ne $body -and $body.Contains($needle)) { throw "guard failed: $label (forbidden '$needle')" }
}

$mainTick = Get-FunctionBody $src 'static void hunt_unity_main_tick(void)'
$creature = Get-FunctionBody $src 'static void hunt_creature_tick('
$install  = Get-FunctionBody $src 'static int hunt_main_install(long long now)'
if ($null -eq $mainTick -or $null -eq $creature -or $null -eq $install) {
    throw 'guard failed: dispatcher functions missing (hunt_unity_main_tick / hunt_creature_tick / hunt_main_install)'
}

# 1. Unity-main-thread call: exactly our PlayerLoop callback invokes the capture method.
Assert-Contains $mainTick 'hunt_entity_is_world_target(t.target)' 'capture callback revalidates target'
Assert-Contains $mainTick 'hunt_call(method, NULL, args, &exc)' 'capture callback invokes method'
Assert-Contains $mainTick 'g_hunt_main_ready = 1' 'capture callback publishes readiness heartbeat'
if ($src -match 'hunt_call\s*\(\s*(g_hunt_catchNet|g_hunt_catchBeach)\b') {
    throw 'guard failed: direct hunt_call(g_hunt_catchNet/g_hunt_catchBeach) outside the Unity-main dispatcher'
}
$allMethodCalls = [regex]::Matches($src, 'hunt_call\s*\(\s*method\b')
if ($allMethodCalls.Count -ne 1 -or -not $mainTick.Contains('hunt_call(method, NULL, args, &exc)')) {
    throw 'guard failed: local capture method must only be invoked in hunt_unity_main_tick'
}

# 2. Capture tick only enqueues to the main-thread dispatcher and waits for it.
Assert-Contains $creature 'hunt_main_post(which, pdata, entc, e->guid)' 'creature capture posts to main-thread queue'
Assert-NotContains $creature 'hunt_call(method' 'creature capture must not invoke managed method directly'
Assert-Contains $creature 'g_hunt_main_pending || now < g_hunt_action_until' 'global action lock prevents switching targets mid-request'
Assert-Contains $creature 'now - g_hunt_main_last_ms > 2000' 'dispatcher heartbeat freshness gate'
Assert-Contains $creature 'g_hunt_action_until = now + 2200' 'enqueue arms global action lock'

# 3. Installer validates metadata instead of assuming struct layout.
Assert-Contains $install 'compact_field_offset' 'PlayerLoopSystem offsets come from metadata'
Assert-Contains $install 'Array.CreateInstance' 'append subsystem via managed array API'
Assert-Contains $install 'SetPlayerLoop' 'install callback through public PlayerLoop API'

Write-Host '[ OK ] architecture guards passed (Unity-main capture dispatcher, readiness, action lock)' -ForegroundColor Green
