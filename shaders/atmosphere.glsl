#ifndef ATMOSPHERE_GLSL
#define ATMOSPHERE_GLSL
const float atmospherePi = 3.141592653589793;
struct AtmosphereSample { vec3 transmittance; vec3 radiance; };
vec2 atmosphereSphere(vec3 origin, vec3 direction, float radius) {
    float b = dot(origin, direction);
    float d = b*b - dot(origin, origin) + radius*radius;
    if (d < 0.0) return vec2(-1.0);
    float r = sqrt(d);
    return vec2(-b-r, -b+r);
}
float atmosphereOuterRadius() { return 1.0 + max(env.physical.z, 0.01) / environmentRadiusKm(); }
vec3 atmosphereDensity(vec3 position) {
    float h = max((length(position) - 1.0) * environmentRadiusKm(), 0.0);
    float ozone = max(0.0, 1.0 - abs(h - 25.0) / 15.0);
    return vec3(exp(-h / max(env.scattering.x, 0.01)),
                exp(-h / max(env.scattering.y, 0.01)), ozone);
}
vec3 atmosphereExtinction(vec3 density) {
    return vec3(.0058, .0135, .0331) * max(shape.atmosphere.y, 0.0) * density.x +
           vec3(.0044) * max(shape.atmosphere.z, 0.0) * density.y +
           vec3(.00065, .00188, .000085) * max(env.scattering.w, 0.0) * density.z;
}
vec3 atmosphereSunTransmittance(vec3 position, vec3 light) {
    vec2 ground = atmosphereSphere(position, light, 1.0);
    if (ground.x > 0.000001 || (length(position) <= 1.000001 && dot(position, light) < 0.0)) return vec3(0.0);
    float distanceToTop = max(atmosphereSphere(position, light, atmosphereOuterRadius()).y, 0.0);
    float tangent = clamp(-dot(position, light), 0.0, distanceToTop);
    int beforeSteps = tangent <= 0.000001 ? 0 : (tangent >= distanceToTop - 0.000001 ? 8 : 4);
    int afterSteps = 8 - beforeSteps;
    vec3 depth = vec3(0.0);
    for (int i = 0; i < 8; ++i) {
        float a, b;
        if (i < beforeSteps) {
            float u = float(i) / float(beforeSteps), v = float(i + 1) / float(beforeSteps);
            a = tangent * (1.0 - (1.0-u)*(1.0-u));
            b = tangent * (1.0 - (1.0-v)*(1.0-v));
        } else {
            float u = float(i - beforeSteps) / float(afterSteps), v = float(i + 1 - beforeSteps) / float(afterSteps);
            a = tangent + (distanceToTop-tangent) * u*u;
            b = tangent + (distanceToTop-tangent) * v*v;
        }
        depth += atmosphereExtinction(atmosphereDensity(position + light * ((a+b)*.5))) * ((b-a) * environmentRadiusKm());
    }
    return exp(-depth);
}
vec3 environmentSurfaceSunTransmittance(vec3 positionNormalized, vec3 light) {
    if (shape.atmosphereDetail.w <= 0.0) return vec3(1.0);
    return atmosphereSunTransmittance(positionNormalized, normalize(light));
}
vec3 atmosphereSourceWithSun(vec3 ray, vec3 light, vec3 density, vec3 sun) {
    float mu = dot(ray, light);
    float rayPhase = 3.0 / (16.0 * atmospherePi) * (1.0 + mu*mu);
    float g = clamp(shape.atmosphere.w, -.95, .95);
    float miePhase = (1.0 - g*g) / (4.0 * atmospherePi * pow(max(1.0 + g*g - 2.0*g*mu, .001), 1.5));
    float multiple = clamp(env.scattering.z, 0.0, 4.0) * .025;
    vec3 rayleigh = vec3(.0058, .0135, .0331) * max(shape.atmosphere.y, 0.0) * density.x;
    vec3 mie = vec3(.0036) * max(shape.atmosphere.z, 0.0) * density.y;
    return sun * (rayleigh * (rayPhase + multiple) + mie * (miePhase + multiple)) * max(shape.atmosphereDetail.z, 0.0);
}
vec3 atmosphereSource(vec3 position, vec3 ray, vec3 light, vec3 density) {
    return atmosphereSourceWithSun(ray, light, density, atmosphereSunTransmittance(position, light));
}
AtmosphereSample sampleAtmosphere(vec3 origin, vec3 ray, float maxDistance) {
    AtmosphereSample result = AtmosphereSample(vec3(1.0), vec3(0.0));
    vec2 bounds = atmosphereSphere(origin, ray, atmosphereOuterRadius());
    float start = max(bounds.x, 0.0), end = min(bounds.y, maxDistance);
    vec2 ground = atmosphereSphere(origin, ray, 1.0);
    if (ground.x > 0.000001) end = min(end, ground.x);
    if (end <= start) return result;
    const int steps = 24;
    float ds = (end - start) / float(steps), km = ds * environmentRadiusKm();
    vec3 light = normalize(params.light.xyz);
    vec3 sunDepth[4];
    for (int i = 0; i < 4; ++i) {
        vec3 p = origin + ray * (start + (float(i) + .5) * (end-start) * .25);
        sunDepth[i] = -log(max(atmosphereSunTransmittance(p, light), vec3(.000001)));
    }
    for (int i = 0; i < steps; ++i) {
        vec3 p = origin + ray * (start + (float(i) + .5) * ds);
        vec3 density = atmosphereDensity(p);
        vec3 extinction = atmosphereExtinction(density);
        vec3 trans = exp(-extinction * km);
        vec3 integral = (vec3(1.0) - trans) / max(extinction, vec3(.000001));
        float anchor = clamp((float(i) + .5) * (4.0 / float(steps)) - .5, 0.0, 3.0);
        int first = int(floor(anchor)), second = min(first + 1, 3);
        vec3 sun = exp(-mix(sunDepth[first], sunDepth[second], anchor - float(first)));
        vec2 groundLight = atmosphereSphere(p, light, 1.0);
        if (groundLight.x > .000001 || (length(p) <= 1.000001 && dot(p, light) < 0.0)) sun = vec3(0.0);
        result.radiance += result.transmittance * atmosphereSourceWithSun(ray, light, density, sun) * integral;
        result.transmittance *= trans;
    }
    return result;
}
#endif
