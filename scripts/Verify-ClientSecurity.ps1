# Verify local deployment inputs, create a clean package, or inspect a finished package.
[CmdletBinding(DefaultParameterSetName='Workspace')]
param(
    [Parameter(ParameterSetName='Package', Mandatory)][string]$PackageDirectory,
    [Parameter(ParameterSetName='Verify', Mandatory)][string]$VerifyPackage
)
$ErrorActionPreference = 'Stop'
$options = @()
if ($PackageDirectory) { $options = @('--package', $PackageDirectory) }
if ($VerifyPackage) { $options = @('--verify-package', $VerifyPackage) }
& python -I "$PSScriptRoot/client_security.py" @options
if ($LASTEXITCODE) { throw 'Client security check failed.' }
