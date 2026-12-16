#version 460
#ifdef ENABLE_RAY_QUERY
#extension GL_EXT_ray_query : require
#endif

struct PointLight
{
    vec4 position;
    vec4 color;
};

layout(binding = 0) uniform UniformBufferObject
{
    mat4 model;
    mat4 view;
    mat4 proj;
    mat4 lightViewProj;

    ivec4 shadowSettings;

    PointLight pointLight;

    vec4 cameraPosition;
    vec4 lightingSettings;
    vec4 rayShadowSettings;
} ubo;

layout(binding = 1) uniform sampler2D texSampler;
layout(binding = 2) uniform sampler2D shadowMap;
layout(binding = 3) uniform sampler2D hdrEnvironment;
layout(binding = 4)
    uniform samplerCube environmentCubemap;
layout(binding = 5)
    uniform samplerCube
        prefilteredEnvironmentMap;
layout(binding = 6) uniform sampler2D brdfLUT;
layout(binding = 7)
    uniform samplerCube irradianceMap;

#ifndef ROUGH_COMPUTE
layout(push_constant) uniform MaterialPushConstant
{
    ivec4 flags;

    vec4 baseColor;

    vec4 emissive;
    vec4 textureSettings;
    vec4 properties;
} material;

layout(location = 0) in vec3 fragColor;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragTexCoord;
layout(location = 3) in vec3 fragWorldPosition;
layout(location = 4) in vec4 fragLightSpacePosition;
layout(location = 5) flat in int fragShadowMode;

layout(location = 6) in vec4 fragTangent;
layout(location = 7) flat in vec4 fragInstanceProperties;
#else
struct ComputeMaterial { vec4 properties; vec4 textureSettings; };
const ComputeMaterial material=ComputeMaterial(vec4(0),vec4(0));
#endif
layout(binding = 8) uniform sampler2D normalMap;
layout(binding = 9) uniform sampler2D metallicRoughnessMap;
layout(binding = 10) uniform sampler2D occlusionMap;
layout(binding = 11) uniform sampler2D emissiveMap;
layout(binding = 14) uniform sampler2D screenAo;
#ifndef ROUGH_COMPUTE
layout(location = 0) out vec4 outColor;
#endif
#ifdef ENABLE_RAY_QUERY
layout(set=1,binding=0) uniform accelerationStructureEXT rayScene;
struct RayTriangle{vec4 a,b,c,na,nb,nc,color,properties,uv01,uv2,previousA,previousB,previousC;};
layout(set=1,binding=1,std430) readonly buffer RayTriangles{RayTriangle rayTriangles[];};
layout(set=1,binding=5,std430) readonly buffer RayPrimitiveMap{uvec4 rayPrimitiveMap[];};
struct MirrorProfile{vec4 options;vec4 cool;vec4 warm;vec4 shadow;vec4 lit;};
layout(set=1,binding=2) uniform RaySettings{vec4 settings;vec4 filterSettings;MirrorProfile profiles[8];} ray;
layout(set=1,binding=7) uniform sampler2D rayAtlas;
#ifndef ROUGH_COMPUTE
layout(set=1,binding=8) uniform sampler2D rawReflectionTexture;
layout(set=1,binding=9) uniform sampler2D filteredReflectionTexture;
#endif
#endif


// =============================================================
// Shadow depth utilities
// =============================================================

#ifndef ROUGH_COMPUTE
float LinearizeShadowDepth(float depth)
{
    const float nearPlane = 0.1;
    const float farPlane = 12.0;

    return
        nearPlane * farPlane /
        (
            farPlane -
            depth * (farPlane - nearPlane)
        );
}


// Depth changes over the receiver's local plane in shadow UV space.
// Evaluate derivatives before the shadow-frustum early return below.
vec2 ReceiverDepthGradient(vec3 projected)
{
    vec3 dx = dFdx(projected);
    vec3 dy = dFdy(projected);
    float determinant = dx.x * dy.y - dx.y * dy.x;
    float scale = max(length(dx.xy) * length(dy.xy), 1e-20);
    if (abs(determinant) <= 1e-6 * scale) return vec2(0.0);
    return vec2(dy.y * dx.z - dx.y * dy.z,
                dx.x * dy.z - dy.x * dx.z) / determinant;
}

// PCSS compares actual stored depths, not linearly interpolated depth values.
// Use the texel center for the receiver-plane correction as well.
float ReadPCSSDepth(vec2 requestedUV, out vec2 sampleUV)
{
    ivec2 size = textureSize(shadowMap, 0);
    ivec2 pixel = ivec2(floor(requestedUV * vec2(size)));
    sampleUV = (vec2(pixel) + 0.5) / vec2(size);
    if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, size)))
        return 1.0;
    return texelFetch(shadowMap, pixel, 0).r;
}

// =============================================================
// PCSS blocker search
// =============================================================

float FindBlocker(
    vec2 uv,
    float receiverDepth,
    float bias,
    vec2 depthGradient,
    out int blockerCount
)
{
    vec2 texelSize =
        1.0 /
        vec2(textureSize(shadowMap, 0));

    const float searchRadius = 5.0;

    float blockerDepthSum = 0.0;

    blockerCount = 0;

    for (int x = -2; x <= 2; ++x)
    {
        for (int y = -2; y <= 2; ++y)
        {
            vec2 sampleUV =
                uv +
                vec2(x, y) *
                texelSize *
                searchRadius /
                2.0;

            vec2 texelUV;
            float sampleDepth = ReadPCSSDepth(sampleUV, texelUV);
            float depthOffset = dot(depthGradient, texelUV - uv);
            float sampleReceiverDepth = receiverDepth + depthOffset;

            if (sampleDepth < sampleReceiverDepth - bias)
            {
                // Bring the blocker onto the center ray before estimating
                // penumbra width; otherwise the receiver slope inflates it.
                blockerDepthSum += LinearizeShadowDepth(
                    clamp(sampleDepth - depthOffset, 0.0, 1.0));

                blockerCount++;
            }
        }
    }

    if (blockerCount == 0)
    {
        return -1.0;
    }

    return
        blockerDepthSum /
        float(blockerCount);
}


// =============================================================
// Hard shadow
// =============================================================

float CalculateHardShadow(
    vec2 uv,
    float receiverDepth,
    float bias
)
{
    float closestDepth =
        texture(
            shadowMap,
            uv
        ).r;

    return
        receiverDepth - bias > closestDepth
        ? 1.0
        : 0.0;
}


// =============================================================
// Fixed 3x3 PCF
// =============================================================

float CalculatePCF(
    vec2 uv,
    float receiverDepth,
    float bias
)
{
    vec2 texelSize =
        1.0 /
        vec2(textureSize(shadowMap, 0));

    float shadow = 0.0;

    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float closestDepth =
                texture(
                    shadowMap,
                    uv +
                    vec2(x, y) *
                    texelSize
                ).r;

            shadow +=
                receiverDepth - bias >
                closestDepth
                ? 1.0
                : 0.0;
        }
    }

    return shadow / 9.0;
}


