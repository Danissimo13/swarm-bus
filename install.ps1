$ErrorActionPreference = 'Stop'

$repo = 'Danissimo13/swarm-bus'
$target = if ($env:SWARM_BUS_BIN) { $env:SWARM_BUS_BIN } else { Join-Path $env:LOCALAPPDATA 'swarm-bus' }
$program = Join-Path $target 'swarm-bus.exe'
$asset = 'swarm-bus-windows-x64.zip'
$work = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid())
New-Item -ItemType Directory -Force $work, $target | Out-Null

function Assert-Success($action) {
  if ($LASTEXITCODE -ne 0) { throw "$action failed" }
}

function Build-Program {
  $build = Join-Path $PSScriptRoot 'build'
  cmake -S $PSScriptRoot -B $build
  Assert-Success 'Configuration'
  cmake --build $build --config Release --target swarm-bus --parallel 4
  Assert-Success 'Build'
  Copy-Item (Join-Path $build 'Release\swarm-bus.exe') $work
}

function Get-Program {
  $archive = Join-Path $work $asset
  if (Get-Command gh -ErrorAction SilentlyContinue) {
    gh release download --repo $repo --pattern $asset --dir $work
  }
  if (-not (Test-Path $archive)) {
    Invoke-WebRequest "https://github.com/$repo/releases/latest/download/$asset" -OutFile $archive
  }
  Expand-Archive $archive $work
}

try {
  if ($PSScriptRoot -and (Test-Path (Join-Path $PSScriptRoot 'src\interface\main.cpp'))) { Build-Program } else { Get-Program }
  if (Test-Path $program) {
    & $program stop
    Start-Sleep -Seconds 1
  }
  Copy-Item (Join-Path $work 'swarm-bus.exe') $program -Force
} finally {
  Remove-Item -Recurse -Force $work
}

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
if (($userPath -split ';') -notcontains $target) {
  [Environment]::SetEnvironmentVariable('Path', "$userPath;$target", 'User')
  $env:Path += ";$target"
}

& $program setup @args
