#ifndef CLOUDS_GLSL
#define CLOUDS_GLSL

bool cloudLayerEnabled(int i) {
    int selected = int(round(env.debug.y));
    return env.clouds.x > .5 && env.clouds.y > 0.0 && env.cloudMotion[i].w > .5 && env.cloudLayers[i].y > env.cloudLayers[i].x &&
           env.cloudLayers[i].z > 0.0 && env.cloudLayers[i].w > 0.0 && (selected < 0 || selected == i);
}
float cloudCoverageThreshold(int i) {
    return mix(.75, .40, sqrt(clamp(env.cloudLayers[i].z, 0.0, 1.0))) + (i < 2 ? .015 : 0.0);
}
vec4 cloudWeather(vec3 position, float footprintKm) {
    vec4 motion = env.cloudMotion[0];
    vec3 wind = vec3(cos(motion.x), 0.0, sin(motion.x)) * motion.y * env.cloudQuality.w * env.debug.w;
    vec3 km = position * environmentRadiusKm() + wind + vec3(env.debug.z * 17.17, env.debug.z * 31.7, env.debug.z * 7.13);
    float lod = clamp(log2(max(footprintKm / 5000.0 * 64.0, 1.0)), 0.0, 6.0);
    return textureLod(cloudNoiseMap, km / 5000.0, lod);
}
float cloudWeatherScore(int i, vec4 weather) {
    if (i == 0 || i == 1 || i == 3) {
        float distanceFromFront = abs(weather.r - .50 + .35 * (weather.g - .53) + .18 * (weather.a - .5));
        float front = 1.0 - smoothstep(0.0, .20, distanceFromFront);
        return mix(.40, .74, front);
    }
    if (i == 2) return .35 * weather.g + .65 * weather.r;
    if (i == 4) return .40 * weather.g + .60 * weather.a;
    if (i == 5) return .70 * weather.r + .30 * weather.a;
    if (i == 6) return .35 * weather.g + .35 * weather.b + .30 * weather.r;
    return .55 * weather.r + .45 * weather.b;
}
float cloudLayerDensity(int i, vec3 position, float footprintKm, vec4 weather) {
    if (!cloudLayerEnabled(i)) return 0.0;
    vec4 layer = env.cloudLayers[i], motion = env.cloudMotion[i];
    float altitude = (length(position) - 1.0) * environmentRadiusKm();
    float h = (altitude - layer.x) / max(layer.y - layer.x, .001);
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float threshold = cloudCoverageThreshold(i);
    float organization = smoothstep(threshold, threshold + .10, cloudWeatherScore(i, weather));
    if (organization <= 0.0) return 0.0;
    float scale = max(motion.z * 2.5, .25);
    vec3 wind = vec3(cos(motion.x), 0.0, sin(motion.x)) * motion.y * env.cloudQuality.w * env.debug.w;
    vec3 km = position * environmentRadiusKm() + wind + vec3(env.debug.z * 17.17, env.debug.z * 31.7, env.debug.z * 7.13);
    float lod = clamp(log2(max(footprintKm / scale * 64.0, 1.0)), 0.0, 6.0);
    vec3 coordinates = km / scale + normalize(position) * (h * .45);
    if (i == 0) coordinates.x *= .22;
    vec4 n = textureLod(cloudNoiseMap, coordinates, lod);
    float localTop = mix(.65, 1.0, smoothstep(.32, .72, .6 * n.r + .4 * weather.g));
    h /= localTop;
    if (h >= 1.0) return 0.0;
    float profile;
    float structure;
    if (i == 0) { // cirrus: thin streaks
        profile = smoothstep(0.0, .28, h) * (1.0 - smoothstep(.55, 1.0, h));
        structure = smoothstep(.36, .70, n.r * .55 + n.a * .45);
    } else if (i == 1) { // cirrostratus: translucent veil
        profile = smoothstep(0.0, .2, h) * (1.0 - smoothstep(.8, 1.0, h)) * .42;
        structure = mix(.55, 1.0, n.r);
    } else if (i == 2) { // altocumulus: cells
        profile = smoothstep(0.0, .25, h) * (1.0 - smoothstep(.65, 1.0, h));
        structure = smoothstep(.39, .70, n.g * .55 + n.b * .45);
    } else if (i == 3) { // altostratus: broad sheet
        profile = smoothstep(0.0, .14, h) * (1.0 - smoothstep(.85, 1.0, h)) * .7;
        structure = mix(.4, .8, n.r);
    } else if (i == 4) { // stratocumulus: low connected rolls
        profile = smoothstep(0.0, .15, h) * (1.0 - smoothstep(.65, 1.0, h));
        structure = smoothstep(.38, .68, n.r * .35 + n.g * .65);
    } else if (i == 5) { // stratus: flat, continuous deck
        profile = smoothstep(0.0, .1, h) * (1.0 - smoothstep(.8, 1.0, h));
        structure = mix(.4, .8, n.r);
    } else if (i == 6) { // cumulus: rounded puffs
        profile = smoothstep(0.0, .12, h) * (1.0 - smoothstep(.55, 1.0, h));
        structure = smoothstep(.36 + h*.08, .70 + h*.08, n.r * .3 + n.g * .7);
    } else { // cumulonimbus: towers and spreading anvil
        float tower = smoothstep(.25, .65, n.r * .45 + n.g * .55);
        float anvil = smoothstep(.65, .88, h) * (1.0 - smoothstep(.93, 1.0, h));
        profile = smoothstep(0.0, .08, h) * (1.0 - smoothstep(.9, 1.0, h));
        structure = mix(tower, max(tower, n.r * .8), anvil);
    }
    float erosion = clamp(env.cloudQuality.z, 0.0, 1.0) * (1.0 - n.a) * .28;
    float sheetFactor = i < 2 ? .4 : (i == 3 || i == 5 ? .65 : 1.0);
    return max(structure - erosion, 0.0) * profile * organization * layer.w * max(env.clouds.y, 0.0) * sheetFactor;
}
float cloudDensity(vec3 position, float footprintKm, float minimumWeather) {
    vec4 weather = cloudWeather(position, footprintKm);
    float front = cloudWeatherScore(0, weather);
    float maximum = max(front, max(max(weather.r, weather.g), max(weather.b, weather.a)));
    if (maximum <= minimumWeather) return 0.0;
    float d = 0.0;
    for (int i = 0; i < 8; ++i) d += cloudLayerDensity(i, position, footprintKm, weather);
    return d;
}
void cloudInsertLightInterval(inout vec2 intervals[16], inout int count, float a, float b) {
    if (b <= a || count >= 16) return;
    int j = count;
    while (j > 0 && intervals[j-1].x > a) {
        intervals[j] = intervals[j-1];
        --j;
    }
    intervals[j] = vec2(a, b);
    ++count;
}
float cloudLightTransmittance(vec3 position, vec3 light, float footprintKm) {
    vec2 ground = atmosphereSphere(position, light, 1.0);
    if (ground.x > .000001 || (length(position) <= 1.000001 && dot(position, light) < 0.0)) return 0.0;
    vec2 intervals[16];
    int count = 0;
    float minimumWeather = 1.0;
    for (int i = 0; i < 8; ++i) {
        if (!cloudLayerEnabled(i)) continue;
        minimumWeather = min(minimumWeather, cloudCoverageThreshold(i));
        float inner = 1.0 + max(env.cloudLayers[i].x, 0.0) / environmentRadiusKm();
        float outer = 1.0 + max(env.cloudLayers[i].y, 0.0) / environmentRadiusKm();
        vec2 o = atmosphereSphere(position, light, outer);
        float a = max(o.x, 0.0), b = o.y;
        if (b <= a) continue;
        vec2 n = atmosphereSphere(position, light, inner);
        if (n.y <= a || n.x >= b || n.y < 0.0) {
            cloudInsertLightInterval(intervals, count, a, b);
        } else {
            cloudInsertLightInterval(intervals, count, a, min(b, n.x));
            cloudInsertLightInterval(intervals, count, max(a, n.y), b);
        }
    }
    if (count == 0) return 1.0;
    int merged = 0;
    for (int i = 1; i < count; ++i) {
        if (intervals[i].x <= intervals[merged].y)
            intervals[merged].y = max(intervals[merged].y, intervals[i].y);
        else intervals[++merged] = intervals[i];
    }
    float totalLength = 0.0;
    for (int i = 0; i <= merged; ++i) totalLength += intervals[i].y - intervals[i].x;
    float tau = 0.0;
    int budget = clamp(int(env.cloudQuality.y + .5), 1, 8);
    for (int i = 0; i <= merged; ++i) {
        float distance = intervals[i].y - intervals[i].x;
        int steps = clamp(int(ceil(float(budget) * distance / max(totalLength, .000001))), 1, 8);
        for (int j = 0; j < 8; ++j) {
            if (j >= steps) break;
            float u = float(j) / float(steps), v = float(j+1) / float(steps);
            float a = intervals[i].x + distance * u*u;
            float b = intervals[i].x + distance * v*v;
            float km = (b-a) * environmentRadiusKm();
            vec3 p = position + light * ((a+b)*.5);
            tau += cloudDensity(p, max(km, footprintKm), minimumWeather) * km;
            if (tau > 12.0) return exp(-tau);
        }
    }
    return exp(-tau);
}
float cloudSurfaceShadow(vec3 positionNormalized, vec3 light, float footprintKm) {
    if (env.clouds.x <= .5 || dot(positionNormalized, light) <= 0.0) return 1.0;
    light = normalize(light);
    float incidence = max(dot(normalize(positionNormalized), light), .05);
    return mix(1.0, cloudLightTransmittance(positionNormalized, light, footprintKm / incidence), clamp(env.clouds.w, 0.0, 1.0));
}
float cloudSurfaceShadow(vec3 positionNormalized, vec3 light) {
    float footprintKm = max(length(dFdx(positionNormalized)), length(dFdy(positionNormalized))) * environmentRadiusKm();
    return cloudSurfaceShadow(positionNormalized, light, footprintKm);
}
float cloudPhase(float mu) {
    float g = clamp(env.clouds.z, -.9, .9);
    return (1.0-g*g) / (4.0*atmospherePi*pow(max(1.0+g*g-2.0*g*mu, .001), 1.5));
}
void cloudAddBoundary(inout float points[36], inout int count, float t, float end) {
    if (t > 0.0 && t < end && count < 36) points[count++] = t;
}
AtmosphereSample sampleEnvironment(vec3 originNormalized, vec3 ray, float maxDistanceNormalized,
                                   vec3 rayDx, vec3 rayDy) {
    vec3 cameraNormalized = originNormalized;
    ray = normalize(ray);
    bool airEnabled = shape.atmosphereDetail.w > 0.0;
    bool cloudsEnabled = env.clouds.x > .5 && env.clouds.y > 0.0;
    if (!airEnabled && !cloudsEnabled) return AtmosphereSample(vec3(1.0), vec3(0.0));
    float end = max(maxDistanceNormalized, 0.0);
    vec2 ground = atmosphereSphere(cameraNormalized, ray, 1.0);
    if (ground.x > .000001) end = min(end, ground.x);
    float points[36];
    int count = 2;
    float minimumWeather = 1.0;
    points[0] = 0.0; points[1] = end;
    if (airEnabled) {
        vec2 a = atmosphereSphere(cameraNormalized, ray, atmosphereOuterRadius());
        cloudAddBoundary(points, count, a.x, end); cloudAddBoundary(points, count, a.y, end);
    }
    if (cloudsEnabled) for (int i = 0; i < 8; ++i) {
        if (!cloudLayerEnabled(i)) continue;
        minimumWeather = min(minimumWeather, cloudCoverageThreshold(i));
        vec2 a = atmosphereSphere(cameraNormalized, ray, 1.0 + max(env.cloudLayers[i].x, 0.0) / environmentRadiusKm());
        vec2 b = atmosphereSphere(cameraNormalized, ray, 1.0 + max(env.cloudLayers[i].y, 0.0) / environmentRadiusKm());
        cloudAddBoundary(points, count, a.x, end); cloudAddBoundary(points, count, a.y, end);
        cloudAddBoundary(points, count, b.x, end); cloudAddBoundary(points, count, b.y, end);
    }
    for (int i = 1; i < count; ++i) {
        float v = points[i]; int j = i;
        while (j > 0 && points[j-1] > v) { points[j] = points[j-1]; --j; }
        points[j] = v;
    }
    uvec2 cloudBits = uvec2(0), airBits = uvec2(0);
    float cloudLength = 0.0, clearAirLength = 0.0;
    int cloudSegments = 0, clearAirSegments = 0;
    for (int k = 0; k < count-1; ++k) {
        float mid = (points[k] + points[k+1]) * .5;
        float h = (length(cameraNormalized + ray * mid)-1.0)*environmentRadiusKm();
        bool occupied = false;
        for (int i = 0; i < 8; ++i) if (cloudLayerEnabled(i) && h > env.cloudLayers[i].x && h < env.cloudLayers[i].y) occupied = true;
        bool inAir = airEnabled && h >= 0.0 && h < env.physical.z;
        float segmentLength = points[k+1] - points[k];
        if (segmentLength <= 0.0) continue;
        int word = k / 32;
        uint bit = 1u << uint(k % 32);
        if (inAir) airBits[word] |= bit;
        if (occupied) {
            cloudBits[word] |= bit;
            cloudLength += segmentLength;
            ++cloudSegments;
        } else if (inAir) {
            clearAirLength += segmentLength;
            ++clearAirSegments;
        }
    }
    float environmentLength = cloudLength + clearAirLength;
    if (environmentLength <= 0.0) return AtmosphereSample(vec3(1.0), vec3(0.0));
    int budget = clamp(int(env.cloudQuality.x + .5), 1, 64);
    int airBudget = cloudSegments == 0 ? min(budget, 24) :
                    (clearAirSegments == 0 ? 0 : min(16, max(1, budget / 3)));
    int cloudBudget = cloudSegments == 0 ? 0 : budget - airBudget;
    int cloudBase = cloudSegments > 0 && cloudSegments <= cloudBudget ? 1 : 0;
    int airBase = clearAirSegments > 0 && clearAirSegments <= airBudget ? 1 : 0;
    int cloudExtra = cloudBudget - cloudBase * cloudSegments;
    int airExtra = airBudget - airBase * clearAirSegments;
    float sunAnchor[4], cloudAnchor[4];
    vec3 sunDepth[4];
    float shadowDepth[4];
    for (int i = 0; i < 4; ++i) {
        sunAnchor[i] = 0.0;
        cloudAnchor[i] = 0.0;
        sunDepth[i] = vec3(-1.0);
        shadowDepth[i] = -1.0;
    }
    int nextSun = 0, nextCloud = 0;
    float environmentCursor = 0.0, cloudCursor = 0.0;
    for (int k = 0; k < count-1; ++k) {
        int word = k / 32;
        uint bit = 1u << uint(k % 32);
        bool occupied = (cloudBits[word] & bit) != 0u;
        bool inAir = (airBits[word] & bit) != 0u;
        if (!occupied && !inAir) continue;
        float lengthSegment = points[k+1] - points[k];
        while (nextSun < 4 && (float(nextSun) + .5) * .25 * environmentLength <= environmentCursor + lengthSegment) {
            float target = (float(nextSun) + .5) * .25 * environmentLength;
            sunAnchor[nextSun++] = points[k] + target - environmentCursor;
        }
        if (occupied) {
            while (nextCloud < 4 && (float(nextCloud) + .5) * .25 * cloudLength <= cloudCursor + lengthSegment) {
                float target = (float(nextCloud) + .5) * .25 * cloudLength;
                cloudAnchor[nextCloud++] = points[k] + target - cloudCursor;
            }
            cloudCursor += lengthSegment;
        }
        environmentCursor += lengthSegment;
    }
    vec3 transmittance = vec3(1.0), radiance = vec3(0.0), airRadiance = vec3(0.0), layerColors = vec3(0.0);
    float densityIntegral = 0.0;
    vec3 light = normalize(params.light.xyz);
    int debugMode = int(env.debug.x + .5);
    float rayDifferential = max(length(rayDx), length(rayDy));
    float phase = cloudPhase(dot(ray, light));
    environmentCursor = 0.0;
    cloudCursor = 0.0;
    float clearAirCursor = 0.0;
    for (int k = 0; k < count-1; ++k) {
        if (debugMode == 0 && max(max(transmittance.r, transmittance.g), transmittance.b) < .003) break;
        float start = points[k], finish = points[k+1], lengthSegment = finish-start;
        if (lengthSegment <= 0.0) continue;
        int word = k / 32;
        uint bit = 1u << uint(k % 32);
        bool occupied = (cloudBits[word] & bit) != 0u;
        bool inAir = (airBits[word] & bit) != 0u;
        if (!occupied && !inAir) continue;
        int steps;
        if (occupied) {
            int before = int(floor(cloudCursor / cloudLength * float(cloudExtra) + .5));
            int after = int(floor((cloudCursor + lengthSegment) / cloudLength * float(cloudExtra) + .5));
            steps = cloudBase + after - before;
        } else {
            int before = int(floor(clearAirCursor / clearAirLength * float(airExtra) + .5));
            int after = int(floor((clearAirCursor + lengthSegment) / clearAirLength * float(airExtra) + .5));
            steps = airBase + after - before;
        }
        float ds = lengthSegment / float(max(steps, 1)), km = ds * environmentRadiusKm();
        for (int j = 0; j < 64; ++j) {
            if (j >= steps) break;
            float t = start + (float(j)+.5)*ds;
            vec3 p = cameraNormalized + ray * t;
            float incidence = max(abs(dot(ray, normalize(p))), .05);
            float pixelKm = t * environmentRadiusKm() * rayDifferential / incidence;
            float footprintKm = max(km, pixelKm);
            float density = occupied ? cloudDensity(p, footprintKm, minimumWeather) : 0.0;
            vec3 airDensity = inAir ? atmosphereDensity(p) : vec3(0.0);
            vec3 extinction = vec3(density) + (inAir ? atmosphereExtinction(airDensity) : vec3(0.0));
            vec3 stepTrans = exp(-extinction * km);
            vec2 sunGround = atmosphereSphere(p, light, 1.0);
            bool sunVisible = sunGround.x <= .000001 &&
                              !(length(p) <= 1.000001 && dot(p, light) < 0.0);
            float sunCoordinate = clamp((environmentCursor + t - start) / environmentLength * 4.0 - .5, 0.0, 3.0);
            int sunFirst = int(floor(sunCoordinate)), sunSecond = min(sunFirst + 1, 3);
            float cloudCoordinate = occupied ? clamp((cloudCursor + t - start) / cloudLength * 4.0 - .5, 0.0, 3.0) : 0.0;
            int cloudFirst = int(floor(cloudCoordinate)), cloudSecond = min(cloudFirst + 1, 3);
            for (int a = 0; a < 2; ++a) {
                int sunIndex = a == 0 ? sunFirst : sunSecond;
                if (sunVisible && inAir && sunDepth[sunIndex].x < 0.0) {
                    vec3 anchor = cameraNormalized + ray * sunAnchor[sunIndex];
                    sunDepth[sunIndex] = -log(max(atmosphereSunTransmittance(anchor, light), vec3(.000001)));
                }
                int cloudIndex = a == 0 ? cloudFirst : cloudSecond;
                if (sunVisible && density > .00001 && shadowDepth[cloudIndex] < 0.0) {
                    vec3 anchor = cameraNormalized + ray * cloudAnchor[cloudIndex];
                    float anchorIncidence = max(abs(dot(ray, normalize(anchor))), .05);
                    float anchorPixelKm = cloudAnchor[cloudIndex] * environmentRadiusKm() * rayDifferential / anchorIncidence;
                    float anchorStepKm = cloudLength * environmentRadiusKm() / float(max(cloudBudget, 1));
                    shadowDepth[cloudIndex] = -log(max(cloudLightTransmittance(anchor, light, max(anchorPixelKm, anchorStepKm)), .000001));
                }
            }
            vec3 sun = !sunVisible ? vec3(0.0) : (inAir ? exp(-mix(sunDepth[sunFirst], sunDepth[sunSecond], sunCoordinate-float(sunFirst))) : vec3(1.0));
            vec3 airSource = inAir ? atmosphereSourceWithSun(ray, light, airDensity, sun) : vec3(0.0);
            float shadow = sunVisible && density > .00001 ? exp(-mix(shadowDepth[cloudFirst], shadowDepth[cloudSecond], cloudCoordinate-float(cloudFirst))) : 1.0;
            vec3 cloudSource = density * sun * (.09 + .65*phase*shadow) * max(shape.atmosphereDetail.z, 0.0);
            vec3 integral = (vec3(1.0)-stepTrans) / max(extinction, vec3(.000001));
            radiance += transmittance * (airSource + cloudSource) * integral;
            airRadiance += transmittance * airSource * integral;
            densityIntegral += density * km;
            if (debugMode == 2) {
                const vec3 colors[8] = vec3[8](vec3(1,.4,.4),vec3(1,.8,.4),vec3(.8,1,.4),vec3(.4,1,.5),vec3(.4,1,1),vec3(.4,.5,1),vec3(.8,.4,1),vec3(1,.4,.8));
                vec4 weather = cloudWeather(p, footprintKm);
                for (int i = 0; i < 8; ++i) layerColors += transmittance * colors[i] * cloudLayerDensity(i, p, footprintKm, weather) * km;
            }
            transmittance *= stepTrans;
            if (debugMode == 0 && max(max(transmittance.r, transmittance.g), transmittance.b) < .003) break;
        }
        environmentCursor += lengthSegment;
        if (occupied) cloudCursor += lengthSegment;
        else clearAirCursor += lengthSegment;
    }
    if (debugMode == 1) return AtmosphereSample(vec3(0.0), vec3(1.0-exp(-densityIntegral)));
    if (debugMode == 2) return AtmosphereSample(vec3(0.0), layerColors);
    if (debugMode == 3) return AtmosphereSample(vec3(0.0), airRadiance);
    if (debugMode == 4) return AtmosphereSample(vec3(0.0), transmittance);
    return AtmosphereSample(transmittance, radiance);
}
vec3 compositeEnvironment(vec3 surfaceColor, vec3 cameraNormalized, vec3 ray, float maxDistanceNormalized,
                          vec3 rayDx, vec3 rayDy) {
    AtmosphereSample medium = sampleEnvironment(cameraNormalized, ray, maxDistanceNormalized, rayDx, rayDy);
    return surfaceColor * medium.transmittance + medium.radiance;
}
vec3 compositeEnvironment(vec3 surfaceColor, vec3 cameraNormalized, vec3 ray, float maxDistanceNormalized) {
    return compositeEnvironment(surfaceColor, cameraNormalized, ray, maxDistanceNormalized, dFdx(ray), dFdy(ray));
}
#endif
