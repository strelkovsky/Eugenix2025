# Run from a Visual Studio Developer PowerShell (MSVC v143).
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/../../..").FullName
$output = Join-Path $root 'Build/HeaderChecks'
New-Item -ItemType Directory -Force $output | Out-Null

$headers = @(
    'Render/OpenGL/Buffer.h'
    'Render/OpenGL/VertexArray.h'
    'Render/OpenGL/ShaderProgram.h'
    'TutorialSupport/Mesh.h'
    'Render/Debug/DebugDrawer.h'
)
$includeDirs = @('Sources/OpenGLSandbox', 'Sources', 'Sources/Engine', 'Deps/glad/include', 'Deps/glm')
$includes = foreach ($dir in $includeDirs) { '/I' + (Join-Path $root $dir) }

foreach ($header in $headers) {
    $name = [IO.Path]::GetFileNameWithoutExtension($header)
    $source = Join-Path $output "$name.cpp"
    $dependencies = Join-Path $output "$name.json"
    Set-Content -LiteralPath $source -Encoding ascii -Value "#include `"$header`""

    & cl.exe /nologo /Zs /std:c++latest /permissive- /EHsc /MDd /D_DEBUG @includes /sourceDependencies $dependencies $source
    if ($LASTEXITCODE -ne 0) { throw "Standalone compilation failed for $header" }

    $report = Get-Content -Raw -LiteralPath $dependencies | ConvertFrom-Json
    foreach ($path in $report.Data.Includes) {
        if ($path.StartsWith("$PSScriptRoot\", [StringComparison]::OrdinalIgnoreCase)) {
            throw "$header includes a sample header: $path"
        }
    }
}
