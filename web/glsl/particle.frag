// particle system
// (see gamedata/glsl/particle.frag for desktop version)

uniform sampler2D ParticleTexture;

in vec4 VertexColor;
in vec2 TexCoord;


void main(void)
{
	o_Color = texture(ParticleTexture, TexCoord) * VertexColor;
	if (o_Color.a <= u_AlphaRef)
		discard;
}