// =============================================================
// Shadow mode selection
// =============================================================

float CalculateShadow(
    vec4 lightSpacePosition,
    vec3 normal,
    vec3 lightDirection
)
{
    vec3 projected =
        lightSpacePosition.xyz /
        lightSpacePosition.w;

    projected.xy =
        projected.xy * 0.5 + 0.5;

    vec2 depthGradient = ReceiverDepthGradient(projected);

    if (lightSpacePosition.w <= 0.0 || projected.x < 0.0 ||
        projected.x > 1.0 ||
        projected.y < 0.0 ||
        projected.y > 1.0 ||
        projected.z < 0.0 ||
        projected.z > 1.0)
    {
        return 0.0;
    }

    float receiverDepth =
        projected.z;

    float bias =
        max(
            0.0012 *
            (1.0 - dot(normal, lightDirection)),
            0.00025
        );

    if (fragShadowMode == 0) return 0.0;

    // Mode 1: hard shadow
    if (fragShadowMode == 1)
    {
        return
            CalculateHardShadow(
                projected.xy,
                receiverDepth,
                bias
            );
    }

    // Mode 2: fixed PCF
    if (fragShadowMode == 2)
    {
        return
            CalculatePCF(
                projected.xy,
                receiverDepth,
                bias
            );
    }

    // Mode 3: PCSS
    int blockerCount = 0;

    float avgBlockerLinearDepth =
        FindBlocker(
            projected.xy,
            receiverDepth,
            bias,
            depthGradient,
            blockerCount
        );

    if (avgBlockerLinearDepth < 0.0)
    {
        return 0.0;
    }

    // Even when all 25 search taps are blockers, the wider filter footprint
    // can contain lit samples. Continue filtering to avoid a false hard edge.

    float receiverLinearDepth =
        LinearizeShadowDepth(
            receiverDepth
        );

    float penumbraRatio =
        (
            receiverLinearDepth -
            avgBlockerLinearDepth
        ) /
        max(
            avgBlockerLinearDepth,
            0.0001
        );

    // PCSS filter extent in shadow-map texels; not an area emitter radius.
    float lightRadius = clamp(ubo.lightingSettings.w,1.0,32.0);

    float filterRadius =
        clamp(
            penumbraRatio * lightRadius,
            1.0,
            lightRadius
        );

    vec2 texelSize =
        1.0 /
        vec2(textureSize(shadowMap, 0));

    float shadow = 0.0;
    float sampleCount = 0.0;

    for (int x = -3; x <= 3; ++x)
    {
        for (int y = -3; y <= 3; ++y)
        {
            vec2 offset =
                vec2(x, y) *
                texelSize *
                filterRadius /
                3.0;

            vec2 texelUV;
            float closestDepth = ReadPCSSDepth(projected.xy + offset, texelUV);
            float sampleReceiverDepth = receiverDepth +
                dot(depthGradient, texelUV - projected.xy);

            shadow += sampleReceiverDepth - bias > closestDepth ? 1.0 : 0.0;

            sampleCount += 1.0;
        }
    }

    return
        shadow /
        sampleCount;
}

// =============================================================
// Cook-Torrance GGX BRDF
// =============================================================

#endif
const float PI = 3.14159265359;


// GGX / Trowbridge-Reitz normal distribution.
//
// Controls the concentration of microfacet normals around the
// surface normal. Lower roughness produces a sharper highlight.
float DistributionGGX(
    vec3 normal,
    vec3 halfwayDirection,
    float roughness
)
{
    float alpha =
        roughness * roughness;

    float alphaSquared =
        alpha * alpha;

    float normalDotHalfway =
        max(
            dot(
                normal,
                halfwayDirection
            ),
            0.0
        );

    float normalDotHalfwaySquared =
        normalDotHalfway *
        normalDotHalfway;

    float denominator =
        normalDotHalfwaySquared *
        (
            alphaSquared - 1.0
        ) +
        1.0;

    denominator =
        PI *
        denominator *
        denominator;

    return
        alphaSquared /
        max(
            denominator,
            0.000001
        );
}


// Schlick approximation of the GGX geometry term.
float GeometrySchlickGGX(
    float normalDotDirection,
    float roughness
)
{
    float roughnessPlusOne =
        roughness + 1.0;

    float k =
        (
            roughnessPlusOne *
            roughnessPlusOne
        ) /
        8.0;

    float denominator =
        normalDotDirection *
        (
            1.0 - k
        ) +
        k;

    return
        normalDotDirection /
        max(
            denominator,
            0.000001
        );
}


// Smith masking-shadowing term for both the view and light
// directions.
float GeometrySmith(
    vec3 normal,
    vec3 viewDirection,
    vec3 lightDirection,
    float roughness
)
{
    float normalDotView =
        max(
            dot(
                normal,
                viewDirection
            ),
            0.0
        );

    float normalDotLight =
        max(
            dot(
                normal,
                lightDirection
            ),
            0.0
        );

    float geometryView =
        GeometrySchlickGGX(
            normalDotView,
            roughness
        );

    float geometryLight =
        GeometrySchlickGGX(
            normalDotLight,
            roughness
        );

    return
        geometryView *
        geometryLight;
}


// Schlick approximation of the Fresnel term.
vec3 FresnelSchlick(
    float cosineTheta,
    vec3 reflectanceAtNormalIncidence
)
{
    return
        reflectanceAtNormalIncidence +
        (
            vec3(1.0) -
            reflectanceAtNormalIncidence
        ) *
        pow(
            clamp(
                1.0 - cosineTheta,
                0.0,
                1.0
            ),
            5.0
        );
}

vec3 FresnelSchlickRoughness(
    float cosineTheta,
    vec3 reflectanceAtNormalIncidence,
    float roughness
)
{
    return
        reflectanceAtNormalIncidence +
        (
            max(
                vec3(1.0 - roughness),
                reflectanceAtNormalIncidence
            ) -
            reflectanceAtNormalIncidence
        ) *
        pow(
            clamp(
                1.0 - cosineTheta,
                0.0,
                1.0
            ),
            5.0
        );
}


// Evaluates the direct Cook-Torrance BRDF for one light.
vec3 EvaluateCookTorranceLight(
    vec3 baseColor,
    vec3 normal,
    vec3 viewDirection,
    vec3 lightDirection,
    vec3 radiance,
    float metallic,
    float roughness
)
{
    float normalDotLight =
        max(
            dot(
                normal,
                lightDirection
            ),
            0.0
        );

    float normalDotView =
        max(
            dot(
                normal,
                viewDirection
            ),
            0.0
        );

    if (normalDotLight <= 0.0 ||
        normalDotView <= 0.0)
    {
        return vec3(0.0);
    }

    vec3 halfwayDirection =
        normalize(
            viewDirection +
            lightDirection
        );

    vec3 dielectricF0 =
        vec3(0.04);

    vec3 reflectanceAtNormalIncidence =
        mix(
            dielectricF0,
            baseColor,
            metallic
        );

    float distribution =
        DistributionGGX(
            normal,
            halfwayDirection,
            roughness
        );

    float geometry =
        GeometrySmith(
            normal,
            viewDirection,
            lightDirection,
            roughness
        );

    vec3 fresnel =
        FresnelSchlick(
            max(
                dot(
                    halfwayDirection,
                    viewDirection
                ),
                0.0
            ),
            reflectanceAtNormalIncidence
        );

    vec3 numerator =
        distribution *
        geometry *
        fresnel;

    float denominator =
        4.0 *
        normalDotView *
        normalDotLight;

    vec3 specular =
        numerator /
        max(
            denominator,
            0.0001
        );

    vec3 specularWeight =
        fresnel;

    vec3 diffuseWeight =
        (
            vec3(1.0) -
            specularWeight
        ) *
        (
            1.0 - metallic
        );

    vec3 diffuse =
        diffuseWeight *
        baseColor /
        PI;

    return
        (
            diffuse +
            specular
        ) *
        radiance *
        normalDotLight;
}

