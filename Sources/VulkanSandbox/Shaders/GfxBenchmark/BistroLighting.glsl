layout(binding = 9) uniform sampler2D shadowMap;
#if !defined(CAPTURE_STREET) || defined(GLTF_MATERIAL)
#include "BistroPCSS.glsl"
#endif

float sampleSun(vec2 st, float receiver, vec3 n, float density)
{
    vec2 texel = 1.0 / textureSize(shadowMap, 0);
#if !defined(CAPTURE_STREET) || defined(GLTF_MATERIAL)
    if (shadowFilter.x > 0.0)
        return pcss(st, receiver, n, texel, density);
#endif
    float lit = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            lit += step(receiver, textureLod(shadowMap, st + vec2(i, j) * texel, 0.0).r);
    return lit / 9.0;
}

float visibility(vec3 world, vec3 n)
{
    float normalOffset = .025;
#ifdef GLTF_MATERIAL
    if (shadowFilter.x > 0.0)
        normalOffset = settings.x;
#endif
    vec3 p = (lightVP * vec4(world + n * normalOffset, 1)).xyz;
    float bias = .00008 + .00019 * (1.0 - max(0.0, dot(n, sun.xyz)));
    float lit = 0.0, farWeight = 1.0;
#if !defined(CAPTURE_STREET) || defined(GLTF_MATERIAL)
    if (cascades[0].z > 0.0)
    {
        vec3 weights = cascadeWeights(world);
        for (int i = 0; i < 2; ++i)
        {
            if (weights[i] <= 0.0)
                continue;
            vec4 tile = cascades[i];
#ifdef GLTF_MATERIAL
            // The viewer uses three equal squares arranged horizontally.
            float density = tile.z;
#else
            float density = .5 * tile.z;
#endif
            vec3 q = (lightVP * vec4(world + n * (normalOffset / density), 1)).xyz;
            vec2 local = (q.xy - tile.xy) * tile.z;
            // Fall back to the full map if the filter footprint could reach a neighbour.
            if (max(abs(local.x), abs(local.y)) > .93 || q.z <= 0.0 || q.z >= 1.0)
                continue;
#ifdef GLTF_MATERIAL
            vec2 st = globalShadowUV(local * .5 + .5 + vec2(float(i + 1), 0.0));
#else
            vec2 st = vec2(shadowFilter.w, .5 * float(i)) + (local * .5 + .5) * vec2(.5 * shadowFilter.w, .5);
#endif
            lit += weights[i] * sampleSun(st, q.z - bias / density, n, density);
            farWeight -= weights[i];
        }
        if (farWeight <= 0.0)
            return lit;
    }
#endif
    float inside = 1.0 - smoothstep(.93, 1.0, max(abs(p.x), abs(p.y)));
    if (inside <= 0.0 || p.z <= 0.0 || p.z >= 1.0)
        return lit + farWeight * .55;
    float farLit = sampleSun(globalShadowUV(p.xy * .5 + .5), p.z - bias, n, 1.0);
    return lit + farWeight * mix(.55, farLit, inside);
}

#include "BistroLights.glsl"
#include "BistroIBL.glsl"
#include "BistroReflections.glsl"
#include "BistroLocalShadows.glsl"

#ifdef GLTF_IBL
// glTF reserves binding 10 for material AO and binding 15 for local shadows.
layout(binding = 11) uniform sampler2D brdfLut;
layout(binding = 13) uniform samplerCube iblMaps[4];

vec3 environmentDirection(vec3 d)
{
    float c = probeFrame.x, s = probeFrame.y;
    return vec3(c * d.x + s * d.z, d.y, c * d.z - s * d.x);
}

// Local maps are captured in world space with premultiplied coverage. Only the
// uncovered fraction sees the rotated global environment, even after GGX filtering.
vec3 localReflection(vec3 point, vec3 ray, float lod, vec3 globalLight)
{
    if (probeFrame.z == 0.0)
        return globalLight;

    vec2 w = vec2(0);
    for (int i = 0; i < 2; ++i)
    {
        vec3 edge = min(point - probes[i].lower.xyz, probes[i].upper.xyz - point);
        w[i] = smoothstep(0.0, probes[i].center.w, min(edge.x, min(edge.y, edge.z)));
    }
    float coverage = 1.0 - (1.0 - w.x) * (1.0 - w.y);
    w *= coverage / max(w.x + w.y, 1e-6);
    vec4 local = vec4(0);
    if (w.x > 0.0)
    {
        vec3 d = probeFrame.z > 1.0 ? projectedDirection(probes[0], point, ray) : ray;
        local += w.x * textureLod(iblMaps[2], d, lod);
    }
    if (w.y > 0.0)
    {
        vec3 d = probeFrame.z > 1.0 ? projectedDirection(probes[1], point, ray) : ray;
        local += w.y * textureLod(iblMaps[3], d, lod);
    }
    return local.rgb + globalLight * (1.0 - local.a);
}
#else
layout(binding = 11) uniform sampler2D lampAtlas;
#endif

