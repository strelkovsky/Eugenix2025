#version 460
#include "Bistro.glsl"
#define GLTF_CLOUD_VOLUME
#include "BistroLights.glsl"
#include "BistroFog.glsl"
#include "BistroShafts.glsl"

// settings = range, sampling phase, sea-level extinction / .012, view.
// material = shadow toggle, cloud deck, height falloff, HG anisotropy.
layout(binding = 5) uniform sampler2D depthMap;
layout(binding = 6) uniform sampler2D shadowMap;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

float shadowTile(vec2 local, float receiver, int tile)
{
    ivec2 size = textureSize(shadowMap, 0);
    ivec2 pixel = ivec2((local * .5 + .5) * float(size.y));
    pixel = clamp(pixel, ivec2(0), ivec2(size.y - 1));
    pixel.x += tile * size.y;
    return step(receiver - .00008, texelFetch(shadowMap, pixel, 0).r);
}

float sunVisibility(vec3 world)
{
    vec3 p = (lightVP * vec4(world, 1)).xyz;
    if (p.z <= 0.0 || p.z >= 1.0)
        return 1.0;

    // The full scene is tile zero. The two cropped cascades have the
    // same light-space Z range. Blend splits as in surface lighting.
    float lit = 0.0, remaining = 1.0;
    if (cascades[0].z > 0.0)
    {
        vec3 weights = cascadeWeights(world);
        for (int i = 0; i < 2; ++i)
        {
            if (weights[i] <= 0.0)
                continue;
            vec2 local = (p.xy - cascades[i].xy) * cascades[i].z;
            if (max(abs(local.x), abs(local.y)) > .93)
                continue;
            lit += weights[i] * shadowTile(local, p.z, i + 1);
            remaining -= weights[i];
        }
    }
    if (remaining > 0.0)
    {
        float edge = smoothstep(.93, 1.0, max(abs(p.x), abs(p.y)));
        float farLit = edge < 1.0 ? shadowTile(p.xy, p.z, 0) : 1.0;
        lit += remaining * mix(farLit, 1.0, edge);
    }
    return clamp(lit, 0.0, 1.0);
}

float segmentExtinction(float height, vec3 ray, float path)
{
    // Split at ground level. Density is constant below Y=0, exponential above.
    float endHeight = height + ray.y * path;
    float low = min(height, endHeight);
    float high = max(height, endHeight);
    if (low >= 0.0)
        return path * extinction(low) * meanDensity(material.z * (high - low));
    if (high <= 0.0)
        return path * extinction(0.0);
    float above = high / (high - low);
    return path * extinction(0.0) * mix(1.0, meanDensity(material.z * high), above);
}
// The local fog is in viewer units. Only uncovered sky rays continue
// through the dilute aerosol layer, expressed in cloud-space metres.
float distantPath(vec3 ray, float path, bool sky)
{
    if (!sky || shafts.x <= 0.0 || settings.z == 0.0)
        return 0.0;
    float end = 1150.0;
    if (ray.y > 0.0 && material.y > 0.0)
        end = min(end, (cloudBase - eye.y * gltfCloudScale) / ray.y);
    return max(0.0, end - path * gltfCloudScale);
}

