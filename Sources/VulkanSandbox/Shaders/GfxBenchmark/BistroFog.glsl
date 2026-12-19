// The atmosphere and composite passes share the same exponential height profile.
// settings.z scales extinction at street level. material.zw = height falloff, anisotropy.
const float fogRange = 60.0;
const float inverseSphere = 1.0 / (4.0 * 3.14159265);

float extinction(float height)
{
    return .012 * settings.z * exp(-material.z * max(0.0, height));
}

// Average of exp(-x) over the interval [0, x]. Avoid cancellation near the horizon.
float meanDensity(float x)
{
    return abs(x) < .001 ? 1.0 - .5 * x : (1.0 - exp(-x)) / x;
}

float opticalDepth(vec3 dir, float distanceToEye)
{
    float h = max(eye.y, 0.0);
    float endHeight = max(eye.y + dir.y * distanceToEye, 0.0);
    // Evaluate from the denser endpoint to avoid exp overflow for a high camera.
    return distanceToEye * extinction(min(h, endHeight)) * meanDensity(material.z * abs(endHeight - h));
}

// Henyey-Greenstein. Directions point away from the sample to the light and
// from the camera to the sample, so positive g favours looking into the light.
float phaseHG(float cosine, float g)
{
    float d = 1.0 + g * g - 2.0 * g * clamp(cosine, -1.0, 1.0);
    return inverseSphere * (1.0 - g * g) / (d * sqrt(d));
}

// The sky uses the far-plane depth sentinel. Only those rays extend beyond
// geometry to the underside of the deck, never through an opaque receiver.
float shaftPath(vec3 dir, float distanceToEye, float depth)
{
    float end = depth >= 1.0 ? 1150.0 : distanceToEye;
    if (dir.y > 0.0 && clouds.x > 0.0)
        end = min(end, max(0.0, cloudBase - eye.y) / dir.y);
    return max(0.0, end - fogRange);
}

float shaftOpticalDepth(float path)
{
    // A dilute aerosol layer above and beyond the dense street fog.
    return .00032 * settings.z * path * shafts.x;
}
