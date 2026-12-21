float climateHash(vec3 p) {
    uvec3 n = uvec3(ivec3(p));
    uint h = n.x * 0x8da6b343u ^ n.y * 0xd8163841u ^ n.z * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777215.0);
}

float climateNoise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(climateHash(i), climateHash(i + vec3(1, 0, 0)), f.x),
                   mix(climateHash(i + vec3(0, 1, 0)), climateHash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(climateHash(i + vec3(0, 0, 1)), climateHash(i + vec3(1, 0, 1)), f.x),
                   mix(climateHash(i + vec3(0, 1, 1)), climateHash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

vec3 biomeColor(vec3 radial, vec3 normal, float elevation) {
    float latitude = abs(asin(clamp(radial.y, -1.0, 1.0))) / 1.57079632679;
    float altitude = max(elevation, 0.0) * params.terrain.y;
    vec3 seed = vec3(params.terrain.w * 17.31, 11.3, 27.1);
    float regional = climateNoise(radial * shape.climate.w + seed);
    float temperature = clamp(cos(latitude * 1.57079632679) + shape.climate.x -
                              altitude / env.physical.y * shape.climate.z / 50.0 +
                              0.10 * (regional - 0.5), 0.0, 1.0);
    float moisture = clamp(0.48 + shape.climate.y +
                           0.23 * cos(latitude * 9.42477796077) +
                           0.65 * (climateNoise(radial * shape.climate.w + seed + vec3(41.7)) - 0.5) -
                           0.10 * altitude / max(params.terrain.y, 1.0), 0.0, 1.0);
    vec3 arid = mix(vec3(.38, .38, .24), vec3(.64, .47, .24), smoothstep(.35, .70, temperature));
    vec3 grass = mix(vec3(.34, .36, .25), vec3(.22, .34, .12), smoothstep(.20, .50, temperature));
    vec3 forest = mix(vec3(.08, .20, .15), vec3(.045, .25, .095), smoothstep(.45, .80, temperature));
    vec3 vegetation = mix(grass, forest, smoothstep(.48, .78, moisture));
    vec3 color = mix(arid, vegetation, smoothstep(.22, .48, moisture));
    float upright = clamp(dot(radial, normal), 0.0, 1.0);
    float rock = 1.0 - smoothstep(shape.biomes.z - .10, shape.biomes.z + .05, upright);
    color = mix(color, vec3(.33, .30, .26), rock);
    float snow = 1.0 - smoothstep(shape.biomes.y - .05, shape.biomes.y + .05, temperature);
    color = mix(color, vec3(.89, .92, .93), snow * smoothstep(.40, .80, upright));
    if (shape.ocean.y > 0.5 && elevation >= 0.0)
        color = mix(vec3(.66, .58, .38), color,
                    smoothstep(0.0, shape.biomes.w, altitude));
    return color;
}

vec2 waveSlope(vec2 uv, vec2 dx, vec2 dy, vec2 scroll0, vec2 scroll1) {
    const mat2 rotation = mat2(.8, -.6, .6, .8);
    vec3 a = textureGrad(waterNormalMap, uv + scroll0, dx, dy).xyz * 2.0 - 1.0;
    vec3 b = textureGrad(waterNormalMap, rotation * uv * .73 + scroll1,
                         rotation * dx * .73, rotation * dy * .73).xyz * 2.0 - 1.0;
    return 0.6 * a.xy / max(a.z, .2) + 0.4 * transpose(rotation) * b.xy / max(b.z, .2);
}

vec3 scrollingWaterNormal(vec3 radial, vec3 p, vec3 dx, vec3 dy, float visibility) {
    float time = shape.water.z * shape.water.w;
    vec3 scroll0 = time * vec3(.031, .023, .017);
    vec3 scroll1 = time * vec3(-.019, .027, -.013) + vec3(.37);
    vec3 weights = pow(abs(radial), vec3(4.0));
    weights /= max(dot(weights, vec3(1.0)), .0001);
    vec2 x = waveSlope(p.yz, dx.yz, dy.yz, scroll0.yz, scroll1.yz);
    vec2 y = waveSlope(p.xz, dx.xz, dy.xz, scroll0.xz, scroll1.xz);
    vec2 z = waveSlope(p.xy, dx.xy, dy.xy, scroll0.xy, scroll1.xy);
    vec3 slope = weights.x * vec3(0, x) + weights.y * vec3(y.x, 0, y.y) + weights.z * vec3(z, 0);
    slope -= radial * dot(slope, radial);
    return normalize(radial + shape.water.y * visibility * slope);
}

float waterHighlight(vec3 normal, vec3 light, vec3 view, vec3 halfVector, float roughness) {
    float nv = max(dot(normal, view), .001), nl = max(dot(normal, light), 0.0);
    float nh = max(dot(normal, halfVector), 0.0), vh = max(dot(view, halfVector), 0.0);
    float alpha = roughness * roughness, a2 = alpha * alpha;
    float denominator = nh * nh * (a2 - 1.0) + 1.0;
    float distribution = a2 / max(3.14159265359 * denominator * denominator, 1e-8);
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float geometry = nv / (nv * (1.0 - k) + k) * nl / (nl * (1.0 - k) + k);
    float fresnel = .02 + .98 * pow(1.0 - vh, 5.0);
    return distribution * geometry * fresnel / (4.0 * nv);
}
