// directional & point light per pixel + geometry modification during explosion
// (see gamedata/glsl/light_explosion.vert for desktop version)

// explosion's parameters
uniform float SpeedData1;
uniform float SpeedData2;

out vec3 Normal; // already normalized
out vec3 Vertex;
out vec2 TexCoord;


void main()
{
	// calculate current vertex location
	vec3 CenterPoint = vec3(a_TexCoord1.xy, a_TexCoord2.x);
	float Speed = a_TexCoord2.y;
	vec4 VertexData = a_Vertex + vec4(CenterPoint * Speed * SpeedData2, 0.0);
	// move it to triangle's center
	VertexData = VertexData + vec4((CenterPoint - a_Vertex.xyz) * (1.0 - SpeedData1), 0.0);

	Vertex = vec3(u_ModelView * VertexData);
	Normal = normalize(u_NormalMatrix * a_Normal);

	gl_Position = u_ModelViewProjection * VertexData;
	TexCoord = a_TexCoord0.st;
}