vec2 DirectionToEquirectangularUV(vec3 direction)
{
    direction = normalize(direction);

    float longitude =
        atan(
            direction.z,
            direction.x
        );

    float latitude =
        asin(
            clamp(
                direction.y,
                -1.0,
                1.0
            )
        );

    vec2 uv;

    uv.x =
        longitude / (2.0 * PI) +
        0.5;

    uv.y =
        0.5 +
        latitude / PI;

    return uv;
}

// =============================================================
// Main
// =============================================================
vec3 RotateEnvironment(vec3 direction)
{
    float angle = ubo.lightingSettings.x;
    float c = cos(angle), s = sin(angle);
    return vec3(c * direction.x + s * direction.z, direction.y,
                -s * direction.x + c * direction.z);
}

#ifdef ENABLE_RAY_QUERY
uint RayTriangleIndex(rayQueryEXT query)
{
    uint primitive = rayQueryGetIntersectionPrimitiveIndexEXT(query, true);
    if (ray.filterSettings.z < 0.5) return primitive;
    uint entry = rayQueryGetIntersectionInstanceCustomIndexEXT(query, true) + primitive;
    return rayPrimitiveMap[entry].w;
}
uint CandidateRayTriangleIndex(rayQueryEXT query)
{
    uint primitive = rayQueryGetIntersectionPrimitiveIndexEXT(query, false);
    if (ray.filterSettings.z < 0.5) return primitive;
    uint entry = rayQueryGetIntersectionInstanceCustomIndexEXT(query, false) + primitive;
    return rayPrimitiveMap[entry].w;
}
vec2 RayUv(RayTriangle t,vec2 bary){return t.uv01.xy*(1-bary.x-bary.y)+t.uv01.zw*bary.x+t.uv2.xy*bary.y;}
void ProceedMirror(rayQueryEXT query){while(rayQueryProceedEXT(query)){
    if(rayQueryGetIntersectionTypeEXT(query,false)==gl_RayQueryCandidateIntersectionTriangleEXT){
        RayTriangle t=rayTriangles[CandidateRayTriangleIndex(query)];bool accept=true;
        if((int(t.properties.w)&2)!=0){vec2 bary=rayQueryGetIntersectionBarycentricsEXT(query,false);float alpha=t.color.a;if((int(t.properties.w)&1)!=0)alpha*=textureLod(rayAtlas,RayUv(t,bary),0).a;accept=alpha>=.5;}
        if(accept)rayQueryConfirmIntersectionEXT(query);
    }
}}
float MirrorShadowRay(vec3 position,vec3 normal,vec3 lightPosition){
    vec3 offset=lightPosition-position;float distance=length(offset);
    if(distance<=4.0*ray.settings.z)return 1.0;
    vec3 direction=offset/distance;
    if(dot(normal,direction)<=0.0)return 0.0;
    rayQueryEXT shadow;
    rayQueryInitializeEXT(shadow,rayScene,gl_RayFlagsTerminateOnFirstHitEXT,255,
        position+normal*ray.settings.z,ray.settings.z,direction,distance-2.0*ray.settings.z);
    ProceedMirror(shadow);
    return rayQueryGetIntersectionTypeEXT(shadow,true)==gl_RayQueryCommittedIntersectionNoneEXT?1.0:0.0;
}
float MirrorShadowVisibility(vec3 position,vec3 normal,vec3 lightDirection,float lightDistance){
    if(ubo.pointLight.color.a<=0.0 || lightDistance<=4.0*ray.settings.z || dot(normal,lightDirection)<=0.0)return 1.0;
    float radius=max(ubo.rayShadowSettings.x,0.0);
    int count=int(clamp(ubo.rayShadowSettings.y,1.0,32.0)+.5);
    if(radius<=0.0 || count<=1)return MirrorShadowRay(position,normal,ubo.pointLight.position.xyz);
    // Deterministic equal-area Vogel disk facing the receiver. This averages
    // visibility, keeping center-light BRDF/falloff; it is not an area-light integral.
    vec3 axis=abs(lightDirection.y)>.99?vec3(0,0,1):vec3(0,1,0);
    vec3 tangent=normalize(cross(axis,lightDirection)),bitangent=cross(lightDirection,tangent);
    float visible=0.0;
    for(int i=0;i<count;++i){
        float r=radius*sqrt((float(i)+.5)/float(count)),angle=2.39996323*float(i);
        vec3 samplePosition=ubo.pointLight.position.xyz+r*(cos(angle)*tangent+sin(angle)*bitangent);
        visible+=MirrorShadowRay(position,normal,samplePosition);
    }
    return visible/float(count);
}
// Outer mirrors filter the inner mirror's linear radiance, not its source albedo.
bool HasMirrorProfile(int profile){return profile>=0 && profile<8 && ray.profiles[profile].options.z>.5;}
int MirrorStyle(int original,int profile){return ray.settings.x>1.5?(HasMirrorProfile(profile)?int(ray.profiles[profile].options.x+.5):((original==1 || original==2)?original:0)):0;}
float MirrorStrength(int profile){return HasMirrorProfile(profile)?ray.profiles[profile].options.y:1.0;}
vec3 MirrorCool(int profile){return HasMirrorProfile(profile)?ray.profiles[profile].cool.rgb:vec3(.035,.12,.42);}
vec3 MirrorWarm(int profile){return HasMirrorProfile(profile)?ray.profiles[profile].warm.rgb:vec3(1.35,.55,.10);}
vec3 MirrorShadow(int profile){return HasMirrorProfile(profile)?ray.profiles[profile].shadow.rgb:vec3(.65,.57,.88);}
vec3 MirrorLit(int profile){return HasMirrorProfile(profile)?ray.profiles[profile].lit.rgb:vec3(1.04,1.0,.90);}
vec3 FilterMirrorImage(vec3 radiance,int style,int profile){
    float luminance=dot(radiance,vec3(.2126,.7152,.0722));
    if(style==0 || luminance<=.00001)return radiance;
    float tone=luminance/(1.0+luminance);
    if(style==1){
        float band=.10+.20*smoothstep(.18,.21,tone)+.32*smoothstep(.40,.43,tone);
        // Preserve the inner palette while simplifying its brightness.
        // Keep the incoming energy: nested mirrors must not restore a fixed
        // brightness floor when the terminal surface is dimmed or unlit.
        return mix(radiance,radiance*(.55+.45*band),MirrorStrength(profile));
    }
    vec3 palette=mix(MirrorCool(profile),MirrorWarm(profile),smoothstep(.08,.55,tone));
    return mix(radiance,palette*(luminance/max(dot(palette,vec3(.2126,.7152,.0722)),.00001)),MirrorStrength(profile));
}
// Environment filtering preserves radiance detail instead of flattening it to a palette.
vec3 FilterMirrorEnvironment(vec3 radiance,int style,float strength,int profile){
    float luminance=dot(radiance,vec3(.2126,.7152,.0722));
    if(style==0 || luminance<=.00001)return radiance;
    strength*=MirrorStrength(profile);
    float tone=luminance/(1.0+luminance);
    if(style==1){
        float bands=.1;
        for(int k=1;k<5;++k){
            float edge=float(k)*.2;
            bands+=.2*smoothstep(edge-.025,edge+.025,tone);
        }
        // Blend the bands with continuous luminance: cloud and horizon detail survives.
        float mapped=mix(tone,bands,.55*strength);
        float target=mapped/max(1.0-mapped,.001);
        return radiance*(target/luminance);
    }
    // A normalized tint keeps source luminance; retain some original environment hue.
    vec3 tint=mix(MirrorCool(profile),MirrorWarm(profile),smoothstep(.12,.78,tone));
    tint/=max(dot(tint,vec3(.2126,.7152,.0722)),.00001);
    return mix(radiance,luminance*tint,.72*strength);
}
vec3 ResolveMirrorStyles(vec3 radiance,int styles[3],int profiles[3],vec3 weights[3],int count){
    // The innermost style already shaded the final surface. Walk back outwards.
    for(int i=count-1;i>=0;--i){
        radiance*=weights[i];
        if(i>0)radiance=FilterMirrorImage(radiance,styles[i-1],profiles[i-1]);
    }
    return radiance;
}
vec3 TraceMirror(vec3 p,vec3 n,vec3 direction,bool singleBounce,out bool hit,out float distance){
    vec3 origin=p+n*ray.settings.z;
    // Iterative path: the primary receiver already supplied the first reflection.
    // Up to three traced segments, including at most two further mirror hits.
    vec3 normal=vec3(0),position=vec3(0);
    int styles[3],profiles[3];vec3 weights[3];int count=1;
    profiles[0]=singleBounce?-1:int(material.textureSettings.z+.5)-1;
    styles[0]=singleBounce?0:MirrorStyle(int(material.properties.w+.5)-1,profiles[0]);
    weights[0]=vec3(1);
    RayTriangle triangle;vec2 bary=vec2(0);
    hit=false;distance=ray.settings.w;
    for(int segment=0;segment<3;++segment){
        rayQueryEXT query;
        rayQueryInitializeEXT(query,rayScene,0,255,origin,ray.settings.z,direction,ray.settings.w);
        ProceedMirror(query);
        bool found=rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionTriangleEXT;
        if(segment==0){hit=found;if(found)distance=rayQueryGetIntersectionTEXT(query,true);}
        if(!found){
            if(ubo.rayShadowSettings.z>.5)return vec3(.5);
            vec3 environment=ubo.shadowSettings.y!=0?
                textureLod(prefilteredEnvironmentMap,RotateEnvironment(direction),0).rgb:vec3(0);
            // Same environment filter for direct and nested paths. Share the artistic
            // strength across layers so repeated reflections do not erase image detail.
            float strength=.85/float(count);
            for(int layer=count-1;layer>=0;--layer){
                environment=FilterMirrorEnvironment(environment,styles[layer],strength,profiles[layer]);
                environment*=weights[layer];
            }
            return environment;
        }
        float segmentDistance=rayQueryGetIntersectionTEXT(query,true);
        triangle=rayTriangles[RayTriangleIndex(query)];
        bary=rayQueryGetIntersectionBarycentricsEXT(query,true);
        normal=normalize(triangle.na.xyz*(1-bary.x-bary.y)+triangle.nb.xyz*bary.x+triangle.nc.xyz*bary.y);
        if(dot(normal,direction)>0)normal=-normal;
        position=origin+direction*segmentDistance;
        if(triangle.properties.z<.5)break;
        // Never shade an intermediate mirror as an opaque painted surface.
        // The bounded path returns no extra radiance if the budget is exhausted.
        if(singleBounce || segment==2)return ubo.rayShadowSettings.z>.5?vec3(.5):vec3(0);
        profiles[count]=((int(triangle.properties.w)>>8)&255)-1;
        styles[count]=MirrorStyle(int(triangle.properties.z+.5)-1,profiles[count]);
        weights[count]=FresnelSchlick(max(dot(normal,-direction),0.0),
                                    mix(vec3(.04),triangle.color.rgb,triangle.properties.x));
        ++count;
        direction=normalize(reflect(direction,normal));
        origin=position+normal*ray.settings.z;
    }
    vec3 lightOffset=ubo.pointLight.position.xyz-position;
    float lightDistance=length(lightOffset);vec3 lightDirection=lightOffset/max(lightDistance,.0001);
    float visibility=MirrorShadowVisibility(position,normal,lightDirection,lightDistance);
    if(ubo.rayShadowSettings.z>.5)return vec3(visibility);
    float metallic=triangle.properties.x,roughness=triangle.properties.y;vec3 color=triangle.color.rgb;if((int(triangle.properties.w)&1)!=0)color*=textureLod(rayAtlas,RayUv(triangle,bary),0).rgb;
    // Shade the terminal surface using the innermost receiver, then unwind the path.
    vec3 lightRadiance=ubo.pointLight.color.rgb*ubo.pointLight.color.a/max(lightDistance*lightDistance,.01);
    int style=styles[count-1];
    int profile=profiles[count-1];float styleStrength=MirrorStrength(profile);
    vec3 pbr=vec3(0);
    if(style==0 || styleStrength<1.0){
        pbr=EvaluateCookTorranceLight(color,normal,-direction,lightDirection,lightRadiance,metallic,roughness)*visibility;
        if(ubo.shadowSettings.y!=0){
            float ndv=max(dot(normal,-direction),.001);vec3 f=FresnelSchlickRoughness(ndv,mix(vec3(.04),color,metallic),roughness);vec2 brdf=texture(brdfLUT,vec2(ndv,roughness)).rg;
            pbr+=(1-f)*(1-metallic)*texture(irradianceMap,RotateEnvironment(normal)).rgb*color;
            pbr+=textureLod(prefilteredEnvironmentMap,RotateEnvironment(reflect(direction,normal)),roughness*7).rgb*(f*brdf.x+brdf.y);
        }else pbr+=color*.04*(1-metallic);
    }
    vec3 environmentDiffuse=vec3(0);
    if((style==1 || style==2) && ubo.shadowSettings.y!=0)
        environmentDiffuse=texture(irradianceMap,RotateEnvironment(normal)).rgb;
    if(style==1){
        float ndl=max(dot(normal,lightDirection),0.0);
        // A narrow continuous transition softens the lighting-band boundary.
        float width=.015;
        float band=.28+.35*smoothstep(.28-width,.28+width,ndl)
                        +.37*smoothstep(.68-width,.68+width,ndl);
        float luminance=dot(color,vec3(.2126,.7152,.0722));
        // Preserve the atlas hue, but give near-black fabric an ink-blue floor.
        // A multiplicative light ramp alone cannot reveal a black base color.
        float ink=1.0-smoothstep(.015,.16,luminance);
        vec3 painted=mix(color,vec3(.10,.14,.26),ink);
        vec3 tint=mix(MirrorShadow(profile),MirrorLit(profile),band);
        vec3 direct=painted*(.38+1.05*band)*tint*lightRadiance*visibility*smoothstep(0.0,.08,ndl);
        vec3 ambient=painted*MirrorShadow(profile)*environmentDiffuse*.35;
        return ResolveMirrorStyles(mix(pbr,direct+ambient,styleStrength),styles,profiles,weights,count);
    }
    if(style==2){
        float facing=dot(normal,lightDirection)*.5+.5;
        vec3 cool=MirrorCool(profile),warm=MirrorWarm(profile);
        float luminance=dot(color,vec3(.2126,.7152,.0722));
        float pigment=.4+.8*sqrt(max(luminance,0.0));
        vec3 direct=mix(cool,warm,smoothstep(.2,.85,facing))*pigment*lightRadiance*visibility*smoothstep(0.0,.08,max(dot(normal,lightDirection),0.0));
        vec3 ambient=cool*pigment*environmentDiffuse*.65;
        return ResolveMirrorStyles(mix(pbr,direct+ambient,styleStrength),styles,profiles,weights,count);
    }
    return ResolveMirrorStyles(pbr,styles,profiles,weights,count);
}
// Scramble the stratified sequence per pixel to trade coherent ghosts for fine grain.
float ReflectionSampleShift(uvec2 pixel,uint salt){
    uint h=pixel.x*0x9e3779b9u ^ pixel.y*0x85ebca6bu ^ salt;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return float(h>>8)*5.960464477539063e-8;
}
// GGX NDF p(h)=D(h)*NdotH. Reflection Jacobian: p(l)=p(h)/(4*VdotH).
// fr*cos/pdf simplifies to F*G2*VdotH/(NdotV*NdotH); D cancels.
// Use exact height-correlated Smith masking for this stochastic indirect path.
float RoughSmithLambda(float cosine,float alpha){
    float c2=cosine*cosine;
    return .5*(sqrt(1.0+alpha*alpha*max(0.0,1.0-c2)/max(c2,1e-12))-1.0);
}
vec3 RoughGgxSampleWeight(vec3 f0,float ndv,float ndl,float ndh,float vdh,float alpha){
    if(ndv<=0.0 || ndl<=0.0 || ndh<=0.0 || vdh<=0.0)return vec3(0);
    float geometry=1.0/(1.0+RoughSmithLambda(ndv,alpha)+RoughSmithLambda(ndl,alpha));
    return FresnelSchlick(vdh,f0)*(geometry*vdh/max(ndv*ndh,1e-12));
}
vec3 TraceRoughReflection(vec3 p,vec3 n,vec3 v,float roughness,vec3 f0,uint samples,bool unitEnvironment,uint phase,ivec2 pixelPosition,out bool hit,out float distance){
    vec3 axis=abs(n.y)<.99?vec3(0,1,0):vec3(1,0,0);
    vec3 tangent=normalize(cross(axis,n)),bitangent=cross(n,tangent);
    float alpha=roughness*roughness;
    uvec2 pixel=uvec2(pixelPosition);
    float radialShift=ReflectionSampleShift(pixel,0x6a09e667u ^ (phase*0x9e3779b9u));
    float rotation=ReflectionSampleShift(pixel,0xbb67ae85u ^ (phase*0x85ebca6bu));
    vec3 sum=vec3(0);
    float ndv=dot(n,v);
    hit=false;distance=ray.settings.w;
    for(uint i=0u;i<samples;++i){
        float u=(float(i)+clamp(radialShift,.001,.999))/float(samples);
        float phi=2.0*PI*(float(bitfieldReverse(i))*2.3283064365386963e-10+rotation);
        float cosTheta=sqrt((1.0-u)/(1.0+(alpha*alpha-1.0)*u));
        float sinTheta=sqrt(max(0.0,1.0-cosTheta*cosTheta));
        vec3 h=n*cosTheta+(tangent*cos(phi)+bitangent*sin(phi))*sinTheta;
        vec3 direction=normalize(reflect(-v,h));
        vec3 weight=RoughGgxSampleWeight(f0,ndv,dot(n,direction),dot(n,h),dot(v,h),alpha);
        // Rejected samples contribute zero and stay in the fixed denominator.
        if(max(weight.r,max(weight.g,weight.b))<=0.0)continue;
        if(unitEnvironment){sum+=weight;continue;}
        bool sampleHit;float sampleDistance;
        sum+=weight*TraceMirror(p,n,direction,true,sampleHit,sampleDistance);
        hit=hit || sampleHit;distance=min(distance,sampleDistance);
    }
    return sum/float(max(samples,1u));
}

