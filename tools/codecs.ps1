[CmdletBinding()]
param(
    [switch]$Ghostscript,
    [string]$Destination,
    [string]$Cache
)
$ErrorActionPreference='Stop'
$sourceTree = !(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'BZViewer.exe')) -and (Test-Path -LiteralPath (Join-Path $PSScriptRoot '../src/decode.h'))
if (!$Destination) {
    $Destination = if ($sourceTree) { Join-Path $PSScriptRoot '../build/Release' } else { $PSScriptRoot }
}
if (!$Cache) {
    $Cache = if ($sourceTree) { Join-Path $PSScriptRoot '../build' } else { Join-Path $env:LOCALAPPDATA 'BZViewer/downloads' }
}
$policy = if ($sourceTree) { Join-Path $PSScriptRoot 'policy.xml' } else { Join-Path $PSScriptRoot 'codecs/policy.xml' }
$dest = Join-Path $Destination 'codecs'
$null = New-Item -ItemType Directory -Force -Path $Cache,$dest
$seven = (Get-Command 7z.exe -ErrorAction SilentlyContinue).Source
if (!$seven) { $seven = Join-Path $env:ProgramFiles '7-Zip/7z.exe' }
if (!(Test-Path -LiteralPath $seven)) { throw '7-Zip (7z.exe) is required for extraction.' }
function Expand-Verified([string]$name,[string]$url,[string]$hash,[string[]]$files) {
    $archive = Join-Path $Cache $name
    if (!(Test-Path -LiteralPath $archive)) {
        $ProgressPreference='SilentlyContinue'
        Invoke-WebRequest -Uri $url -OutFile $archive -UseBasicParsing
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $hash) { throw "SHA256 mismatch: $archive" }
    & $seven e -y "-o$dest" $archive @files | Out-Null
    if ($LASTEXITCODE) { throw "Cannot extract $archive" }
    foreach($item in $files){
        if (!(Test-Path -LiteralPath (Join-Path $dest (Split-Path -Leaf $item)))) { throw "Missing $item" }
    }
}
if ($sourceTree -or !(Test-Path (Join-Path $dest 'magick.exe'))) {
    if (!(Test-Path -LiteralPath $policy)) { throw 'Missing ImageMagick policy.xml' }
    if ($sourceTree) { Copy-Item -LiteralPath $policy -Destination $dest -Force }
    Expand-Verified 'im.7z' 'https://github.com/ImageMagick/ImageMagick/releases/download/7.1.2-38/ImageMagick-7.1.2-38-portable-Q16-HDRI-x64.7z' '709ceb8d7284812a6f0cf9ab233467271a8e5ed8915cb5383afe91e4fd1da320' @('magick.exe','colors.xml','LICENSE.txt','NOTICE.txt')
}
if ($Ghostscript) {
    # Extract only the runtime and license, never run the installer.
    Expand-Verified 'gs.exe' 'https://github.com/ArtifexSoftware/ghostpdl-downloads/releases/download/gs10081/gs10081w64.exe' 'e661bfbbbbbd3935a5b6f26dd5e5856e3b1434288178a1132be1cdd5fc28adb8' @('bin\gsdll64.dll','bin\gswin64c.exe','doc\COPYING')
}
Write-Host "Codecs ready: $dest"
