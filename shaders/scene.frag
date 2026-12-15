#version 330 core

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
flat in int vMat;

out vec4 FragColor;

uniform vec3 uViewPos;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform vec3 uAmbient;
uniform vec2 uResolution;
uniform float uTime;

uniform int uLightCount;
uniform vec3 uLightPos[10];
uniform vec3 uLightColor[10];
uniform float uLightIntensity[10];

uniform sampler2D uWallTex;
uniform sampler2D uCarpetTex;
uniform sampler2D uCeilTex;
uniform sampler2D uLampTex;
uniform sampler2D uTrimTex;

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash12(i);
    float b = hash12(i + vec2(1.0, 0.0));
    float c = hash12(i + vec2(0.0, 1.0));
    float d = hash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p)
{
    float sum = 0.0;
    float amp = 0.5;
    for (int k = 0; k < 4; ++k)
    {
        sum += amp * vnoise(p);
        p = p * 2.03 + vec2(17.1, 9.7);
        amp *= 0.5;
    }
    return sum / 0.9375;
}

void main()
{
    vec3 base;
    float emissive = 0.0;

    if (vMat == 0)
        base = texture(uCarpetTex, vUV).rgb;
    else if (vMat == 1)
    {
        base = texture(uWallTex, vUV).rgb;
        // Contact grime where the wall meets the skirting and the ceiling.
        float bottom = smoothstep(0.0, 0.12, vUV.y);
        float top = 1.0 - smoothstep(0.84, 1.0, vUV.y);
        base *= mix(0.42, 1.0, bottom) * mix(0.58, 1.0, top);
    }
    else if (vMat == 2)
        base = texture(uCeilTex, vUV).rgb;
    else if (vMat == 3)
    {
        base = texture(uLampTex, vUV).rgb;
        emissive = 1.0;
    }
    else if (vMat == 4)
        base = texture(uTrimTex, vUV).rgb;
    else if (vMat == 5)
        base = texture(uCeilTex, vUV).rgb * 0.12; // dead fixture
    else if (vMat == 6)
        base = texture(uTrimTex, vUV).rgb * 0.42;  // door slab
    else if (vMat == 7)
        base = texture(uTrimTex, vUV).rgb * 0.62;  // door frame
    else if (vMat == 8)
    {
        base = vec3(0.34, 0.62, 0.38);            // cold light under the door
        emissive = 1.0;
    }
    else if (vMat == 9)
    {
        base = vec3(0.78, 0.10, 0.055);           // red emergency diffuser
        emissive = 1.0;
    }
    else
        base = texture(uCeilTex, vUV).rgb * 0.22;

    vec3 N = normalize(vNormal);
    vec3 col = base * uAmbient;
    float lightEnergy = 0.0;

    for (int i = 0; i < 10; ++i)
    {
        if (i >= uLightCount) break;

        vec3 L = uLightPos[i] - vWorld;
        float d = length(L);
        vec3 Ld = L / max(d, 0.001);
        float atten = 1.0 / (1.0 + 0.13 * d + 0.045 * d * d);

        float diffuse = max(dot(N, Ld), 0.0);
        float wrap = 0.18;
        float shade = (diffuse + wrap) / (1.0 + wrap);

        float pool = uLightIntensity[i] * atten * shade;
        col += base * uLightColor[i] * pool;
        lightEnergy += pool;
    }

    if (emissive > 0.5)
        col = base * 1.30;

    // Layered world-space fog: thicker at floor level, broken into slow banks
    // so the air reads as damp haze instead of a flat distance fade.
    float dist = length(uViewPos - vWorld);
    float height = clamp((vWorld.y + 2.4) / 3.0, 0.0, 1.0);
    float n1 = fbm(vWorld.xz * 0.16 + vec2(uTime * 0.030, -uTime * 0.021));
    float n2 = fbm(vWorld.xz * 0.060 + vec2(-uTime * 0.014, uTime * 0.022));
    float densityScale = (0.80 + 1.45 * pow(1.0 - height, 2.2)) * (0.68 + 0.82 * n1) * 1.15;
    float fog = 1.0 - exp(-pow(dist * uFogDensity * densityScale, 1.35));
    vec3 fogCol = uFogColor * (0.62 + 1.00 * n2);
    col = mix(col, fogCol, clamp(fog, 0.0, 0.94));

    // In darkness the eye gives up earlier, but the far end still dissolves
    // into coloured haze rather than a hard black wall.
    float visionDist = mix(16.0, 52.0, smoothstep(0.06, 0.42, lightEnergy));
    float darkFade = smoothstep(visionDist * 0.62, visionDist, dist);
    col = mix(col, uFogColor * 0.72, darkFade * 0.40);

    // Soft forward scatter and lamp haze in the fog.
    vec3 rayDir = normalize(vWorld - uViewPos);
    float scatter = 0.0;
    vec3 haze = vec3(0.0);
    for (int i = 0; i < 10; ++i)
    {
        if (i >= uLightCount) break;
        vec3 L = uLightPos[i] - uViewPos;
        float d = length(L);
        vec3 Ld = L / max(d, 0.001);
        float cosA = max(dot(rayDir, Ld), 0.0);
        scatter += uLightIntensity[i] * pow(cosA, 5.0) / (1.0 + 0.10 * d * d);

        float hazeD = length(uLightPos[i] - vWorld);
        haze += uLightColor[i] * uLightIntensity[i] / (1.0 + 0.35 * hazeD * hazeD);
    }
    col += vec3(0.40, 0.43, 0.35) * scatter * fog * 0.16;
    col += haze * fog * 0.42;
    vec2 ndc = gl_FragCoord.xy / uResolution;
    float vig = smoothstep(0.90, 0.28, length(ndc - vec2(0.5)));
    col *= mix(0.52, 1.0, vig);

    // Fine grain and a faint green cast keep highlights from feeling clean.
    float grain = hash12(gl_FragCoord.xy + fract(uTime) * 311.0) - 0.5;
    col += grain * 0.014;
    col *= vec3(0.96, 1.0, 0.93);

    FragColor = vec4(max(col, vec3(0.0)), 1.0);
}
