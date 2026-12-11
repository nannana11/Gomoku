param(
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$MingwBin,
    [Parameter(Mandatory)][string]$CMakeBin,
    [string]$StageRoot = [IO.Path]::GetTempPath(),
    [string]$OnnxRuntimeRoot,
    [string]$ModelFile,
    [switch]$TestFixture,
    [string]$FixtureDir,
    [switch]$Screenshots,
    [string]$QtSourceRoot,
    [string]$VcRuntimeDir
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if ($OnnxRuntimeRoot -and !$ModelFile -and !$TestFixture) {
    $ModelFile = Join-Path $repo 'ai_engine/gomoku_model.onnx'
}
$formal = $OnnxRuntimeRoot -or $ModelFile
if ($formal -and !($OnnxRuntimeRoot -and $ModelFile)) {
    throw 'A formal package requires both -OnnxRuntimeRoot and -ModelFile.'
}
if ($TestFixture -and !$formal) {
    throw '-TestFixture requires a runtime SDK and an ONNX model.'
}
if ($FixtureDir -and !$TestFixture) {
    throw '-FixtureDir is only available with -TestFixture.'
}
if ($VcRuntimeDir -and !$formal) {
    throw '-VcRuntimeDir is for packages that link ONNX Runtime.'
}

$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$qtSources = if ($QtSourceRoot) { (Resolve-Path -LiteralPath $QtSourceRoot).Path } else {
    Join-Path (Split-Path -Parent $qt) 'Src'
}
$compiler = (Resolve-Path -LiteralPath $MingwBin).Path
$tools = (Resolve-Path -LiteralPath $CMakeBin).Path
$stageParent = (Resolve-Path -LiteralPath $StageRoot).Path
if ($stageParent -match '[^\x00-\x7F]') {
    throw 'Use an ASCII -StageRoot for Qt 6.8 Windows tools.'
}

$stage = Join-Path $stageParent ('gm' + [Guid]::NewGuid().ToString('N').Substring(0, 6))
$build = Join-Path $stage 'b'
$dist = Join-Path $repo 'dist'
$packageName = 'Gomoku-Mock-Windows-x64'
$smokeMode = 'mock'
$modelHash = $null
$vcRuntime = @{}
if ($formal) {
    $smokeMode = 'onnx'
    $sdkSource = (Resolve-Path -LiteralPath $OnnxRuntimeRoot).Path
    $modelSource = (Resolve-Path -LiteralPath $ModelFile).Path
    if (!(Test-Path -LiteralPath $modelSource -PathType Leaf) -or [IO.Path]::GetExtension($modelSource) -ne '.onnx') {
        throw '-ModelFile must point to an ONNX model file.'
    }
    if (!$TestFixture) {
        $modelStream = [IO.File]::OpenRead($modelSource)
        try {
            $prefix = New-Object byte[] 4096
            $prefixLength = $modelStream.Read($prefix, 0, $prefix.Length)
            if ([Text.Encoding]::ASCII.GetString($prefix, 0, $prefixLength).Contains('Gomoku fixture QA')) {
                throw 'This model is a generated test fixture. Package it with -TestFixture.'
            }
        } finally {
            $modelStream.Dispose()
        }
    }
    $modelHash = (Get-FileHash -LiteralPath $modelSource -Algorithm SHA256).Hash
    $packageName = 'Gomoku-ONNX-Windows-x64'
    if ($TestFixture) {
        $dist = Join-Path $dist 'diagnostics'
        $packageName = 'Gomoku-ONNX-Fixture-Windows-x64'
    }
}
$package = Join-Path $stage $packageName

function Invoke-BuildCommand([string]$Executable, [string[]]$Arguments) {
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Executable failed with exit code $LASTEXITCODE. Staging directory: $stage"
    }
}

function Copy-LicenseNotices([string]$Destination, [string[]]$Paths) {
    $files = @($Paths | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) })
    if ($files.Count -eq 0) {
        return
    }
    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    Copy-Item -LiteralPath $files -Destination $Destination
}