// Integrate visibility weighted by the energy lost in each ray segment.
// The midpoint density is independent of the substep shadow jitter.
float march(vec3 ray, float path, float farPath, int steps)
{
    if ((material.x == 0.0 && clouds.x == 0.0) || settings.z == 0.0)
        return 1.0;

    float jitter = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))) + settings.y);
    vec2 start = vec2(0), stepUV = vec2(0);
    if (shafts.w > 0.0)
    {
        mat3x2 basis = cloudLightBasis();
        vec3 origin = eye * gltfCloudScale - vec3(clouds.y, 0, clouds.z);
        start = .5 + (basis * origin - shafts.yz) / shafts.w;
        stepUV = basis * ray / shafts.w;
    }

    float stride = path / float(steps);
    vec3 delta = ray * stride;
    float transmission = 1.0, sum = 0.0;
    for (int i = 0; i < steps; ++i)
    {
        float sigma = extinction(eye.y + delta.y * (float(i) + .5));
        float after = transmission * exp(-sigma * stride);
        vec3 point = eye + delta * (float(i) + jitter);
        float lit = material.x != 0.0 ? sunVisibility(point) : 1.0;
        float cloud;
        if (shafts.w > 0.0)
        {
            vec2 offset = stepUV * (stride * (float(i) + jitter) * gltfCloudScale);
            float fade = smoothstep(.22, .28, max(abs(offset.x), abs(offset.y)));
            cloud = mix(skyVisibility(start + offset), 1.0 - clouds.x, fade);
        }
        else
            cloud = cloudTransmission(point * gltfCloudScale);
        sum += (transmission - after) * lit * cloud;
        transmission = after;
    }
    if (farPath > 0.0)
    {
        vec2 nearOffset = stepUV * (path * gltfCloudScale);
        float tau = shaftOpticalDepth(farPath);
        float distant = distantVisibility(start + nearOffset, nearOffset, stepUV * farPath, tau, jitter);
        sum += transmission * (1.0 - exp(-tau)) * distant;
        transmission *= exp(-tau);
    }
    return transmission < .99999 ? sum / (1.0 - transmission) : 1.0;
}


#ifdef GLTF_LOCAL_VOLUME
#include "BistroLocalShadows.glsl"
layout(binding = 15) uniform sampler2D localDepth;
#ifdef GLTF_VOLUME_RESOLVE
layout(binding = 8) uniform sampler2D localMap;
#else
layout(location = 1) out vec4 localResult;
#endif

// Integrate only the part of the view ray inside each light sphere and
// before the first opaque surface. Uniform angular steps place more samples
// near the light where the inverse-square term changes fastest.
vec3 localScattering(vec3 ray, float path, int steps)
{
    vec3 sum = vec3(0);
    float jitter = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))) + settings.y);
    for (int i = 0; i < lamps.length(); i += 3)
    {
        vec4 source = lamps[i];
        if (source.w <= 0.0)
            break;

        vec3 toLight = source.xyz - eye;
        float center = dot(toLight, ray);
        vec3 perpendicular = toLight - center * ray;
        float h2 = dot(perpendicular, perpendicular);
        float radius2 = source.w * source.w;
        if (h2 >= radius2)
            continue;
        float halfChord = sqrt(radius2 - h2);
        float first = max(-center, -halfChord);
        float last = min(path - center, halfChord);
        if (first >= last)
            continue;

        // The core radius also bounds the change of variables for rays
        // through the emitter. offset = h*tan(angle), dt = h*sec²(angle) da.
        float h = sqrt(max(h2, .0025));
        float start = atan(first, h);
        float da = (atan(last, h) - start) / float(steps);
        for (int k = 0; k < steps; ++k)
        {
            float tangent = tan(start + (float(k) + mix(.5, jitter, .5)) * da);
            float offset = h * tangent;
            float t = center + offset;
            vec3 delta = perpendicular - offset * ray;
            float d2 = dot(delta, delta);
            if (d2 < 1e-10 || d2 >= radius2)
                continue;
            float distanceToLight = sqrt(d2);
            vec3 l = delta / distanceToLight;
            vec3 incident;
            if (!localIrradiance(i, l, d2, radius2, incident))
                continue;
            if (localShadow.x > 0.0)
            {
                float lit = lampVisibility(localDepth, i / 3, -delta, vec3(0), false);
                incident *= mix(1.0, lit, localShadow.x);
            }

            float height = eye.y + ray.y * t;
            float tau = segmentExtinction(eye.y, ray, t) + segmentExtinction(height, l, distanceToLight);
            float dt = h * (1.0 + tangent * tangent) * da;
            sum += incident * (dt * extinction(height) * exp(-tau) * phaseHG(dot(ray, l), material.w));
        }
    }
    return .9 * sum;
}
#endif

#ifdef GLTF_VOLUME_RESOLVE
layout(binding = 7) uniform sampler2D volumeMap;