vec3 lanterns(vec3 world, vec3 n)
{
    float irradiance = 0.0;
    for (int i = 0; i < lampCount(); ++i)
    {
        vec3 delta = lamps[i].xyz - world;
        float d2 = dot(delta, delta);
        float falloff = max(0.0, 1.0 - d2 / lampRadius2(i));
        irradiance += max(0.0, dot(n, normalize(delta))) * falloff * falloff / (.4 + d2);
    }
    return vec3(4.0, 1.57, .41) * irradiance;
}

vec4 shadeLegacy(vec3 world, vec3 v, float lit, vec3 n, vec3 base, vec2 rm, vec3 emissive, vec2 flags)
{
    vec3 l = sun.xyz;
    vec3 h = normalize(l + v);
    float nl = max(0.0, dot(n, l));
    float nv = max(.001, dot(n, v));
    float nh = max(.0, dot(n, h));
    float vh = max(.0, dot(v, h));
    float rough = clamp(rm.x, .22, .97);
    vec3 f0 = mix(vec3(.04), base, rm.y);
    vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    float a2 = rough * rough * rough * rough;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float k = (rough + 1.0) * (rough + 1.0) * .125;
    vec3 spec = a2 * f / (4.0 * d * d * mix(nv, 1.0, k) * mix(nl, 1.0, k));
    vec3 diffuse = base * (1.0 - rm.y);
    vec3 light = vec3(2.55, 1.81, 1.02) * lit;
    float back = max(0.0, -dot(n, l)) * flags.x;
    vec3 direct = light * (((1.0 - f) * diffuse + spec) * nl + back * base * 1.2);
    vec3 ambient = mix(vec3(.32, .195, .118), vec3(.35, .50, .72), n.y * .5 + .5);
    vec3 reflection = sky(reflect(-v, n)) * (f0 + (1.0 - f0) * pow(1.0 - nv, 5.0));
    vec3 indirect = diffuse * (ambient + lanterns(world, n)) + reflection * mix(.65, .025, rough);
#ifndef CAPTURE_STREET
    // A single, static street probe is most useful on the windows and polished metal.
    vec3 r = reflect(-v, n);
    vec4 environment = textureLod(iblMaps[0], r, 0.0);
    vec3 reflected = mix(sky(r), environment.rgb, environment.a);
    float glass = flags.y * (.31 + .45 * pow(1.0 - nv, 3.0));
    indirect += reflected * (vec3(glass) + f0 * (1.0 - rough) * rm.y * .65);
#endif
    return vec4(direct + indirect + 6.0 * emissive * vec3(1, .71, .40), 1.0);
}

#include "BistroSun.glsl"

vec3 streetRadiance(vec3 r, float rough)
{
    vec3 environment = night() ? diffuseSky(r) : ambientSky(r);
#ifndef CAPTURE_STREET
    // Approximate the specular footprint with a box-filtered mip chain. The probe is
    // cleared to transparent black, so its filtered RGB already includes coverage.
    float lod = log2(1.0 + rough * rough * float(textureSize(iblMaps[0], 0).x) * .35);
    vec4 probe = textureLod(iblMaps[0], r, lod);
    environment = probe.rgb + environment * (1.0 - probe.a);
#endif
    return environment;
}