function Assert-X64Pe([string]$Path) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($reader.ReadUInt16() -ne 0x5a4d) {
            throw "$Path is not a Windows PE file."
        }
        $reader.BaseStream.Position = 0x3c
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x00004550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "$Path is not a Windows x64 binary."
        }
    } finally {
        $reader.Dispose()
    }
}

if ($VcRuntimeDir) {
    $vcRoot = (Resolve-Path -LiteralPath $VcRuntimeDir).Path
    foreach ($name in @('msvcp140.dll', 'msvcp140_1.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) {
        $file = Join-Path $vcRoot $name
        Assert-X64Pe $file
        $signature = Get-AuthenticodeSignature -LiteralPath $file
        if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Microsoft Corporation') {
            throw "$name must be an authentic Microsoft x64 redistributable file."
        }
        $vcRuntime[$name] = $file
    }
}

function Test-PackagedApplication([string]$PackageDir) {
    $required = @('gomoku.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'platforms/qwindows.dll',
        'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')
    if ($formal) {
        $required += 'onnxruntime.dll'
    }
    foreach ($dependency in $required) {
        $file = Join-Path $PackageDir $dependency
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
            throw "Deployment is missing $dependency."
        }
        Assert-X64Pe $file
    }
    if ($formal) {
        $packedModel = Join-Path $PackageDir 'models/gomoku_model.onnx'
        if ((Get-FileHash -LiteralPath $packedModel -Algorithm SHA256).Hash -ne $modelHash) {
            throw 'The packaged ONNX model does not match the source model.'
        }
    }
    foreach ($name in $vcRuntime.Keys) {
        $deployed = Join-Path $PackageDir $name
        if ((Get-FileHash -LiteralPath $deployed).Hash -ne (Get-FileHash -LiteralPath $vcRuntime[$name]).Hash) {
            throw "The app-local runtime copy differs from its source: $name"
        }
    }

    $emptyWorkingDirectory = New-Item -ItemType Directory -Path (Join-Path $stage 'empty-working-directory')
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = Join-Path $PackageDir 'gomoku.exe'
    $start.Arguments = '--smoke-test -platform windows'
    $start.WorkingDirectory = $emptyWorkingDirectory.FullName
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.EnvironmentVariables['Path'] = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($variable in @('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_QPA_PLATFORM', 'QT_QPA_PLATFORMTHEME')) {
        $start.EnvironmentVariables.Remove($variable)
    }
    $smoke = [Diagnostics.Process]::Start($start)
    try {
        $stdoutTask = $smoke.StandardOutput.ReadToEndAsync()
        $stderrTask = $smoke.StandardError.ReadToEndAsync()
        if (!$smoke.WaitForExit(20000)) {
            $smoke.Kill()
            throw "The deployed application did not finish its smoke test in 20 seconds. Staging directory: $stage"
        }
        $stdout = $stdoutTask.GetAwaiter().GetResult().Trim()
        $stderr = $stderrTask.GetAwaiter().GetResult().Trim()
        if ($smoke.ExitCode -ne 0 -or $stdout -ne "Gomoku smoke OK ($smokeMode)") {
            throw "Deployed application failed (exit $($smoke.ExitCode)). Stdout: '$stdout'. Stderr: '$stderr'. Staging directory: $stage"
        }
        Write-Output $stdout
        if ($stderr) {
            Write-Output $stderr
        }
    } finally {
        $smoke.Dispose()
    }
}

