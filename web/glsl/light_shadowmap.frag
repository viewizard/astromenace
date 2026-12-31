// directional & point light per pixel + shadow mapping with PCF + normal mapping
// (see gamedata/glsl/light_shadowmap.frag for desktop version)

uniform sampler2D Texture1, Texture2, NormalMap;
uniform int NeedMultitexture;
uniform int NeedNormalMapping;
uniform sampler2DShadow ShadowMap;
uniform float xPixelOffset;
uniform float yPixelOffset;

in vec3 pNormal; // already normalized
in vec3 pTangent;
in vec3 pBinormal;
in vec3 Vertex;
in vec2 TexCoord;
in vec4 ShadowTexCoord;

float lookup(vec2 offSet)
{
	// values are multiplied by w because textureProj does a W division for us
	return textureProj(ShadowMap,
			   ShadowTexCoord + vec4(offSet.x * xPixelOffset * ShadowTexCoord.w,
						 offSet.y * yPixelOffset * ShadowTexCoord.w,
						 0.0005, 0.0));
}

// u_Light[0] is directional, all other are point lights
vec4 direct_light(vec3 Normal, float Shadow)
{
	vec4 color = u_Material.Ambient * u_Light[0].Ambient;

	float NdotL = max(dot(Normal, normalize(u_Light[0].Position.xyz)), 0.0) * Shadow;
	if (NdotL > 0.0) {
		color += u_Material.Diffuse * u_Light[0].Diffuse * NdotL;
		float NdotHV = max(dot(Normal, u_Light[0].HalfVector), 0.0);
		// pow(0, 0) is undefined
		color += u_Material.Specular * u_Light[0].Specular *
			 pow(max(NdotHV, 0.0001), u_Material.Shininess) * Shadow;
	}

	return color;
}

vec4 point_light(int i, vec3 Normal)
{
	vec3 Direction = u_Light[i].Position.xyz - Vertex;
	float Dist = length(Direction);
	float NdotL = dot(Normal, Direction) / Dist;
	if (NdotL <= 0.0)
		return vec4(0.0);

	// calculate attenuations
	float att = 1.0 / dot(u_Light[i].Attenuation, vec3(1.0, Dist, Dist * Dist));
	float NdotHV = max(dot(Normal, u_Light[i].HalfVector), 0.0);
	return att * (u_Material.Diffuse * u_Light[i].Diffuse * NdotL +
		      u_Material.Ambient * u_Light[i].Ambient +
		      u_Material.Specular * u_Light[i].Specular *
		      pow(max(NdotHV, 0.0001), u_Material.Shininess));
}

vec4 all_lights(vec3 Normal, float Shadow)
{
	// global ambient, same as default gl_LightModel.ambient
	vec4 color = vec4(0.0, 0.0, 0.0, 1.0);
	color += vec4(0.2, 0.2, 0.2, 1.0) * u_Material.Ambient;

	if (u_LightsCount > 0)
		color += direct_light(Normal, Shadow);
	for (int i = 1; i < u_LightsCount; i++)
		color += point_light(i, Normal);

	return clamp(color, 0.0, 1.0);
}

void main()
{
	vec3 Normal = pNormal;
	if (NeedNormalMapping == 1) {
		mat3 TBN = mat3(pTangent, pBinormal, pNormal);
		Normal = normalize(TBN * normalize(texture(NormalMap, TexCoord).xyz * 2.0 - 1.0));
	}

	float Shadow = 1.0;

	// avoid counter shadow
	if (ShadowTexCoord.w > 1.0) {
		// 8x8 kernel PCF of desktop version, that cover [-3.5, 3.5] area.
		// Each lookup is already 2x2 PCF (linear filter), so 4x4 of them, two texels
		// apart, cover the same area and look almost the same.
		for (float y = -3.0; y <= 3.0; y += 2.0) {
			for (float x = -3.0; x <= 3.0; x += 2.0)
				Shadow += lookup(vec2(x, y)) * 4.0;
		}
		Shadow /= 64.0;
	}

	o_Color = all_lights(Normal, Shadow) * texture(Texture1, TexCoord);
	if (NeedMultitexture == 1)
		o_Color = clamp(o_Color + texture(Texture2, TexCoord), 0.0, 1.0);
	if (o_Color.a <= u_AlphaRef)
		discard;
}
