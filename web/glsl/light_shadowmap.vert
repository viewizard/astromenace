// directional & point light per pixel + shadow mapping with PCF + normal mapping
// (see gamedata/glsl/light_shadowmap.vert for desktop version)

uniform int NeedNormalMapping;

out vec3 pNormal; // already normalized
out vec3 pTangent;
out vec3 pBinormal;
out vec3 Vertex;
out vec2 TexCoord;
out vec4 ShadowTexCoord;


void main()
{
	pNormal = normalize(u_NormalMatrix * a_Normal);
	pTangent = vec3(0.0);
	pBinormal = vec3(0.0);
	// calculate Tangent and Binormal
	if (NeedNormalMapping == 1) {
		vec3 vTangent = vec3(a_TexCoord1.st, a_TexCoord2.s);
		pTangent = normalize(u_NormalMatrix * vTangent);
		pBinormal = normalize(u_NormalMatrix * (cross(a_Normal, vTangent) * a_TexCoord2.t));
	}

	Vertex = vec3(u_ModelView * a_Vertex);

	gl_Position = u_ModelViewProjection * a_Vertex;
	TexCoord = (u_TextureMatrix[0] * a_TexCoord0).st;

	// setup shadow map by texture's matrix
	ShadowTexCoord = u_TextureMatrix[2] * u_ModelView * a_Vertex;
}
