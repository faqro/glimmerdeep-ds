# Verifies that the DS floor generator produces exactly the same floors as the Phaser DungeonGenerator for the given days.
# Usage:  .\verify_parity.ps1                      (today + next 6 days)
#         .\verify_parity.ps1 2026-12-24 2027-01-01
# Runs the Phaser generator (Node), compiles/runs the DS generator on the host (WSL g++), and diffs a canonical dump of every
# room: type, connections, secrets, seeds, template, enemies, loot, shops, events, puzzles, hallway doors.
# The only expected differences are boss spawns (DS creates them at generation, Phaser at room load) and derived pillar/rune lines.
param([string[]]$Days)

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$work = Join-Path $env:TEMP 'glimmerdeep_parity'
New-Item -ItemType Directory $work -Force | Out-Null
if (-not $Days -or $Days.Count -eq 0) { $Days = 0..6 | ForEach-Object { (Get-Date).AddDays($_).ToString('yyyy-MM-dd') } }

$env:OUT = Join-Path $work 'ref.json'
node (Join-Path $here 'ref.mjs') @Days | Out-Null
node (Join-Path $here 'canon.mjs') $env:OUT (Join-Path $work 'ref.txt')

function ToWsl($p) { $p = (Resolve-Path $p).Path; "/mnt/" + $p.Substring(0, 1).ToLower() + $p.Substring(2).Replace('\', '/') }
$src = ToWsl (Join-Path $here '..\..\source')
$harness = ToWsl (Join-Path $here 'harness.cpp')
$wslWork = ToWsl $work
$cmd = "cd $wslWork && g++ -std=c++20 -O1 -I$src $harness $src/game/floor_gen.cpp $src/game/dungeon_gen.cpp $src/game/puzzles.cpp $src/game/items.cpp -o h 2>&1 | grep -E 'error|undefined'; ./h $($Days -join ' ') | tr -d '\r' > ds.txt; " +
       "diff <(grep -vE 'RUNE|PIL' ref.txt) <(grep -vE 'RUNE|PIL' ds.txt) | grep -E '^[<>]' | grep -vE '(hollow_stag|crystal_guardian|mothercap|sludge_empress|clockwork_witch|withered_everheart|nyarlathotep) [0-9]+,[0-9]+ hp=' | head -20"
$diff = wsl -e bash -lc $cmd
if ($diff) { Write-Host "MISMATCHES:"; $diff } else { Write-Host "OK: DS floors match Phaser for $($Days.Count) day(s) x 7 floors." }
