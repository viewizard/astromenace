// particle system
// (see gamedata/glsl/particle.vert for desktop version)

uniform vec3 CameraPoint;

out vec4 VertexColor;
out vec2 TexCoord;


void main(void)
{ 
	// texture's V coord. used as particle size data storage
	float ParticleSize = a_TexCoord0[1];

	vec3 nnTmp = normalize(CameraPoint - a_Vertex.xyz);

	// texture's U coord. used as particle number storage
	float VertexNum = a_TexCoord0[0];

	vec3 nnTmp2 = normalize(vec3(1.0, 1.0, -(nnTmp[0] + nnTmp[1]) / nnTmp[2]));

	vec4 Vertex;

	// calculate vertex position according to its number, in this way we calculate
	// particle rotation perpendicular to eyes point (in shader)
	// since we used texture's coord., restore proper texture's coord. values
	if ((VertexNum == 1.0) || (VertexNum == 3.0)) {
		vec3 nnTmp3 = cross(nnTmp, nnTmp2);
		nnTmp3 = normalize(nnTmp3);

		if (VertexNum == 1.0) {
			Vertex = a_Vertex + vec4(nnTmp3 * -ParticleSize * 1.5, 0.0);
			TexCoord[0] = 0.0;
			TexCoord[1] = 1.0;
		} else {
			// VertexNum == 3.0
			Vertex = a_Vertex + vec4(nnTmp3 * ParticleSize * 1.5, 0.0);
			TexCoord[0] = 1.0;
			TexCoord[1] = 0.0;
		}
	} else {
		if (VertexNum == 2.0) {
			Vertex = a_Vertex + vec4(nnTmp2 * ParticleSize * 1.5, 0.0);
			TexCoord[0] = 0.0;
			TexCoord[1] = 0.0;
		} else {
			// VertexNum == 4.0
			Vertex = a_Vertex + vec4(nnTmp2 * -ParticleSize * 1.5, 0.0);
			TexCoord[0] = 1.0;
			TexCoord[1] = 1.0;
		}
	}

	VertexColor = a_Color;
	gl_Position = u_ModelViewProjection * Vertex;
}