#endif
#ifndef ROUGH_COMPUTE
void main()
{
    // =========================================================
    // Material properties
    // =========================================================

    float alpha=1;
    if((material.flags.y&32)!=0){alpha=material.baseColor.a;if(material.flags.x!=0)alpha*=texture(texSampler,fragTexCoord).a;}
    if(alpha<=.001)discard;
    vec3 baseColor;

    if (material.flags.x != 0)
    {
        baseColor =
            texture(
                texSampler,
                fragTexCoord
            ).rgb;
    }
    else
    {
        baseColor =
            material.baseColor.rgb;
    }

    baseColor *= material.flags.x != 0 ? material.baseColor.rgb : vec3(1.0);

    vec3 normal =
        normalize(
            fragNormal
        );

    if((material.flags.y & 16)!=0 && !gl_FrontFacing)normal=-normal;
    if ((material.flags.y & 1) != 0) {
        vec3 tangent = normalize(fragTangent.xyz - normal * dot(normal, fragTangent.xyz));
        vec3 bitangent = cross(normal, tangent) * fragTangent.w;
        vec3 mapped = texture(normalMap, fragTexCoord).xyz * 2.0 - 1.0;
        mapped.xy *= material.textureSettings.x;
        normal = normalize(mat3(tangent, bitangent, normal) * normalize(mapped));
    }

    vec3 viewDirection =
        normalize(
            ubo.cameraPosition.xyz -
            fragWorldPosition
        );

    float metallic =
        clamp(
            material.properties.x,
            0.0,
            1.0
        );

    float roughness =
        clamp(
            material.properties.y,
            0.02,
            1.0
        );

    float ambientOcclusion =
        clamp(
            material.properties.z,
            0.0,
            1.0
        );

    // These vary per instance, while texture bindings and base color remain
    // shared by the material batch. Identity instances keep their material values.
    if (fragInstanceProperties.w > 0.5) {
        metallic = clamp(fragInstanceProperties.x, 0.0, 1.0);
        roughness = clamp(fragInstanceProperties.y, 0.02, 1.0);
        ambientOcclusion = clamp(fragInstanceProperties.z, 0.0, 1.0);
    }

    if ((material.flags.y & 2) != 0) {
        vec4 mr = texture(metallicRoughnessMap, fragTexCoord);
        metallic *= mr.b;
        roughness = clamp(roughness * mr.g, 0.02, 1.0);
    }
    if ((material.flags.y & 4) != 0)
        ambientOcclusion *= mix(1.0, texture(occlusionMap, fragTexCoord).r, material.textureSettings.y);
    vec3 emissive = material.emissive.rgb;
    if ((material.flags.y & 8) != 0) emissive *= texture(emissiveMap, fragTexCoord).rgb;

    // Material inspection deliberately bypasses light, shadows and tone mapping.
    int view = ubo.shadowSettings.w;
    if (view != 0) {
        vec3 value = view == 1 ? baseColor : view == 2 ? normal * 0.5 + 0.5 :
            view == 3 ? vec3(roughness) : view == 4 ? vec3(metallic) : vec3(ambientOcclusion);
        outColor = vec4(value, 1.0);
        return;
    }

    // =========================================================
    // Direct point light
    // =========================================================

    vec3 lightOffset =
        ubo.pointLight.position.xyz -
        fragWorldPosition;

    float lightDistance =
        length(
            lightOffset
        );

    vec3 lightDirection =
        lightDistance > 0.0001
        ? lightOffset / lightDistance
        : vec3(0.0, 1.0, 0.0);

    float attenuation =
        1.0 /
        max(
            lightDistance *
            lightDistance,
            0.01
        );

    vec3 lightRadiance =
        ubo.pointLight.color.rgb *
        ubo.pointLight.color.a *
        attenuation;

    vec3 directLighting =
        EvaluateCookTorranceLight(
            baseColor,
            normal,
            viewDirection,
            lightDirection,
            lightRadiance,
            metallic,
            roughness
        );

    // =========================================================
    // Shadow
    // =========================================================

    float shadow =
        CalculateShadow(
            fragLightSpacePosition,
            normal,
            lightDirection
        );

    directLighting *=
        1.0 -
        shadow;

    // =========================================================
    // Image-based lighting
    // =========================================================

    bool environmentLightingEnabled =
        ubo.shadowSettings.y != 0;

    vec3 environmentLighting =
        vec3(0.0);
#ifdef ENABLE_RAY_QUERY
    bool useRay=material.properties.w>.5 && ray.settings.x>.5;
    vec3 rayRadiance=vec3(0);bool rayHit=false;float rayDistance=0;
    if(useRay){
        if(material.properties.w>3.5 && ray.filterSettings.x>.5){
            vec4 sampled=(ray.filterSettings.y>.5 || ray.filterSettings.w>.5)?
                texelFetch(filteredReflectionTexture,ivec2(gl_FragCoord.xy),0):
                texelFetch(rawReflectionTexture,ivec2(gl_FragCoord.xy),0);
            if(ray.filterSettings.w>.5 && (ray.filterSettings.w<2.5 || ray.filterSettings.w>3.5)){outColor=vec4(sampled.rgb,1);return;}
            rayRadiance=sampled.rgb;rayHit=sampled.a>0;
        }else rayRadiance=material.properties.w>3.5?
            TraceRoughReflection(fragWorldPosition,normal,viewDirection,roughness,mix(vec3(.04),baseColor,metallic),8u,false,0u,ivec2(gl_FragCoord.xy),rayHit,rayDistance):
            TraceMirror(fragWorldPosition,normal,normalize(reflect(-viewDirection,normal)),false,rayHit,rayDistance);
        if(ubo.rayShadowSettings.z>.5){outColor=vec4(rayRadiance,1);return;}
        if(ray.settings.y>1.5){outColor=vec4(rayHit?vec3(.05,.8,.15):vec3(.5,.05,.7),1);return;}
        if(ray.settings.y>.5){outColor=vec4(1-exp(-rayRadiance),1);return;}
    }
#endif

    if (environmentLightingEnabled)
    {
        vec3 F0 =
            mix(
                vec3(0.04),
                baseColor,
                metallic
            );

        float NdotV =
            max(
                dot(
                    normal,
                    viewDirection
                ),
                0.001
            );

        vec3 fresnel =
            FresnelSchlickRoughness(
                NdotV,
                F0,
                roughness
            );

        vec3 diffuseWeight =
            (
                vec3(1.0) -
                fresnel
            ) *
            (
                1.0 -
                metallic
            );

        // -----------------------------------------------------
        // Diffuse IBL
        // -----------------------------------------------------

        vec3 irradiance =
            texture(
                irradianceMap,
                RotateEnvironment(normal)
            ).rgb;

        vec3 diffuseEnvironmentLighting =
            diffuseWeight *
            irradiance *
            baseColor;

        // -----------------------------------------------------
        // Specular IBL
        // -----------------------------------------------------

        vec3 reflectionDirection =
            normalize(
                reflect(
                    -viewDirection,
                    normal
                )
            );

        const float maxMipLevel =
            7.0;

        vec3 reflectedEnvironment =
            textureLod(
                prefilteredEnvironmentMap,
                RotateEnvironment(reflectionDirection),
                roughness *
                maxMipLevel
            ).rgb;

        vec2 environmentBRDF =
            texture(
                brdfLUT,
                vec2(
                    NdotV,
                    roughness
                )
            ).rg;

        vec3 specularEnvironmentLighting =
            reflectedEnvironment *
            (
                fresnel *
                environmentBRDF.x +
                environmentBRDF.y
            );
#ifdef ENABLE_RAY_QUERY
        // Rough output already includes the receiver BRDF/Fresnel in its estimator.
        if(useRay)specularEnvironmentLighting=material.properties.w>3.5?rayRadiance:rayRadiance*fresnel;
#endif

        // Screen-space AO affects indirect diffuse only. Existing material AO is unchanged.
        if(ubo.lightingSettings.z>.5) diffuseEnvironmentLighting*=texelFetch(screenAo,ivec2(gl_FragCoord.xy),0).r;
        int component = int(ubo.lightingSettings.y);
        environmentLighting = (component == 2 ? diffuseEnvironmentLighting :
            component == 3 ? specularEnvironmentLighting :
            diffuseEnvironmentLighting + specularEnvironmentLighting) * ambientOcclusion;
    }

    // =========================================================
    // Fallback ambient
    // =========================================================

    vec3 fallbackAmbient =
        baseColor *
        0.04 *
        ambientOcclusion *
        (
            1.0 -
            metallic
        );
#ifdef ENABLE_RAY_QUERY
    if(useRay && !environmentLightingEnabled)fallbackAmbient+=material.properties.w>3.5?rayRadiance:
        rayRadiance*FresnelSchlickRoughness(max(dot(normal,viewDirection),.001),mix(vec3(.04),baseColor,metallic),roughness);
#endif

    if(ubo.lightingSettings.z>.5) fallbackAmbient*=texelFetch(screenAo,ivec2(gl_FragCoord.xy),0).r;

    // =========================================================
    // Final lighting composition
    // =========================================================

    int lightingView = int(ubo.lightingSettings.y);
    vec3 hdrColor = vec3(0.0);
    if (lightingView == 0) {
        hdrColor = directLighting + (environmentLightingEnabled ? environmentLighting : fallbackAmbient) + emissive;
    } else if (lightingView == 1) {
        hdrColor = directLighting;
    } else {
        hdrColor = environmentLighting;
    }

    // Exposure is stored as exposure * 100 in shadowSettings.z.
    float exposure =
        max(
            float(
                ubo.shadowSettings.z
            ) /
            100.0,
            0.01
        );

    // Exponential tone mapping.
    // The swapchain uses an SRGB format, so no manual gamma
    // correction is applied here.
    vec3 mappedColor =
        vec3(1.0) -
        exp(
            -hdrColor *
            exposure
        );

    outColor =
        vec4(
            mappedColor,
            alpha
        );
}