// Small pools of coloured light near the strings and warm spill from the
// front windows. These short-range emitters have no individual shadow maps.
vec3 accentLighting(vec3 world, vec3 n)
{
    const vec4 sources[] = vec4[](
        vec4(-1.85, 3.13, -1.05, 9.0), vec4(-1.25, 3.2, -7.18, 3.8),
        vec4(1.0, 3.2, -11.25, 3.8), vec4(7.42, 2.59, 4.62, 3.8),
        vec4(-2.66, 7.19, -7.67, 2.6), vec4(-1.07, 7.36, 2.01, 2.5),
        vec4(-4.03, 7.26, -3.13, 2.5), vec4(-2.99, 7.08, 3.16, 2.5),
        vec4(-.75, 6.86, 5.39, 2.5), vec4(-2.12, 6.9, -12.39, 2.5));
    const vec3 warm = vec3(4.4, 1.95, .76);
    const vec3 colors[] = vec3[](
        vec3(10, 4.8, 2.1), warm, warm, warm, vec3(1, .06, .02), vec3(.05, .72, .12),
        vec3(.05, .72, .12), vec3(.8, .68, .47), vec3(.8, .68, .47), vec3(.04, .16, 1));
    vec3 sum = vec3(0);
    for (int i = 0; i < sources.length(); ++i)
    {
        vec3 l = sources[i].xyz - world;
        float d2 = dot(l, l);
        float weight = 1.0 - d2 / (sources[i].w * sources[i].w);
        if (weight > 0.0)
            sum += colors[i] * weight * weight * max(0.0, dot(n, l)) * inversesqrt(max(d2, 1e-6)) / (.6 + d2);
    }
    return sum;
}

#ifdef GLTF_MATERIAL
layout(binding = 15) uniform sampler2D localDepth;

// Thin-sheet approximation. Tint the transmitted light with the linear albedo,
// attenuate it by optical thickness and leave room for diffuse reflection.
vec3 leafTransmission(vec3 base, float metal, float thickness)
{
    vec3 pigment = sqrt(clamp(base, 0.0, 1.0));
    vec3 absorption = vec3(.82, .46, 1.1) + .55 * (1.0 - pigment);
    vec3 tint = min(pigment, max(vec3(0), .96 - base));
    return settings.y * (1.0 - metal) * tint * exp(-absorption * thickness);
}

vec3 leafBacklight(vec3 transmitted, vec3 n, vec3 v, vec3 l)
{
    // Concentrate the broad diffuse lobe towards the light behind the leaf.
    float forward = max(0.0, -dot(v, l));
    float phase = .65 + 1.4 * pow(forward, 6.0);
    return transmitted * (max(0.0, -dot(n, l)) * phase / pi);
}

// InstancedScene packs enabled lights contiguously. A zero range ends the list.
vec3 localLighting(vec3 world, vec3 g, vec3 n, vec3 v, float nv, float alpha2, vec3 f0, vec3 diffuse,
                   vec3 transmitted)
{
    vec3 sum = vec3(0);
    bool thin = any(greaterThan(transmitted, vec3(0)));
    for (int i = 0; i < lamps.length(); i += 3)
    {
        vec4 source = lamps[i];
        if (source.w <= 0.0)
            break;

        vec3 delta = source.xyz - world;
        float d2 = dot(delta, delta);
        float radius2 = source.w * source.w;
        if (d2 >= radius2 || d2 < 1e-10 || (!thin && dot(n, delta) <= 0.0))
            continue;

        vec3 l = delta * inversesqrt(d2);
        vec3 incident;
        if (!localIrradiance(i, l, d2, radius2, incident))
            continue;
        if (localShadow.x > 0.0)
        {
            vec3 receiver = thin && dot(g, l) < 0.0 ? -g : g;
            float lit = lampVisibility(localDepth, i / 3, -delta, receiver, true);
            incident *= mix(1.0, lit, localShadow.x);
        }
        vec3 response = directBRDF(n, v, l, nv, alpha2, f0, diffuse);
        if (thin)
            response += leafBacklight(transmitted, n, v, l);
        sum += incident * response;
    }
    return sum;
}
#endif

