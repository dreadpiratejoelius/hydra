# Builds build\dist\HydraSetup-<version>.exe and the portable zip. Run through: mise run package
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$bin = "$root\build\bin\Release"
$dist = "$root\build\dist"
$inno = "$root\build\inno"
$innoUrl = 'https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe'
$innoSha256 = '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0'

$version = [regex]::Match((Get-Content "$root\CMakeLists.txt" -Raw), 'project\(hydra VERSION (\S+)').Groups[1].Value
if (-not $version) { throw 'No version found in CMakeLists.txt' }

$iscc = Get-ChildItem $inno -Recurse -Filter ISCC.exe -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $iscc) {
    New-Item -ItemType Directory -Force $inno | Out-Null
    $setup = "$root\build\innosetup.exe"
    [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest $innoUrl -OutFile $setup -UseBasicParsing
    if ((Get-FileHash $setup -Algorithm SHA256).Hash -ne $innoSha256) { throw 'Inno Setup checksum mismatch' }
    # Portable mode only unpacks: no registry entries, shortcuts or uninstaller.
    $p = Start-Process $setup -ArgumentList '/PORTABLE=1', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER', "/DIR=`"$inno`"" -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "Unpacking Inno Setup failed ($($p.ExitCode))" }
    $iscc = Get-ChildItem $inno -Recurse -Filter ISCC.exe | Select-Object -First 1
    if (-not $iscc) { throw 'ISCC.exe was not found after unpacking Inno Setup' }
}

New-Item -ItemType Directory -Force $dist | Out-Null
& $iscc.FullName /Qp "/DVersion=$version" "/DBin=$bin" "/DOut=$dist" "$PSScriptRoot\hydra.iss"
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed ($LASTEXITCODE)" }
Compress-Archive -Force -Path "$bin\hydra.exe", "$PSScriptRoot\THIRD-PARTY-NOTICES.txt" -DestinationPath "$dist\Hydra-$version-portable.zip"
Get-ChildItem $dist | ForEach-Object { '{0}  {1:N0} KB  {2}' -f $_.Name, ($_.Length / 1KB), (Get-FileHash $_.FullName).Hash }
