# SPDX-License-Identifier: GPL-3.0-or-later
# Development PC ONLY. Downloads and installs build tools; never scans evidence.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
Set-Location (Split-Path -Parent $PSScriptRoot)
$root = (Get-Location).Path
$deps = Join-Path $root '.deps'
New-Item -ItemType Directory -Force $deps | Out-Null
$log = Join-Path $root 'SETUP_BUILD.log'
Start-Transcript -Path $log -Append | Out-Null
function Run-Checked([string]$exe, [string[]]$arguments) {
    Write-Host "> $exe $($arguments -join ' ')"
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$exe failed: $LASTEXITCODE" }
}
function Refresh-Path {
    $env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User') + ';' + $env:Path
    foreach ($p in @("$env:ProgramFiles\Git\cmd", "$env:ProgramFiles\CMake\bin", "$env:LOCALAPPDATA\Programs\Python\Python311", "$env:ProgramFiles\Python311")) {
        if (Test-Path $p) { $env:Path = "$p;$env:Path" }
    }
}
function Install-Package([string]$id, [string[]]$extra = @()) {
    $winget = Get-Command winget.exe -ErrorAction SilentlyContinue
    if (-not $winget) { throw 'Windows App Installer (winget) is unavailable. Update/install App Installer from Microsoft and rerun. No manual SDK setup is required on supported Windows with winget.' }
    Run-Checked $winget.Source (@('install','--id',$id,'--exact','--source','winget','--accept-package-agreements','--accept-source-agreements','--disable-interactivity') + $extra)
    Refresh-Path
}
function Find-VS {
    $where = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $where) {
        $p = & $where -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.Component.MSBuild -property installationPath
        if ($LASTEXITCODE -eq 0 -and $p) { return ($p | Select-Object -First 1) }
    }
}
function Has-SDK {
    $base = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include'
    if (-not (Test-Path $base)) { return $false }
    foreach ($d in Get-ChildItem $base -Directory) {
        if ((Test-Path (Join-Path $d.FullName 'um\Windows.h')) -and (Test-Path (Join-Path $d.FullName 'ucrt\stdio.h')) -and (Test-Path (Join-Path $d.FullName 'um\PortableDeviceApi.h')) -and (Test-Path (Join-Path ${env:ProgramFiles(x86)} ('Windows Kits\10\Lib\' + $d.Name + '\um\x64\PortableDeviceGuids.lib')))) { return $true }
    }
    return $false
}
function Find-Python311 {
    $launcher = Get-Command py.exe -ErrorAction SilentlyContinue
    if ($launcher) {
        try {
            $p = & $launcher.Source -3.11-64 -c 'import sys; print(sys.executable)' 2>$null
            if ($LASTEXITCODE -eq 0 -and $p -and (Test-Path $p)) { return $p }
        } catch { Write-Host 'Python 3.11 launcher entry not available yet.' }
    }
    foreach ($p in @("$env:LOCALAPPDATA\Programs\Python\Python311\python.exe", "$env:ProgramFiles\Python311\python.exe")) {
        if (Test-Path $p) {
            & $p -c 'import sys,struct; assert sys.version_info[:2]==(3,11) and struct.calcsize("P")==8' 2>$null
            if ($LASTEXITCODE -eq 0) { return $p }
        }
    }
}
function Download-Zip([string]$url,[string]$file,[string]$folder,[string]$sentinel) {
    if (-not (Test-Path $sentinel)) {
        $part = "$file.part"
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $part
        Move-Item -Force $part $file
        Get-FileHash $file -Algorithm SHA256 | Format-List
        Expand-Archive -LiteralPath $file -DestinationPath $folder -Force
    }
    if (-not (Test-Path $sentinel)) { throw "Archive incomplete: $sentinel" }
}
$stage = 'Build tool setup'
try {
    if (Test-Path 'portable-2.0.6\BUILD_COMPLETE.txt') { Remove-Item 'portable-2.0.6\BUILD_COMPLETE.txt' -Force }
    if (-not [Environment]::Is64BitProcess -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw 'Run this setup in 64-bit Windows on an x64 development PC.' }
    Refresh-Path
    if (-not (Get-Command git.exe -ErrorAction SilentlyContinue)) { Install-Package 'Git.Git' }
    if (-not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) { Install-Package 'Kitware.CMake' }
    $cm = & cmake.exe --version | Select-Object -First 1
    if ($cm -notmatch 'cmake version (\d+\.\d+\.\d+)' -or [version]$Matches[1] -lt [version]'3.22.0') { throw 'CMake 3.22+ required. Update existing CMake and rerun.' }
    $py = Find-Python311
    if (-not $py) { Install-Package 'Python.Python.3.11' @('--architecture','x64'); $py = Find-Python311 }
    if (-not $py) { throw 'Python 3.11 x64 installation not detected. Rerun after installation/reboot if requested.' }
    $vs = Find-VS
    if (-not $vs -or -not (Has-SDK)) {
        $override = '--passive --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.Windows11SDK.22621'
        if (-not $vs) {
            $where = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
            if (Test-Path $where) { $vs = & $where -latest -version '[17.0,18.0)' -products '*' -property installationPath | Select-Object -First 1 }
        }
        if (-not $vs) {
            Install-Package 'Microsoft.VisualStudio.2022.BuildTools' @('--override',$override)
        } else {
            $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\setup.exe'
            if (-not (Test-Path $installer)) { throw 'Visual Studio Installer not found.' }
            $p = Start-Process -FilePath $installer -ArgumentList "modify --installPath `"$vs`" --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.Windows11SDK.22621" -Wait -PassThru
            if ($p.ExitCode -ne 0) { throw "Visual Studio modify exit $($p.ExitCode); if restart requested, restart and rerun." }
        }
        $vs = Find-VS
    }
    if (-not $vs -or -not (Has-SDK)) { throw 'MSVC 2022 or Windows SDK with WPD headers/library not detected. If installer requested a restart, restart and rerun.' }
    $msbuild = Join-Path $vs 'MSBuild\Current\Bin\amd64\MSBuild.exe'
    if (-not (Test-Path $msbuild)) { throw 'MSBuild x64 not found.' }
    $env:VCPKG_ROOT = Join-Path $deps 'vcpkg'
    $env:VCPKG_DISABLE_METRICS = '1'
    $env:VCPKG_VISUAL_STUDIO_PATH = $vs
    # 2026-12-05: the February 2025 registry requests an obsolete MSYS2 runtime.
    # Update existing checkout too, preserving the downloads and installed caches.
    $vcpkgTag = '2026.10.16'
    $vcpkgRef = "refs/tags/$vcpkgTag"
    $vcpkgRepo = 'https://github.com/microsoft/vcpkg.git'
    if (-not (Test-Path (Join-Path $env:VCPKG_ROOT '.git'))) {
        Run-Checked 'git.exe' @('clone','--depth','1','--branch',$vcpkgTag,$vcpkgRepo,$env:VCPKG_ROOT)
    } else {
        $changes = & git.exe -C $env:VCPKG_ROOT status --porcelain --untracked-files=no
        if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect existing vcpkg checkout.' }
        if ($changes) { throw 'Tracked vcpkg files have local changes. Back them up and restore them before retrying. No files were overwritten.' }
        $head = & git.exe -C $env:VCPKG_ROOT rev-parse HEAD
        if ($LASTEXITCODE -ne 0) { throw 'Cannot determine existing vcpkg revision.' }
        # rev-parse --quiet avoids treating a missing local tag as a fatal error.
        $target = & git.exe -C $env:VCPKG_ROOT rev-parse --verify --quiet "$vcpkgRef^{commit}"
        if ($LASTEXITCODE -ne 0 -or $head -ne $target) {
            Run-Checked 'git.exe' @('-C',$env:VCPKG_ROOT,'fetch','--depth','1',$vcpkgRepo,"${vcpkgRef}:${vcpkgRef}")
            Run-Checked 'git.exe' @('-C',$env:VCPKG_ROOT,'checkout','--detach',$vcpkgRef)
        }
    }
    Write-Host "Using vcpkg registry $vcpkgTag"
    Run-Checked 'git.exe' @('-C',$env:VCPKG_ROOT,'rev-parse','HEAD')
    # Re-bootstrap even if the previous vcpkg.exe exists, so tool and registry match.
    Run-Checked (Join-Path $env:VCPKG_ROOT 'bootstrap-vcpkg.bat') @('-disableMetrics')
    $stage = 'vcpkg/libarchive'
    Write-Host "=== $stage ==="
    Run-Checked (Join-Path $env:VCPKG_ROOT 'vcpkg.exe') @('install','libudfread:x64-windows','libarchive:x64-windows','sdl2:x64-windows','ffmpeg[core,avcodec,avformat,swscale,swresample]:x64-windows')
    $env:ONNXRUNTIME_ROOT = Join-Path $deps 'onnxruntime-win-x64-1.20.1'
    $stage = 'ONNX Runtime 1.20.1 (Microsoft NuGet)'
    Write-Host "=== $stage ==="
    $ortHeader = Join-Path $env:ONNXRUNTIME_ROOT 'include\onnxruntime_c_api.h'
    $ortLib = Join-Path $env:ONNXRUNTIME_ROOT 'lib\onnxruntime.lib'
    $ortDll = Join-Path $env:ONNXRUNTIME_ROOT 'lib\onnxruntime.dll'
    if (-not ((Test-Path $ortHeader -PathType Leaf) -and (Test-Path $ortLib -PathType Leaf) -and (Test-Path $ortDll -PathType Leaf))) {
        $nugetZip = Join-Path $deps 'Microsoft.ML.OnnxRuntime.1.20.1.zip'
        $nugetDir = Join-Path $deps 'onnxruntime-nuget-1.20.1'
        if (-not (Test-Path $nugetZip -PathType Leaf)) {
            $urls = @(
                'https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.20.1/microsoft.ml.onnxruntime.1.20.1.nupkg',
                'https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime/1.20.1'
            )
            foreach ($url in $urls) {
                Write-Host "Downloading: $url"
                try {
                    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$nugetZip.part" -ErrorAction Stop
                    Move-Item -LiteralPath "$nugetZip.part" -Destination $nugetZip -Force
                    break
                } catch {
                    Write-Warning "Download failed: $url | $($_.Exception.Message)"
                    if (Test-Path "$nugetZip.part") { Remove-Item -LiteralPath "$nugetZip.part" -Force }
                }
            }
        }
        if (-not (Test-Path $nugetZip -PathType Leaf)) { throw 'Microsoft NuGet download failed on both official endpoints. See URLs above.' }
        Get-FileHash -LiteralPath $nugetZip -Algorithm SHA256 | Format-List
        try { Expand-Archive -LiteralPath $nugetZip -DestinationPath $nugetDir -Force }
        catch { throw "Cannot extract $nugetZip. If incomplete, delete only this ZIP and rerun. $($_.Exception.Message)" }
        $headers = @('build\native\include','buildTransitive\native\include') | ForEach-Object { Join-Path $nugetDir $_ } | Where-Object { Test-Path (Join-Path $_ 'onnxruntime_c_api.h') -PathType Leaf } | Select-Object -First 1
        $native = Join-Path $nugetDir 'runtimes\win-x64\native'
        if (-not $headers -or -not (Test-Path (Join-Path $native 'onnxruntime.dll') -PathType Leaf) -or -not (Test-Path (Join-Path $native 'onnxruntime.lib') -PathType Leaf)) { throw 'Unexpected NuGet SDK layout: required C headers or Windows x64 binaries missing.' }
        $ortIncludeDir = Join-Path $env:ONNXRUNTIME_ROOT 'include'
        $ortLibDir = Join-Path $env:ONNXRUNTIME_ROOT 'lib'
        New-Item -ItemType Directory -Force $ortIncludeDir,$ortLibDir | Out-Null
        Copy-Item -Path (Join-Path $headers '*') -Destination $ortIncludeDir -Recurse -Force
        Copy-Item -Path (Join-Path $native '*.dll') -Destination $ortLibDir -Force
        Copy-Item -Path (Join-Path $native '*.lib') -Destination $ortLibDir -Force
        foreach ($notice in @('LICENSE','LICENSE.txt','ThirdPartyNotices.txt','ThirdPartyNotices.md')) {
            $noticePath = Join-Path $nugetDir $notice
            if (Test-Path $noticePath -PathType Leaf) {
                $noticeName = if ($notice -like 'LICENSE*') { 'LICENSE' } else { 'ThirdPartyNotices.txt' }
                Copy-Item -LiteralPath $noticePath -Destination (Join-Path $env:ONNXRUNTIME_ROOT $noticeName) -Force
            }
        }
    }
    foreach ($required in @($ortHeader,$ortLib,$ortDll)) {
        if (-not (Test-Path $required -PathType Leaf)) { throw "Missing ONNX SDK file: $required" }
    }
    Write-Host 'ONNX Runtime C SDK ready.' 
    # Fixed non-V8 PDFium build; verify the published release SHA-256 before unpacking.
    $stage = 'PDFium 8086'
    Write-Host "=== $stage ==="
    $env:PDFIUM_ROOT = Join-Path $deps 'pdfium-8086-x64'
    $pdfPkg = Join-Path $deps 'pdfium-8086-win-x64.tgz'
    $pdfHash = '1fd8af952832dbb0eb16d9249f68fe09e5f5ebf7c3dd9f6066ea2720cc28487d'
    if ((Test-Path $pdfPkg) -and (Get-FileHash $pdfPkg -Algorithm SHA256).Hash.ToLowerInvariant() -ne $pdfHash) { Remove-Item $pdfPkg -Force }
    if (-not (Test-Path $pdfPkg)) {
        $pdfUrl = 'https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8086/pdfium-win-x64.tgz'
        Write-Host "Downloading: $pdfUrl"
        Invoke-WebRequest -UseBasicParsing -Uri $pdfUrl -OutFile "$pdfPkg.part"
        if ((Get-FileHash "$pdfPkg.part" -Algorithm SHA256).Hash.ToLowerInvariant() -ne $pdfHash) { throw 'PDFium package SHA-256 mismatch' }
        Move-Item "$pdfPkg.part" $pdfPkg -Force
    }
    if (Test-Path $env:PDFIUM_ROOT) { Remove-Item $env:PDFIUM_ROOT -Recurse -Force }
    New-Item -ItemType Directory -Force $env:PDFIUM_ROOT | Out-Null
    Push-Location $env:PDFIUM_ROOT
    try { Run-Checked 'cmake.exe' @('-E','tar','xf',$pdfPkg) } finally { Pop-Location }
    if (-not (Test-Path (Join-Path $env:PDFIUM_ROOT 'include\fpdfview.h'))) { throw 'PDFium headers missing after unpacking.' }
    Write-Host "Verified PDFium release SHA-256: $pdfHash"
    # TSK uses its upstream Release_NoLibs project: no optional EWF/VHD/VMDK SDKs.
    # Retarget the old toolset to v143 and match the dynamic CRT used by vcpkg.
    $stage = 'The Sleuth Kit'
    Write-Host "=== $stage ==="
    $env:TSK_ROOT = Join-Path $deps 'sleuthkit-4.12.1'
    if (-not (Test-Path (Join-Path $env:TSK_ROOT '.git'))) {
        Run-Checked 'git.exe' @('clone','--depth','1','--branch','sleuthkit-4.12.1','https://github.com/sleuthkit/sleuthkit.git',$env:TSK_ROOT)
    }
    Run-Checked 'git.exe' @('-C',$env:TSK_ROOT,'rev-parse','HEAD')
    $proj = Join-Path $env:TSK_ROOT 'win32\libtsk\libtsk.vcxproj'
    $xml = [IO.File]::ReadAllText($proj)
    $xml = $xml.Replace('<RuntimeLibrary>MultiThreaded</RuntimeLibrary>','<RuntimeLibrary>MultiThreadedDLL</RuntimeLibrary>')
    [IO.File]::WriteAllText($proj,$xml,(New-Object System.Text.UTF8Encoding($false)))
    $libdir = Join-Path $env:TSK_ROOT 'lib'
    New-Item -ItemType Directory -Force $libdir | Out-Null
    Run-Checked $msbuild @((Join-Path $env:TSK_ROOT 'win32\tsk-win.sln'),'/t:libtsk','/m','/p:Configuration=Release_NoLibs','/p:Platform=x64','/p:PlatformToolset=v143','/p:WindowsTargetPlatformVersion=10.0',"/p:OutDir=$libdir/",'/p:WholeProgramOptimization=false')
    $tskLib = Join-Path $libdir 'libtsk.lib'
    if (-not (Test-Path $tskLib)) { throw 'TSK build did not produce libtsk.lib in expected directory.' }
    $env:TSK_EXTRA_LIBRARIES = 'ws2_32;advapi32;shlwapi;oleaut32'
    # Use a private venv; no Python dependency on the examined PC.
    $stage = 'Python and AI model'
    Write-Host "=== $stage ==="
    $venv = Join-Path $deps 'modelenv'
    if (-not (Test-Path (Join-Path $venv 'Scripts\python.exe'))) { Run-Checked $py @('-m','venv',$venv) }
    $python = Join-Path $venv 'Scripts\python.exe'
    $model = Join-Path $root 'models\nsfw.onnx'
    $prov = Join-Path $root 'models\nsfw.provenance.txt'
    $revision = '04367978d3474804ab1a00a9bd6548b741764069'
    $valid = $false
    if ((Test-Path $model) -and (Test-Path $prov)) {
        $hash = (Get-FileHash $model -Algorithm SHA256).Hash.ToLowerInvariant()
        $lines = Get-Content $prov
        $valid = ($lines -contains "sha256=$hash") -and ($lines -contains "revision=$revision")
    }
    if (-not $valid) {
        Run-Checked $python @('-m','pip','install','torch==2.5.1','--index-url','https://download.pytorch.org/whl/cpu')
        Run-Checked $python @('-m','pip','install','-r','tools/requirements.txt')
        Run-Checked $python @('tools/export_model.py','--revision',$revision)
    }
    if (-not (Test-Path $model) -or -not (Test-Path $prov)) { throw 'ONNX model or provenance missing.' }
    # Never claim a complete build without TSK, the model and all runtime DLLs.
    if (Test-Path 'portable-2.0.6\BUILD_COMPLETE.txt') { Remove-Item 'portable-2.0.6\BUILD_COMPLETE.txt' -Force }
    $stage = 'Discovering Secrets compilation and tests'
    Write-Host "=== $stage ==="
    $env:STP_VS_PATH = $vs
    Run-Checked (Join-Path $root 'BUILD.BAT') @()
    $stage = 'Optional DirectML runtime (CPU runtime is retained)'
    Write-Host "=== $stage ==="
    $gpuOut = Join-Path $root 'portable-2.0.6\gpu'
    try {
        $gpuPackages = @(@{id='Microsoft.ML.OnnxRuntime.DirectML';version='1.20.1'},@{id='Microsoft.AI.DirectML';version='1.15.2'})
        $gpuDirs = @()
        foreach ($pkg in $gpuPackages) {
            $id=$pkg.id.ToLowerInvariant(); $ver=$pkg.version
            $z=Join-Path $deps "$id.$ver.zip"; $dir=Join-Path $deps "$id.$ver"
            if (!(Test-Path $z -PathType Leaf)) {
                $urls=@("https://api.nuget.org/v3-flatcontainer/$id/$ver/$id.$ver.nupkg","https://www.nuget.org/api/v2/package/$($pkg.id)/$ver")
                foreach ($url in $urls) {
                    try { Write-Host "Downloading: $url"; Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$z.part" -ErrorAction Stop; Move-Item "$z.part" $z -Force; break }
                    catch { Write-Warning $_.Exception.Message; Remove-Item "$z.part" -Force -ErrorAction SilentlyContinue }
                }
            }
            if (!(Test-Path $z -PathType Leaf)) { throw "Optional GPU package unavailable: $id" }
            Expand-Archive -LiteralPath $z -DestinationPath $dir -Force
            $gpuDirs += $dir
        }
        $ortGpu=Join-Path $gpuDirs[0] 'runtimes\win-x64\native'
        $dml=Get-ChildItem $gpuDirs[1] -Recurse -File -Filter 'DirectML.dll' | Where-Object { $_.FullName -match '[\\/](x64-win|win-x64|x64)[\\/]' } | Select-Object -First 1
        if (!(Test-Path (Join-Path $ortGpu 'onnxruntime.dll')) -or !$dml) { throw 'Optional GPU native x64 DLL layout not recognized' }
        New-Item -ItemType Directory -Force $gpuOut | Out-Null
        Copy-Item (Join-Path $ortGpu '*.dll') $gpuOut -Force
        Copy-Item $dml.FullName $gpuOut -Force
        foreach($i in 0,1){
            Get-ChildItem $gpuDirs[$i] -File | Where-Object {$_.Name -match 'license|notice'} | ForEach-Object {Copy-Item $_.FullName (Join-Path $root "portable-2.0.6\licenses\gpu-$i-$($_.Name)") -Force}
        }
        Write-Host 'Optional DirectML binaries staged.'
    } catch {
        Write-Warning "GPU runtime not available: $($_.Exception.Message). CPU remains available."
        # Only remove known staged GPU binaries; never touch CPU runtime or source/destination.
        foreach($dll in @('onnxruntime.dll','onnxruntime_providers_shared.dll','DirectML.dll')){Remove-Item (Join-Path $gpuOut $dll) -Force -ErrorAction SilentlyContinue}
    }
    $stage = 'Portable package and checksums' 
    Write-Host "=== $stage ==="
    $redist = Join-Path $vs 'VC\Redist\MSVC'
    if (-not (Test-Path $redist)) { throw 'Visual C++ redistributable directory missing.' }
    $crt = Get-ChildItem $redist -Directory | Sort-Object { try { [version]$_.Name } catch { [version]'0.0' } } -Descending | ForEach-Object { Join-Path $_.FullName 'x64\Microsoft.VC143.CRT' } | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $crt) { throw 'VC143 x64 app-local runtime missing.' }
    Copy-Item (Join-Path $crt '*.dll') (Join-Path $root 'portable-2.0.6') -Force
    foreach ($rel in @('DiscoveringSecrets.exe','DiscoveringSecrets.ico','PrepareDestination.ps1','ZeroDestination.cs','stp_rawprobe.exe','onnxruntime.dll','pdfium.dll','SDL2.dll','vcruntime140.dll','msvcp140.dll','models\nsfw.onnx','models\nsfw.provenance.txt')) {
        if (-not (Test-Path (Join-Path (Join-Path $root 'portable-2.0.6') $rel))) { throw "Portable file missing: $rel" }
    }
    $exePath = Join-Path $root 'portable-2.0.6\DiscoveringSecrets.exe'
    $versionInfo = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($exePath)
    if ($versionInfo.ProductName -ne 'Discovering Secrets' -or $versionInfo.ProductVersion -ne '2.0.6' -or $versionInfo.FileMajorPart -ne 2 -or $versionInfo.FileMinorPart -ne 0 -or $versionInfo.FileBuildPart -ne 6 -or $versionInfo.FilePrivatePart -ne 0) {
        throw "Unexpected executable identity: $($versionInfo.ProductName) / $($versionInfo.ProductVersion) / $($versionInfo.FileVersion)"
    }
    Write-Host "Verified executable version: $($versionInfo.ProductName) $($versionInfo.ProductVersion)"
    Get-ChildItem 'portable-2.0.6' -Recurse -File | Where-Object { $_.Name -notin @('SHA256_BUILD.txt','BUILD_COMPLETE.txt') } | ForEach-Object { $h=(Get-FileHash $_.FullName -Algorithm SHA256).Hash; "$h  $($_.FullName.Substring((Join-Path $root 'portable-2.0.6').Length+1))" } | Set-Content 'portable-2.0.6\SHA256_BUILD.txt' -Encoding UTF8
    'Discovering Secrets 2.0.6: build, CTest and executable identity passed; Windows physical-disk, MTP/PTP device and end-to-end AI validation still required.' | Set-Content 'portable-2.0.6\BUILD_COMPLETE.txt' -Encoding ASCII
    Write-Host 'Build complete: portable-2.0.6\DiscoveringSecrets.exe. Test on a clean Windows x64 development/test machine before use.'
} catch {
    Write-Host "SETUP FAILED [$stage]: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host $_.InvocationInfo.PositionMessage
    Write-Host $_.ScriptStackTrace
    exit 1
} finally {
    Stop-Transcript | Out-Null
}
