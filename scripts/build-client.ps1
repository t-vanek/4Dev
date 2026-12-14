# Build the Release x64 client and Windows launcher. Pass -Deploy to stage both in Game.
[CmdletBinding()]
param(
    [ValidateSet('Release')][string]$Configuration = 'Release',
    [ValidateSet('x64')][string]$Platform = 'x64',
    [ValidateSet('clang-x64','msvc-x64')][string]$Preset = 'clang-x64',
    [switch]$Clean,
    [switch]$Deploy
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
& "$root\Client\build.ps1" -Preset $Preset -Clean:$Clean -Deploy:$Deploy

$out = Join-Path $root 'build\launcher-x64'
dotnet publish "$root\Tools\TLauncher.Wpf\TLauncher.Wpf.csproj" -c $Configuration -r "win-$Platform" --self-contained false -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o $out
if ($LASTEXITCODE) { throw 'Launcher publish failed.' }
if ($Deploy) {
    & python -I "$PSScriptRoot/client_security.py" --launcher "$out\TLauncher.Wpf.exe"
    if ($LASTEXITCODE) { throw 'Launcher security check failed.' }
    Copy-Item -LiteralPath "$out\TLauncher.Wpf.exe" -Destination "$root\Game\TLauncher.Wpf.exe"
}