// Use the actual path length, even when a subpixel foreground object
// has no representative in the half-resolution buffer.
float visibility(vec3 ray, float path, float farPath, out vec3 local)
{
    local = vec3(0);
    ivec2 size = textureSize(volumeMap, 0);
    vec2 pos = uv * vec2(size) - .5;
    ivec2 base = ivec2(floor(pos));
    vec2 f = fract(pos);
    float sum = 0.0, weights = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 at = clamp(base + ivec2(x, y), ivec2(0), size - 1);
        vec2 tap = texelFetch(volumeMap, at, 0).rg;
        // A sky tap includes the distant segment. Never reuse it across a silhouette.
        if ((tap.y < 0.0) != (farPath > 0.0))
            continue;
        float dz = (abs(tap.y) - path) / (.01 + .025 * path);
        vec2 w = mix(1.0 - f, f, vec2(x, y));
        float weight = w.x * w.y * exp2(-dz * dz);
        sum += weight * tap.x;
#ifdef GLTF_LOCAL_VOLUME
        local += weight * texelFetch(localMap, at, 0).rgb;
#endif
        weights += weight;
    }
#ifdef GLTF_LOCAL_VOLUME
    local = weights > .01 ? local / weights : localScattering(ray, path, 12);
#endif
    return weights > .01 ? sum / weights : march(ray, path, farPath, 12);
}

#endif

void main()
{
    ivec2 size = textureSize(depthMap, 0);
    ivec2 at = min(ivec2(uv * vec2(size)), size - 1);
    float z = texelFetch(depthMap, at, 0).r;
    vec2 st = (vec2(at) + .5) / vec2(size);
    vec3 offset = worldPosition(st, min(z, .999999)) - eye;
    float distanceToEye = max(length(offset), 1e-6);
    vec3 ray = offset / distanceToEye;
    float path = z >= 1.0 ? settings.x : min(distanceToEye, settings.x);
    float farPath = distantPath(ray, path, z >= 1.0);

#ifdef GLTF_VOLUME_RESOLVE
    float transmission = exp(-segmentExtinction(eye.y, ray, path) - shaftOpticalDepth(farPath));
    vec3 local;
    float lit = visibility(ray, path, farPath, local);
    float mu = dot(ray, sun.xyz);
    float phase = phaseHG(mu, material.w);
    float background = transmission;
    if (shafts.x > 0.0)
    {
        float forward = phaseHG(mu, min(.84, material.w + .15));
        phase += .6 * shafts.x * forward;
        // The physical sky already contains the solar aureole.
        if (z >= 1.0 && probeFrame.w > 0.0)
        {
            float dusk = 1.0 - smoothstep(.1, .52, sun.y);
            float limit = mix(.32, 1.65, dusk) / (1.0 + 1.25 * phase);
            phase *= mix(1.0, limit, smoothstep(0.0, .5, shafts.x));
            // Remove the occluded portion of the clear-sky scattering already
            // present in the environment. Keep the extinction diagnostic physical.
            float obscured = (1.0 - lit) * (1.0 - transmission);
            background *= 1.0 - min(.5, mix(1.05, 2.0, dusk) * shafts.x * obscured);
        }
    }
    vec3 ambient = night() ? vec3(.003, .005, .01) : vec3(.055, .074, .1);
    vec3 incident = ambient + solarIrradiance() * (lit * phase);
    vec3 scatter = .9 * incident * (1.0 - transmission) + local;
    if (settings.w == 1.0)
        result = vec4(scatter, 1);
    else if (settings.w == 2.0)
        result = vec4(vec3(transmission), 1);
    else if (settings.w == 3.0)
        result = vec4(vec3(lit), 1);
    else if (settings.w == 4.0)
        result = vec4(local, 1);
    else
        // Premultiplied blending attenuates HDR and the uncovered sky equally.
        result = vec4(scatter, 1.0 - background);
#else
    result = vec4(march(ray, path, farPath, shafts.x > 0.0 ? 48 : 32),
                  farPath > 0.0 ? -path : path, 0, 0);
#ifdef GLTF_LOCAL_VOLUME
    localResult = vec4(min(localScattering(ray, path, 16), vec3(65504)), 1.0);
#endif
#endif
}
