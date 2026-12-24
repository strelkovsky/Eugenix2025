#ifdef SSR_ADAPTIVE
layout(binding = 11) uniform sampler2D rawSSR;
#endif

// Input: local statistics of the signed SSR correction, not the composite HDR image.
// Row-major FP16 matrices [16,16] and [1,16]. Last input is the bias feature.
#if defined(SSR_NV) || defined(SSR_SCALAR)
layout(std430, binding = 1) readonly buffer SSRWeights { uint weightsFP16[]; };

float ssrAmount(float features[16])
{
#ifdef SSR_NV
    coopvecNV<float16_t, 16> x;
    coopvecNV<float16_t, 16> hidden;
    coopvecNV<float16_t, 1> y;
    for (int i = 0; i < 16; ++i)
        x[i] = float16_t(features[i]);
    coopVecMatMulNV(hidden, x, gl_ComponentTypeFloat16NV, weightsFP16, 0,
                    gl_ComponentTypeFloat16NV, 16, 16, gl_CooperativeVectorMatrixLayoutRowMajorNV, false, 32);
    for (int i = 0; i < 16; ++i)
        hidden[i] = max(hidden[i], float16_t(0));
    coopVecMatMulNV(y, hidden, gl_ComponentTypeFloat16NV, weightsFP16, 512,
                    gl_ComponentTypeFloat16NV, 1, 16, gl_CooperativeVectorMatrixLayoutRowMajorNV, false, 32);
    float score = float(y[0]);
#else
    float score = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        float h = 0.0;
        for (int k = 0; k < 8; ++k)
            h += dot(vec2(features[k * 2], features[k * 2 + 1]), unpackHalf2x16(weightsFP16[i * 8 + k]));
        score += max(0.0, h) * unpackHalf2x16(weightsFP16[128 + i / 2])[i & 1];
    }
#endif
    return 1.0 / (1.0 + exp(-clamp(score, -12.0, 12.0)));
}
#endif

#ifdef SSR_CAPTURE
layout(binding = 10) uniform sampler2D referenceSSR;
layout(std430, binding = 2) buffer SSRRecords
{
    uint recordCount;
    vec4 samples[];
};

void collectSSR(ivec2 pixel, float features[16], vec4 raw, vec4 classic, vec3 temporal, vec3 prediction)
{
    // One in 32 eligible receivers, distributed over the entire image.
    uint key = uint(pixel.x) * 1664525u + uint(pixel.y) * 1013904223u;
    if (((key ^ (key >> 16)) & 31u) != 0u || gl_HelperInvocation)
        return;
    uint row = atomicAdd(recordCount, 1u);
    if (row >= samples.length() / 9)
        return;
    uint base = row * 9;
    for (int i = 0; i < 4; ++i)
        samples[base + i] = vec4(features[4*i], features[4*i+1], features[4*i+2], features[4*i+3]);
    samples[base + 4] = raw;
    samples[base + 5] = classic;
    samples[base + 6] = texelFetch(referenceSSR, pixel, 0);
    samples[base + 7] = vec4(prediction, pixel.x);
    samples[base + 8] = vec4(temporal, pixel.y);
}
#endif
