param([Parameter(Mandatory=$true)][string]$CompilerDirectory)
$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$out = Join-Path $project 'build'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$objects = @()
foreach ($part in @('buffer','hook','trampoline','hde\hde32')) {
    $object = Join-Path $out (($part -replace '\\','_') + '.o')
    & "$CompilerDirectory\gcc.exe" -O2 -c "-I$project\minhook\include" "-I$project\minhook\src" "$project\minhook\src\$part.c" -o $object
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile $part" }
    $objects += $object
}
& "$CompilerDirectory\g++.exe" -std=c++17 -Wall -Wextra -O2 -shared -static -static-libgcc -static-libstdc++ "-I$project\minhook\include" "$project\roulette.cpp" @objects -o "$out\HitmanRoulette.dll" -ld3d9 -lgdi32 -luser32 '-Wl,--kill-at'
if ($LASTEXITCODE -ne 0) { throw 'DLL compilation failed' }
& "$CompilerDirectory\g++.exe" -std=c++17 -Wall -Wextra -O2 -static -static-libgcc -static-libstdc++ -municode -mwindows "$project\launcher.cpp" -o "$out\HitmanRouletteLauncher.exe" -lshell32 -luser32 -lcomdlg32
if ($LASTEXITCODE -ne 0) { throw 'Launcher compilation failed' }
& "$CompilerDirectory\g++.exe" -std=c++17 -Wall -Wextra -O2 -static "$project\tests.cpp" -o "$out\rules-tests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
& "$out\rules-tests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
& "$CompilerDirectory\g++.exe" -std=c++17 -Wall -Wextra -O2 -static "$project\identity-tests.cpp" -o "$out\identity-tests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Identity tests compilation failed' }
& "$out\identity-tests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Identity tests failed' }
foreach ($test in @('settlement-tests','early-combat-tests','roguelike-tests','sa-tests','inventory-tests','roguelike-native-tests','disguise-tests','loadout-tests','group-tests','native-damage-tests','projectile-evidence-tests','opera-damage-tests')) {
    & "$CompilerDirectory\g++.exe" -std=c++17 -Wall -Wextra -O2 -static "$project\$test.cpp" -o "$out\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "$test compilation failed" }
    & "$out\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "$test failed" }
}
