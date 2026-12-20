$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$versions=@{
  'fluxent'='f7c04228b02ab4f143c39cde6f3b185ae8783740'
  'xent-core'='3cb82d5526c4b0c7c9a1146dbbc67cc7965baf74'
  'xent-kit'='07e15c0a30e455bdf9e5c60a370ea6e2a0e83b1a'
  'cwinrt'='f8975813d3720341676c3340887963e2b648dd78'
}
foreach($lib in $versions.Keys){
  $path="build/deps/$lib"
  if(!(Test-Path $path)) { git clone -q --depth 1 -b v0.4.3 "https://github.com/Project-Xent/$lib.git" $path }
  if((git -C $path rev-parse HEAD) -ne $versions[$lib]){throw "Unexpected $lib version"}
}
$uhdr='build/deps/uhdr'
if(!(Test-Path $uhdr)){git clone -q --depth 1 -b v2.0.2 https://github.com/google/libultrahdr.git $uhdr}
if((git -C $uhdr rev-parse HEAD) -ne 'e5f5a022fe96fc4dc2ee35c19f733a50df807abe'){throw 'Unexpected Ultra HDR version'}
$jpg='build/deps/jpeg'
if(!(Test-Path $jpg)){git clone -q --depth 1 -b 3.2.2 https://github.com/libjpeg-turbo/libjpeg-turbo.git $jpg}
if((git -C $jpg rev-parse HEAD) -ne '1c00544ba99ec151c3f4aa3c93c099f9079950cc'){throw 'Unexpected JPEG version'}
cmake -S $jpg -B build/jpeg -G 'Visual Studio 18 2026' -A x64 -DENABLE_SHARED=OFF -DWITH_CRT_DLL=OFF -DWITH_TESTS=OFF -DWITH_TOOLS=OFF -DREQUIRE_SIMD=ON
if($LASTEXITCODE){throw 'JPEG configure failed'}
cmake --build build/jpeg --config Release --parallel --target turbojpeg-static -- /verbosity:quiet
if($LASTEXITCODE){throw 'JPEG build failed'}
cmake -S . -B build -G 'Visual Studio 18 2026' -A x64
if($LASTEXITCODE){throw 'Configure failed'}
cmake --build build --config Release --parallel -- /verbosity:quiet
if($LASTEXITCODE){throw 'Build failed'}
