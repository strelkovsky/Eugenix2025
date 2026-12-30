#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 cameraPosition;
    layout(offset=80) float gridRadius;
    layout(offset=96) float cellSize;
    layout(offset=112) float minPixels;
    layout(offset=128) int showAxes;
};


layout(location=0) in vec3 worldPosition;

layout(location=0) out vec4 color;

float lineCoverage(vec2 coordinate, float spacing)
{
    vec2 grid = coordinate / spacing;
    vec2 width = max(fwidth(grid), vec2(0.00001));
    vec2 distanceToLine = abs(fract(grid + 0.5) - 0.5) / width;
    return 1.0 - clamp(min(distanceToLine.x, distanceToLine.y), 0.0, 1.0);
}

void main()
{
    vec2 position = worldPosition.xz;
    vec2 dx = dFdx(position);
    vec2 dy = dFdy(position);
    float worldPerPixel = max(max(length(dx), length(dy)), 0.00001);
    float lod = max(0.0, log(worldPerPixel * minPixels / cellSize) / log(10.0));
    float fineSize = cellSize * pow(10.0, floor(lod));
    float fine = lineCoverage(position, fineSize);
    float coarse = lineCoverage(position, fineSize * 10.0);
    float coverage = max(fine * (1.0 - fract(lod)), coarse);

    float fade = 1.0 - smoothstep(gridRadius * 0.55, gridRadius * 0.95,
                                  length(position - cameraPosition.xz));
    vec3 lineColor = mix(vec3(0.48, 0.54, 0.60), vec3(0.72, 0.78, 0.84), coarse);

    if (showAxes != 0)
    {
        vec2 axisWidth = max(fwidth(position), vec2(0.00001));
        float xAxis = 1.0 - clamp(abs(position.y) / axisWidth.y, 0.0, 1.0);
        float zAxis = 1.0 - clamp(abs(position.x) / axisWidth.x, 0.0, 1.0);
        lineColor = mix(lineColor, vec3(0.95, 0.30, 0.25), xAxis);
        lineColor = mix(lineColor, vec3(0.25, 0.55, 1.0), zAxis);
        coverage = max(coverage, max(xAxis, zAxis));
    }

    color = vec4(lineColor, coverage * fade * 0.85);
}