$savedPath = $env:Path
$savedScreenshots = $env:GOMOKU_SCREENSHOT_DIR
try {
    New-Item -ItemType Directory -Path $stage, $dist -Force | Out-Null
    foreach ($name in @('CMakeLists.txt', 'external', 'src', 'tests', 'resources', 'examples')) {
        Copy-Item -LiteralPath (Join-Path $repo $name) -Destination $stage -Recurse
    }
    if ($formal) {
        $searchSources = New-Item -ItemType Directory -Path (Join-Path $stage 'ai_engine')
        foreach ($name in @('alpha_beta_search.cpp', 'alpha_beta_search.h', 'onnx_run_control.h')) {
            Copy-Item -LiteralPath (Join-Path $repo "ai_engine/$name") -Destination $searchSources.FullName
        }
    }

    $configure = @('-S', $stage, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        "-DCMAKE_MAKE_PROGRAM=$tools/ninja.exe", "-DCMAKE_CXX_COMPILER=$compiler/g++.exe",
        "-DCMAKE_PREFIX_PATH=$qt")
    if ($formal) {
        $sdk = New-Item -ItemType Directory -Path (Join-Path $stage 'ort')
        foreach ($directory in @('include', 'lib', 'bin')) {
            $source = Join-Path $sdkSource $directory
            if (Test-Path -LiteralPath $source -PathType Container) {
                Copy-Item -LiteralPath $source -Destination $sdk.FullName -Recurse
            }
        }
        $model = Join-Path $stage 'input-model.onnx'
        Copy-Item -LiteralPath $modelSource -Destination $model
        $configure += @('-DGOMOKU_USE_MOCK=OFF', "-DGOMOKU_ONNXRUNTIME_ROOT=$($sdk.FullName)",
            "-DGOMOKU_MODEL_FILE=$model")
        if ($TestFixture) {
            $configure += '-DGOMOKU_DIAGNOSTIC_BUILD=ON'
        }
        if ($FixtureDir) {
            $fixtures = Join-Path $stage 'fixture-input'
            Copy-Item -LiteralPath (Resolve-Path -LiteralPath $FixtureDir).Path -Destination $fixtures -Recurse
            $configure += "-DGOMOKU_TEST_FIXTURE_DIR=$fixtures"
        }
    } else {
        $configure += '-DGOMOKU_USE_MOCK=ON'
    }

    $env:Path = "$compiler;$qt/bin;$tools;$savedPath"
    Invoke-BuildCommand "$tools/cmake.exe" $configure
    Invoke-BuildCommand "$tools/cmake.exe" @('--build', $build, '--parallel', '6')

    if ($Screenshots) {
        $env:GOMOKU_SCREENSHOT_DIR = Join-Path $dist 'screenshots'
    }
    Invoke-BuildCommand "$tools/ctest.exe" @('--test-dir', $build, '--output-on-failure')
    Invoke-BuildCommand "$tools/cmake.exe" @('--install', $build, '--prefix', $package)
    Invoke-BuildCommand "$qt/bin/windeployqt.exe" @('--release', '--compiler-runtime', '--no-opengl-sw',
        '--no-system-d3d-compiler', '--skip-plugin-types', 'generic,networkinformation,tls',
        '--translations', 'zh_CN', (Join-Path $package 'gomoku.exe'))

    Copy-Item -LiteralPath (Join-Path $repo 'examples') -Destination $package -Recurse
    Copy-Item -LiteralPath (Join-Path $repo 'docs/使用说明.md'), (Join-Path $repo 'docs/资源与依赖.md') -Destination $package
    $notices = New-Item -ItemType Directory -Path (Join-Path $package 'notices')
    if ($vcRuntime.Count -gt 0) {
        $vcNotices = New-Item -ItemType Directory -Path (Join-Path $notices.FullName 'msvc')
        $runtimeDetails = foreach ($name in ($vcRuntime.Keys | Sort-Object)) {
            $file = Get-Item -LiteralPath $vcRuntime[$name]
            Copy-Item -LiteralPath $file.FullName -Destination $package
            "$name $($file.VersionInfo.FileVersion) SHA-256 $((Get-FileHash -LiteralPath $file.FullName).Hash)"
        }
        @(
            'Microsoft Visual C++ x64 application-local redistributables'
            'https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files'
            ''
            $runtimeDetails
        ) | Set-Content -LiteralPath (Join-Path $vcNotices.FullName 'runtime-files.txt') -Encoding utf8
    }
    $mascotNotices = New-Item -ItemType Directory -Path (Join-Path $notices.FullName 'mascot')
    Copy-Item -LiteralPath (Join-Path $repo 'resources/mascot/SOURCES.md'),
        (Join-Path $repo 'resources/mascot/manifest.json') -Destination $mascotNotices.FullName
    $qtNotice = Join-Path $qt 'sbom'
    if (Test-Path -LiteralPath $qtNotice -PathType Container) {
        Get-ChildItem -LiteralPath $qtNotice -File -Filter 'qt*.spdx.json' |
            Where-Object { $_.Name -match '^qt(?:base|translations)-.+\.spdx\.json$' } |
            Copy-Item -Destination $notices.FullName
    }
    $qtLicenses = Join-Path $notices.FullName 'qt'
    $distributionLicenses = Join-Path $qt 'LICENSES'
    if (Test-Path -LiteralPath $distributionLicenses -PathType Container) {
        $files = Get-ChildItem -LiteralPath $distributionLicenses -File
        Copy-LicenseNotices (Join-Path $qtLicenses 'distribution') $files.FullName
    }
    foreach ($component in @('qtbase', 'qttranslations')) {
        $sourceLicenses = Join-Path $qtSources "$component/LICENSES"
        if (Test-Path -LiteralPath $sourceLicenses -PathType Container) {
            $files = Get-ChildItem -LiteralPath $sourceLicenses -File
            Copy-LicenseNotices (Join-Path $qtLicenses $component) $files.FullName
        }
    }

    $compilerLicenses = Join-Path (Split-Path -Parent $compiler) 'licenses'
    Copy-LicenseNotices (Join-Path $qtLicenses 'gnu') @(
        (Join-Path $compilerLicenses 'gcc/COPYING3'),
        (Join-Path $compilerLicenses 'mpfr/COPYING.LESSER')
    )
    $compilerNotices = Join-Path $notices.FullName 'mingw'
    Copy-LicenseNotices (Join-Path $compilerNotices 'gcc') @(
        (Join-Path $compilerLicenses 'gcc/COPYING3'),
        (Join-Path $compilerLicenses 'gcc/COPYING.RUNTIME')
    )
    Copy-LicenseNotices (Join-Path $compilerNotices 'mingw-w64') @(
        (Join-Path $compilerLicenses 'mingw-w64/COPYING.MinGW-w64-runtime.txt')
    )
    Copy-LicenseNotices (Join-Path $compilerNotices 'winpthreads') @(
        (Join-Path $compilerLicenses 'winpthreads/COPYING')
    )
    if ($formal) {
        $ortNotices = New-Item -ItemType Directory -Path (Join-Path $notices.FullName 'onnxruntime')
        foreach ($name in @('LICENSE', 'LICENSE.txt', 'ThirdPartyNotices.txt')) {
            $file = Join-Path $sdkSource $name
            if (Test-Path -LiteralPath $file -PathType Leaf) {
                Copy-Item -LiteralPath $file -Destination $ortNotices.FullName
            }
        }
    }
    if ($TestFixture) {
        Set-Content -LiteralPath (Join-Path $package 'DIAGNOSTIC-ONLY.txt') -Encoding UTF8 -Value @(
            'ONNX synthetic fixture. This archive is for integration diagnostics only.',
            'The fixture does not provide trained Gomoku gameplay or validated evaluations.'
        )
    }

    $archive = Join-Path $stage "$packageName.zip"
    Compress-Archive -LiteralPath $package -DestinationPath $archive -CompressionLevel Optimal
    $extracted = Join-Path $stage 'verification'
    Expand-Archive -LiteralPath $archive -DestinationPath $extracted
    Test-PackagedApplication (Join-Path $extracted $packageName)

    $published = Join-Path $dist "$packageName.zip"
    Copy-Item -LiteralPath $archive -Destination $published -Force
    Write-Output "Archive: $published"
} finally {
    $env:Path = $savedPath
    $env:GOMOKU_SCREENSHOT_DIR = $savedScreenshots
}