#else
layout(local_size_x=8,local_size_y=8) in;
layout(set=2,binding=0,rgba32f) uniform writeonly image2D roughRawOutput;
layout(set=2,binding=6,rgba32f) uniform writeonly image2D roughHitOutput;
layout(set=2,binding=12,rgba32f) uniform writeonly image2D roughHitPositionOutput;
layout(set=2,binding=20,rgba32f) uniform writeonly image2D expectedHitPositionOutput;
vec4 expectedHitPosition=vec4(0);
// A deterministic ideal-direction query is a stable proxy for the reflection lobe.
// Never average unrelated sample normals or take the nearest of stochastic samples.
vec4 ReflectionHitGuide(vec3 world,vec3 normal,vec3 viewDirection,out vec4 hitPosition){
    hitPosition=vec4(0,0,0,-1);
    expectedHitPosition=vec4(0,0,0,-1);
    vec3 direction=normalize(reflect(-viewDirection,normal));
    rayQueryEXT query;
    rayQueryInitializeEXT(query,rayScene,0,255,world+normal*ray.settings.z,ray.settings.z,direction,ray.settings.w);
    ProceedMirror(query);
    if(rayQueryGetIntersectionTypeEXT(query,true)!=gl_RayQueryCommittedIntersectionTriangleEXT)
        return vec4(0,0,0,-1); // Environment; invalid receiver uses zero instead.
    RayTriangle triangle=rayTriangles[RayTriangleIndex(query)];
    vec2 bary=rayQueryGetIntersectionBarycentricsEXT(query,true);
    hitPosition=vec4(triangle.a.xyz*(1-bary.x-bary.y)+triangle.b.xyz*bary.x+triangle.c.xyz*bary.y,triangle.uv2.z>.5?2+triangle.uv2.w:1);
    expectedHitPosition=vec4(triangle.previousA.xyz*(1-bary.x-bary.y)+triangle.previousB.xyz*bary.x+triangle.previousC.xyz*bary.y,hitPosition.w);
    vec3 hitNormal=normalize(triangle.na.xyz*(1-bary.x-bary.y)+triangle.nb.xyz*bary.x+triangle.nc.xyz*bary.y);
    if(dot(hitNormal,direction)>0)hitNormal=-hitNormal;
    return vec4(hitNormal,rayQueryGetIntersectionTEXT(query,true));
}
layout(set=2,binding=3) uniform sampler2D roughNormal;
layout(set=2,binding=4) uniform sampler2D roughDepth;
layout(set=2,binding=5) uniform FilterCamera{
    mat4 inverseProjection;mat4 inverseView;ivec4 size;ivec4 sequence;
    mat4 previousViewProjection;ivec4 temporal;vec4 displayRegion,hitMotion,previousCamera;ivec4 sampling;vec4 reconstruction;
} filterCamera;
layout(set=2,binding=13,rgba32f) uniform writeonly image2D samplingOutput;
layout(set=2,binding=14) uniform sampler2D samplingHistory;
layout(set=2,binding=15) uniform sampler2D samplingGeometry;
layout(set=2,binding=16) uniform sampler2D samplingHit;
layout(set=2,binding=17) uniform sampler2D samplingHitPosition;
layout(set=2,binding=18) uniform sampler2D samplingMoments;
layout(set=2,binding=19,rgba32f) uniform writeonly image2D momentsOutput;
// Nearest, conservative history for statistics. Color reconstruction may use
// bilinear history independently; moments never combine unrelated surfaces.
bool SamplingHistory(vec3 world,float roughness,vec4 hit,vec4 surface,out ivec2 p){
    p=ivec2(0);
    if(filterCamera.sequence.w!=0 || filterCamera.sequence.y==0 || filterCamera.sequence.z==0)return false;
    vec3 expected=world;
    vec4 clip=filterCamera.previousViewProjection*vec4(world,1);
    bool rigid=filterCamera.hitMotion.w>.5 && surface.w>=2;
    if(rigid){
        vec3 previousHit=filterCamera.hitMotion.w>1.5?expectedHitPosition.xyz:surface.xyz-filterCamera.hitMotion.xyz;
        vec3 virtualHit=vec3(previousHit.x,-previousHit.y,previousHit.z);
        vec3 direction=virtualHit-filterCamera.previousCamera.xyz;
        if(previousHit.y<=0 || filterCamera.previousCamera.y<=0 || abs(direction.y)<=1e-6)return false;
        float t=-filterCamera.previousCamera.y/direction.y;
        if(t<=0 || t>=1)return false;
        expected=filterCamera.previousCamera.xyz+t*direction;
        clip=filterCamera.previousViewProjection*vec4(virtualHit,1);
    }
    if(clip.w<=0 || clip.z<0 || clip.z>clip.w)return false;
    vec2 uv=clip.xy/clip.w*.5+.5;
    if(any(lessThan(uv,vec2(0))) || any(greaterThanEqual(uv,vec2(1))))return false;
    p=ivec2(uv*vec2(filterCamera.size.xy));
    vec4 oldGeometry=texelFetch(samplingGeometry,p,0),oldColor=texelFetch(samplingHistory,p,0);
    float distanceToCamera=length(world-filterCamera.inverseView[3].xyz);
    if(oldGeometry.w<=0 || distance(expected,oldGeometry.xyz)>=.02+.002*distanceToCamera ||
       abs(abs(oldColor.a)-roughness)>=.001)return false;
    vec4 oldHit=texelFetch(samplingHit,p,0),oldSurface=texelFetch(samplingHitPosition,p,0);
    if(rigid)return oldSurface.w==surface.w && dot(hit.xyz,oldHit.xyz)>.95 &&
        distance(filterCamera.hitMotion.w>1.5?expectedHitPosition.xyz:surface.xyz-filterCamera.hitMotion.xyz,oldSurface.xyz)<.03+.005*distanceToCamera;
    // Material identity is checked even when hit-motion tracking is disabled.
    if(oldSurface.w!=surface.w)return false;
    return (hit.w<0 && oldHit.w<0) || (hit.w>0 && oldHit.w>0 &&
        dot(hit.xyz,oldHit.xyz)>.95 && abs(hit.w-oldHit.w)<.03*max(1.,hit.w));
}
shared uint samplingWeights[64];
shared uint samplingEligible[64];
void main(){
    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);
    bool inside=all(lessThan(pixel,filterCamera.size.xy));
    vec4 outputValue=vec4(0),hitGuide=vec4(0),hitPosition=vec4(0);
    vec4 guide=inside?texelFetch(roughNormal,pixel,0):vec4(0);
    float depth=inside?texelFetch(roughDepth,pixel,0).r:1;
    vec3 world=vec3(0),normal=vec3(0);float roughness=0;
    bool receiver=false;
    if(guide.w>0 && depth<1){
        vec2 uv=(vec2(pixel)+.5)/vec2(filterCamera.size.xy);
        vec4 view=filterCamera.inverseProjection*vec4(uv*2-1,depth,1);
        view/=view.w;
        world=(filterCamera.inverseView*view).xyz;
        normal=normalize(mat3(filterCamera.inverseView)*guide.xyz);
        // This demo's receivers are three fixed coplanar rectangles. Use the same
        // bounds as scene generation; other visible geometry must remain invalid.
        if(abs(world.y)<.002 && normal.y>.99 && world.x>=-4 && world.x<=4 && world.z>=-3 && world.z<=5){
            roughness=world.x< -1.33?.04:world.x<1.33?.27:.55;
            receiver=true;
        }
    }
    uint samples=uint(abs(filterCamera.size.w)),weight=0u;
    bool eligible=receiver && roughness>.1;
    bool temporalScore=filterCamera.sampling.x!=0 && filterCamera.sampling.y!=0;
    bool collectMoments=temporalScore || filterCamera.reconstruction.x>.5;
    ivec2 historyPixel=ivec2(0);vec4 previousMoments=vec4(0);bool validMoments=false;
    if(receiver && collectMoments){
        hitGuide=ray.settings.x>.5?ReflectionHitGuide(world,normal,normalize(ubo.cameraPosition.xyz-world),hitPosition):vec4(0,0,0,-1);
        if(eligible && SamplingHistory(world,roughness,hitGuide,hitPosition,historyPixel)){
            previousMoments=texelFetch(samplingMoments,historyPixel,0);
            validMoments=previousMoments.z>0;
        }
    }
    if(filterCamera.sampling.x!=0){
        if(eligible){
            // Importance uses only completed history, never this frame's samples.
            // Spatial luminance variance is a noise/detail proxy, not temporal variance.
            weight=8u;
            if(temporalScore){
                float variance=max(0.,previousMoments.y-previousMoments.x*previousMoments.x);
                float relativeDeviation=clamp(sqrt(variance)/(previousMoments.x+.02),0.,1.);
                float uncertainty=1.-clamp((previousMoments.z-1.)/7.,0.,1.);
                weight=validMoments?uint(clamp(1.+7.*relativeDeviation+5.*uncertainty+2.*roughness,1.,16.)):16u;
            }else if(filterCamera.sequence.w==0 && filterCamera.sequence.y!=0){
                vec4 oldGeometry=texelFetch(samplingGeometry,pixel,0);
                vec4 oldColor=texelFetch(samplingHistory,pixel,0);
                bool valid=oldGeometry.w>0 && distance(oldGeometry.xyz,world)<.03 &&
                    abs(abs(oldColor.a)-roughness)<.001;
                float sum=0,second=0,count=0;
                for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
                    ivec2 q=clamp(pixel+ivec2(x,y),ivec2(0),filterCamera.size.xy-1);
                    vec4 c=texelFetch(samplingHistory,q,0);
                    if(abs(abs(c.a)-roughness)>=.001)continue;
                    float l=dot(max(c.rgb,vec3(0)),vec3(.2126,.7152,.0722));
                    sum+=l;second+=l*l;count+=1;
                }
                float mean=sum/max(count,1.);
                float variance=max(0.,second/max(count,1.)-mean*mean);
                float contrast=clamp(sqrt(variance)/(mean+.02),0.,1.);
                float uncertainty=valid?1.-clamp((oldGeometry.w-1.)/7.,0.,1.):1.;
                weight=uint(clamp(1.+7.*contrast+5.*uncertainty+2.*roughness,1.,16.));
            }
        }
        uint lane=gl_LocalInvocationIndex;
        samplingWeights[lane]=weight;samplingEligible[lane]=eligible?1u:0u;
        barrier(); // All lanes, including edge lanes, participate.
        uint total=0u,prefix=0u,n=0u;
        // Rotate integer rounding order each phase; keep the tile total exact.
        uint rank=(lane+uint(filterCamera.sequence.x))%64u;
        for(uint j=0u;j<64u;++j){
            total+=samplingWeights[j];n+=samplingEligible[j];
            if((j+uint(filterCamera.sequence.x))%64u<rank)prefix+=samplingWeights[j];
        }
        uint extra=n*(samples-1u);
        if(eligible)samples=1u+extra*(prefix+weight)/max(total,1u)-extra*prefix/max(total,1u);
    }
    if(!inside)return;
    imageStore(samplingOutput,pixel,vec4(eligible?float(samples):0.,float(weight),eligible?1.:0.,float(abs(filterCamera.size.w))));
    if(receiver){
            vec3 radiance=vec3(0);
            bool hit=false;
            if(ray.settings.x>.5){
                float distance;
                radiance=TraceRoughReflection(world,normal,normalize(ubo.cameraPosition.xyz-world),
                                              roughness,vec3(.75,.77,.8),samples,filterCamera.size.w<0,uint(filterCamera.sequence.x),pixel,hit,distance);
            }
            if(!collectMoments)hitGuide=ray.settings.x>.5?
                ReflectionHitGuide(world,normal,normalize(ubo.cameraPosition.xyz-world),hitPosition):vec4(0,0,0,-1);
            outputValue=vec4(radiance,hit?roughness:-roughness);
    }
    imageStore(roughRawOutput,pixel,outputValue);
    imageStore(roughHitOutput,pixel,hitGuide);
    imageStore(roughHitPositionOutput,pixel,hitPosition);
    imageStore(expectedHitPositionOutput,pixel,expectedHitPosition);
    vec4 moments=vec4(0);
    if(eligible && collectMoments){
        float luminance=dot(max(outputValue.rgb,vec3(0)),vec3(.2126,.7152,.0722));
        float age=validMoments?min(previousMoments.z+1.,32.):1.;
        vec2 values=vec2(luminance,luminance*luminance);
        moments=vec4(validMoments?mix(previousMoments.xy,values,1./age):values,age,
                     validMoments?float(historyPixel.y*filterCamera.size.x+historyPixel.x+1):0.);
    }
    imageStore(momentsOutput,pixel,moments);
}
#endif
