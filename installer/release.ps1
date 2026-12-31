# Publishes the packaged version on GitHub, where Hydra's Update button finds it. Run through: mise run release
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$cmake = Get-Content CMakeLists.txt -Raw
$version = [regex]::Match($cmake, 'project\(hydra VERSION (\S+)').Groups[1].Value
$repo = [regex]::Match($cmake, 'set\(REPOSITORY "([^"]+)"').Groups[1].Value
$files = "build\dist\HydraSetup-$version.exe", "build\dist\Hydra-$version-portable.zip"
if (-not $version -or -not $repo) { throw 'No version or repository found in CMakeLists.txt' }
foreach ($file in $files) { if (-not (Test-Path $file)) { throw "$file is missing" } }
if (git status --porcelain) { throw 'Commit your changes first, so the release matches the source' }

if (git tag --list "v$version") { throw "Version $version is already tagged. Raise it in CMakeLists.txt first" }
$previous = git tag --list 'v*' --sort=-v:refname | Select-Object -First 1
$notes = if ($previous) { git log --format='- %s' "$previous..HEAD" } else { 'First release.' }
$notesFile = "$root\build\release-notes.md"
[IO.File]::WriteAllLines($notesFile, [string[]]$notes)

git push origin HEAD
if ($LASTEXITCODE -ne 0) { throw 'Pushing the source failed' }
# A draft until every file is up, so nobody is offered half a release.
gh release create "v$version" $files --repo $repo --target (git rev-parse HEAD) --title "Hydra $version" --notes-file $notesFile --draft
if ($LASTEXITCODE -ne 0) { throw 'Creating the release failed' }
gh release edit "v$version" --repo $repo --draft=false --latest
if ($LASTEXITCODE -ne 0) { throw 'The release is still a draft. Publish it on GitHub' }
git fetch origin --tags