vec4 shadeBistro(vec3 world, vec3 g, vec3 v, float lit, vec3 n, vec3 base, vec2 rm,
                 vec3 emissive, vec2 flags, float ao)
{
    if (!usePBR())
        return shadeLegacy(world, v, lit, n, base, rm, emissive, flags);

    float nv = clamp(dot(n, v), .001, 1.0);
    float rough = clamp(rm.x, .1, 1.0);
    float alpha = rough * rough;
    vec3 f0 = materialF0(base, rm.y, flags.y);
    vec3 diffuse = base * (1.0 - rm.y);

    // With contact shadows the scene depth is ready only after rasterization.
    // Carry raster visibility to the sun pass and shade all other lights here.
    bool delaySun = sun.w < 0.0;
#ifdef GLTF_MATERIAL
    vec3 transmitted = flags.x > 0.0 ? leafTransmission(base, rm.y, flags.x) : vec3(0);
    vec3 backlight = leafBacklight(transmitted, n, v, sun.xyz);
    vec3 direct = sunlight(world, n, v, nv, alpha * alpha, f0, diffuse, backlight, lit);
#ifndef PLANAR_CAPTURE
    if (terrainWater.y > 0.0 && waterLight.y > 0.0 && world.y < terrainWater.x)
        direct *= exp(-waterExtinction() * ((terrainWater.x - world.y) / -lakeBeam().y));
#endif
#ifdef GLTF_CONTACT
    // Trace contact shadows from the illuminated side without flipping the stored normals.
    directSun = vec4(direct, float(flags.x > 0.0 && dot(g, sun.xyz) < 0.0));
#endif
    direct += localLighting(world, g, n, v, nv, alpha * alpha, f0, diffuse, transmitted);
#else
    vec3 direct = delaySun ? vec3(0) : sunlight(world, n, v, nv, alpha * alpha, f0, diffuse, flags.x, lit);
    for (int i = 0; i < lampCount(); ++i)
    {
        vec3 delta = lamps[i].xyz - world;
        float d2 = dot(delta, delta);
        if (d2 >= lampRadius2(i))
            continue;
        vec3 l = delta * inversesqrt(max(d2, 1e-6));
        vec3 light = lampColor * lampAttenuation(i, d2);
#ifndef GLTF_IBL
        if (localShadow.x > 0.0)
            light *= lampVisibility(lampAtlas, i, -delta, max(0.0, dot(g, l)), true);
#endif
        direct += light * directBRDF(n, v, l, nv, alpha * alpha, f0, diffuse);
    }

    // These lights are placed in the Bistro street's coordinate system.
    if (night() && world.y < 10.0)
        direct += diffuse * accentLighting(world, n) / pi;
#endif

    vec3 r = reflect(-v, n);
    vec3 ambient, reflection, response;
#if !defined(CAPTURE_STREET) || defined(GLTF_IBL)
    if (positionStep.w > 0.0)
    {
        response = specularResponse(brdfLut, f0, nv, rough);
        float intensity = positionStep.w;
        float lod = rough * float(textureQueryLevels(iblMaps[1]) - 1);
#ifdef GLTF_IBL
        ambient = intensity * textureLod(iblMaps[0], environmentDirection(n), 0.0).rgb;
        reflection = intensity * textureLod(iblMaps[1], environmentDirection(r), lod).rgb;
        reflection = localReflection(world, r, lod, reflection);
#else
        ambient = intensity * textureLod(iblMaps[0], n, 0.0).rgb;
        reflection = intensity * streetReflection(world, r, lod);
#endif
    }
    else
#endif
    {
        // Bootstrap the captured street with the original analytic PBR lighting.
        ambient = diffuseSky(n);
        response = environmentBRDF(f0, rough, nv);
        reflection = streetRadiance(r, rough);
    }
#ifdef WATER_OPTICS
    if ((gltf.flags.y & 128u) != 0u)
        reflection = waterReflection(r, reflection);
#endif
    vec3 diffuseLight = (1.0 - response) * diffuse * ambient;
#ifdef GLTF_MATERIAL
    if (flags.x > 0.0)
    {
        vec3 rear = diffuseSky(-n);
#ifdef GLTF_IBL
        if (positionStep.w > 0.0)
            rear = positionStep.w * textureLod(iblMaps[0], environmentDirection(-n), 0.0).rgb;
#endif
        diffuseLight += transmitted * rear;
    }
#endif
    vec3 indirect = diffuseLight + response * reflection;
#ifdef GLTF_MATERIAL
#ifdef GLTF_SSR
    // Reuse the forward MRT layout. Keep the actual specular term including
    // material AO and box projection so a screen hit replaces it exactly once.
    baseRoughness = vec4(sqrt(max(response * ao, vec3(0))), rough);
    emissionMetal = vec4(response * ao * reflection, 1.0);
#endif
#ifdef GLTF_GTAO
    // Keep material occlusion in this term. The screen-space pass subtracts
    // only its obscured fraction, preserving direct light, emission and specular.
    diffuseIndirect = vec4(diffuseLight * ao, 0.0);
#endif
    indirect *= ao;
    return vec4(direct + indirect + emissive, 1.0);
#else
    return vec4(direct + indirect + 6.0 * emissive, delaySun ? lit : 1.0);
#endif
}
