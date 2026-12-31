/****************************************************************************

    AstroMenace
    Hardcore 3D space scroll-shooter with spaceship upgrade possibilities.
    Copyright (C) 2006-2025 Mikhail Kurinnoi, Viewizard


    AstroMenace is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    AstroMenace is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with AstroMenace. If not, see <https://www.gnu.org/licenses/>.


    Website: https://viewizard.com/
    Project: https://github.com/viewizard/astromenace
    E-mail: viewizard@viewizard.com

*****************************************************************************/

/*
See shim.h for what this is about.

Vertex attributes have the same location in all shaders:
0 - vertex, 1 - normal, 2 - color, 3, 4, 5 - texture coordinates.
Shader sources are prepended with attributes and uniforms that replace
the gl_* built-in variables of GLSL 1.20 (see Prelude).

Important! Don't include opengl.h here, we need the real WebGL functions.
*/

#ifdef __EMSCRIPTEN__

#include "../../base.h"
#include <GLES3/gl3.h>
#include <cmath>
#include <cstring>
#include "shim.h"
// we are the one, who need original names
#undef glEnable
#undef glDisable
#undef glGetIntegerv
#undef glGetFloatv
#undef glViewport
#undef glBlendFunc
#undef glClear
#undef glBindTexture
#undef glDeleteTextures
#undef glTexParameteri
#undef glTexImage2D
#undef glDrawArrays
#undef glDrawElements

namespace viewizard {
namespace gles {

namespace {

// legacy constants, that OpenGL ES headers don't provide
enum : GLenum {
    LEGACY_ALPHA_TEST = 0x0BC0,
    LEGACY_LIGHTING = 0x0B50,
    LEGACY_LIGHT0 = 0x4000,
    LEGACY_MULTISAMPLE = 0x809D,
    LEGACY_MODELVIEW = 0x1700,
    LEGACY_PROJECTION = 0x1701,
    LEGACY_TEXTURE = 0x1702,
    LEGACY_MODELVIEW_MATRIX = 0x0BA6,
    LEGACY_PROJECTION_MATRIX = 0x0BA7,
    LEGACY_TEXTURE_MATRIX = 0x0BA8,
    LEGACY_MAX_LIGHTS = 0x0D31,
    LEGACY_AMBIENT = 0x1200,
    LEGACY_DIFFUSE = 0x1201,
    LEGACY_SPECULAR = 0x1202,
    LEGACY_POSITION = 0x1203,
    LEGACY_CONSTANT_ATTENUATION = 0x1207,
    LEGACY_LINEAR_ATTENUATION = 0x1208,
    LEGACY_QUADRATIC_ATTENUATION = 0x1209,
    LEGACY_SHININESS = 0x1601,
    LEGACY_VERTEX_ARRAY = 0x8074,
    LEGACY_NORMAL_ARRAY = 0x8075,
    LEGACY_COLOR_ARRAY = 0x8076,
    LEGACY_TEXTURE_COORD_ARRAY = 0x8078,
    LEGACY_TEXTURE_ENV_MODE = 0x2200,
    LEGACY_MODULATE = 0x2100,
    LEGACY_DECAL = 0x2101,
    LEGACY_COMBINE = 0x8570,
    LEGACY_COMBINE_RGB = 0x8571,
    LEGACY_ADD = 0x0104,
    LEGACY_CLAMP_TO_BORDER = 0x812D,
    LEGACY_MIRROR_CLAMP_TO_EDGE = 0x8743,
    LEGACY_DEPTH_TEXTURE_MODE = 0x884B,
    LEGACY_TEXTURE_WIDTH = 0x1000
};

constexpr unsigned MAX_UNITS{4};
constexpr unsigned MAX_TEXTURE_MATRICES{3};
constexpr unsigned MAX_LIGHTS{8}; // the game use up to 7: 1 directional + 6 point lights
constexpr unsigned MAX_ATTRIBS{6};
constexpr unsigned STREAM_BUFFERS{64};

const char *VertexPrelude = R"(#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec4 a_Vertex;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec4 a_Color;
layout(location = 3) in vec4 a_TexCoord0;
layout(location = 4) in vec4 a_TexCoord1;
layout(location = 5) in vec4 a_TexCoord2;
uniform mat4 u_ModelView;
uniform mat4 u_ModelViewProjection;
uniform mat3 u_NormalMatrix;
uniform mat4 u_TextureMatrix[3];
#line 1
)";

const char *FragmentPrelude = R"(#version 300 es
precision highp float;
precision highp int;
precision highp sampler2DShadow;
struct sMaterial {
	vec4 Ambient;
	vec4 Diffuse;
	vec4 Specular;
	float Shininess;
};
struct sLight {
	vec4 Ambient;
	vec4 Diffuse;
	vec4 Specular;
	vec4 Position;
	vec3 HalfVector;
	vec3 Attenuation; // constant, linear, quadratic
};
uniform sMaterial u_Material;
uniform sLight u_Light[8];
uniform int u_LightsCount;
uniform float u_AlphaRef; // alpha test: discard less or equal, disabled if less than zero
out vec4 o_Color;
#line 1
)";

const char *FixedVertexShader = R"(
out vec4 v_Color;
out vec2 v_TexCoord0;
out vec2 v_TexCoord1;
void main()
{
	v_Color = a_Color;
	v_TexCoord0 = (u_TextureMatrix[0] * a_TexCoord0).st;
	v_TexCoord1 = (u_TextureMatrix[1] * a_TexCoord1).st;
	gl_Position = u_ModelViewProjection * a_Vertex;
}
)";

// Texture unit's mode: 0 - disabled, 1 - modulate, 2 - decal, 3 - combine with RGB add.
const char *FixedFragmentShader = R"(
uniform sampler2D u_Texture0;
uniform sampler2D u_Texture1;
uniform int u_Mode0;
uniform int u_Mode1;
in vec4 v_Color;
in vec2 v_TexCoord0;
in vec2 v_TexCoord1;
vec4 apply(int mode, vec4 previous, vec4 tex)
{
	if (mode == 1)
		return previous * tex;
	if (mode == 2)
		return vec4(mix(previous.rgb, tex.rgb, tex.a), previous.a);
	return vec4(min(previous.rgb + tex.rgb, 1.0), previous.a * tex.a);
}
void main()
{
	vec4 color = clamp(v_Color, 0.0, 1.0);
	if (u_Mode0 != 0)
		color = apply(u_Mode0, color, texture(u_Texture0, v_TexCoord0));
	if (u_Mode1 != 0)
		color = apply(u_Mode1, color, texture(u_Texture1, v_TexCoord1));
	if (color.a <= u_AlphaRef)
		discard;
	o_Color = color;
}
)";

struct sMatrix {
    float m[16]{1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f};
};

// Matrix stack. 'Version' is changed each time, when the current matrix changes.
struct sMatrixStack {
    std::vector<sMatrix> Stack{sMatrix{}};
    unsigned Version{1};
};

struct sLightState {
    float Ambient[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float Diffuse[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float Specular[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float Position[4]{0.0f, 0.0f, 1.0f, 0.0f}; // in eye space
    float Attenuation[3]{1.0f, 0.0f, 0.0f};
    bool Enabled{false};
    unsigned Version{1};
};

struct sMaterialState {
    float Ambient[4]{0.2f, 0.2f, 0.2f, 1.0f};
    float Diffuse[4]{0.8f, 0.8f, 0.8f, 1.0f};
    float Specular[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float Shininess{0.0f};
    unsigned Version{1};
};

struct sTextureUnit {
    bool Enabled{false};
    GLuint Texture{0};
    GLint EnvMode{LEGACY_MODULATE};
};

struct sClientArray {
    bool Enabled{false};
    bool FromClient{false};
    GLint Size{4};
    GLsizei Stride{0};
    const uint8_t *Pointer{nullptr};
};

struct sEnableState {
    bool CullFace{false};
    bool DepthTest{false};
    bool Blend{false};
    bool PolygonOffset{false};
    bool AlphaTest{false};
    std::array<bool, MAX_UNITS> Textures{};
};

// Shader program: uniforms locations + what was uploaded last time.
struct sProgram {
    struct sLightLocations {
        GLint Ambient, Diffuse, Specular, Position, HalfVector, Attenuation;
    };

    GLint ModelView{-1};
    GLint ModelViewProjection{-1};
    GLint NormalMatrix{-1};
    std::array<GLint, MAX_TEXTURE_MATRICES> TextureMatrix{};
    GLint AlphaRef{-1};
    GLint LightsCount{-1};
    GLint MaterialAmbient{-1};
    GLint MaterialDiffuse{-1};
    GLint MaterialSpecular{-1};
    GLint MaterialShininess{-1};
    std::array<sLightLocations, MAX_LIGHTS> Lights{};

    unsigned ModelViewVersion{0};
    unsigned ProjectionVersion{0};
    std::array<unsigned, MAX_TEXTURE_MATRICES> TextureMatrixVersion{};
    float AlphaRefValue{-2.0f};
    int LightsCountValue{-1};
    unsigned MaterialVersion{0};
    std::array<unsigned, MAX_LIGHTS> LightVersion{};

    // cache for uniforms, that were set by caller
    std::unordered_map<GLint, std::array<float, 3>> Values{};
};

struct sContext {
    sMatrixStack ModelView{};
    sMatrixStack Projection{};
    std::array<sMatrixStack, MAX_UNITS> Texture{};
    GLenum MatrixMode{LEGACY_MODELVIEW};

    std::array<sLightState, MAX_LIGHTS> Lights{};
    sMaterialState Material{};
    float Color[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float AlphaRef{0.0f};

    sEnableState Enabled{};
    std::vector<sEnableState> EnabledStack{};

    std::array<sTextureUnit, MAX_UNITS> Units{};
    unsigned ActiveUnit{0};
    unsigned ActiveClientUnit{0};
    // size of 0 level
    std::unordered_map<GLuint, std::array<GLsizei, 2>> TextureSizes{};

    std::array<sClientArray, MAX_ATTRIBS> Arrays{};
    GLuint ArrayBuffer{0};
    GLuint VertexArray{0};
    int ClientVertexCount{0};
    std::array<GLuint, STREAM_BUFFERS> StreamBuffers{};
    unsigned CurrentStreamBuffer{0};

    GLint Viewport[4]{0, 0, 0, 0};
    GLenum BlendSrc{GL_ONE};
    GLenum BlendDst{GL_ZERO};

    std::unordered_map<GLuint, sProgram> Programs{};
    std::unordered_map<GLuint, GLenum> ShaderTypes{};
    GLuint CurrentProgram{0};       // requested by caller, 0 for fixed-function pipeline
    GLuint RealProgram{0};          // really used now
    sProgram *RealProgramData{nullptr};
    GLuint FixedProgram{0};
    GLint FixedMode[2]{-1, -1};
    int FixedModeValue[2]{-1, -1};
};

sContext Context{};


void Multiply(const float *a, const float *b, float *Result)
{
    float tmp[16];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            tmp[i * 4 + j] = a[j] * b[i * 4] +
                             a[4 + j] * b[i * 4 + 1] +
                             a[8 + j] * b[i * 4 + 2] +
                             a[12 + j] * b[i * 4 + 3];
        }
    }
    memcpy(Result, tmp, sizeof(tmp));
}

sMatrixStack &CurrentStack()
{
    switch (Context.MatrixMode) {
    case LEGACY_PROJECTION:
        return Context.Projection;
    case LEGACY_TEXTURE:
        return Context.Texture[Context.ActiveUnit];
    default:
        return Context.ModelView;
    }
}

void UploadNormalMatrix(GLint Location, const float *m)
{
    // transposed inverse of the upper left 3x3
    float c00 = m[5] * m[10] - m[9] * m[6];
    float c01 = m[9] * m[2] - m[1] * m[10];
    float c02 = m[1] * m[6] - m[5] * m[2];
    float Det = m[0] * c00 + m[4] * c01 + m[8] * c02;
    float InvDet = (Det != 0.0f) ? 1.0f / Det : 1.0f;

    float Normal[9]{
        c00 * InvDet,
        (m[8] * m[6] - m[4] * m[10]) * InvDet,
        (m[4] * m[9] - m[8] * m[5]) * InvDet,
        c01 * InvDet,
        (m[0] * m[10] - m[8] * m[2]) * InvDet,
        (m[8] * m[1] - m[0] * m[9]) * InvDet,
        c02 * InvDet,
        (m[4] * m[2] - m[0] * m[6]) * InvDet,
        (m[0] * m[5] - m[4] * m[1]) * InvDet};
    glUniformMatrix3fv(Location, 1, GL_FALSE, Normal);
}

GLuint CompileFixedShader(GLenum Type, const char *Prelude, const char *Source)
{
    GLuint Shader = glCreateShader(Type);
    const char *Sources[2]{Prelude, Source};
    glShaderSource(Shader, 2, Sources, nullptr);
    glCompileShader(Shader);
    GLint Status{0};
    glGetShaderiv(Shader, GL_COMPILE_STATUS, &Status);
    if (!Status) {
        char Log[1024]{};
        glGetShaderInfoLog(Shader, sizeof(Log), nullptr, Log);
        std::cerr << __func__ << "(): " << Log << "\n";
    }
    return Shader;
}

void FindLocations(GLuint Program)
{
    sProgram Data{};
    Data.ModelView = glGetUniformLocation(Program, "u_ModelView");
    Data.ModelViewProjection = glGetUniformLocation(Program, "u_ModelViewProjection");
    Data.NormalMatrix = glGetUniformLocation(Program, "u_NormalMatrix");
    for (unsigned i = 0; i < MAX_TEXTURE_MATRICES; i++) {
        Data.TextureMatrix[i] = glGetUniformLocation(Program, ("u_TextureMatrix[" + std::to_string(i) + "]").c_str());
    }
    Data.AlphaRef = glGetUniformLocation(Program, "u_AlphaRef");
    Data.LightsCount = glGetUniformLocation(Program, "u_LightsCount");
    Data.MaterialAmbient = glGetUniformLocation(Program, "u_Material.Ambient");
    Data.MaterialDiffuse = glGetUniformLocation(Program, "u_Material.Diffuse");
    Data.MaterialSpecular = glGetUniformLocation(Program, "u_Material.Specular");
    Data.MaterialShininess = glGetUniformLocation(Program, "u_Material.Shininess");
    for (unsigned i = 0; i < MAX_LIGHTS; i++) {
        const std::string Name{"u_Light[" + std::to_string(i) + "]."};
        Data.Lights[i].Ambient = glGetUniformLocation(Program, (Name + "Ambient").c_str());
        Data.Lights[i].Diffuse = glGetUniformLocation(Program, (Name + "Diffuse").c_str());
        Data.Lights[i].Specular = glGetUniformLocation(Program, (Name + "Specular").c_str());
        Data.Lights[i].Position = glGetUniformLocation(Program, (Name + "Position").c_str());
        Data.Lights[i].HalfVector = glGetUniformLocation(Program, (Name + "HalfVector").c_str());
        Data.Lights[i].Attenuation = glGetUniformLocation(Program, (Name + "Attenuation").c_str());
    }
    Context.Programs[Program] = Data;
}

void SwitchProgram(GLuint Program)
{
    if (Context.RealProgram == Program && Context.RealProgramData) {
        return;
    }
    glUseProgram(Program);
    Context.RealProgram = Program;
    // pointers to std::unordered_map elements are valid until element is erased
    Context.RealProgramData = &Context.Programs[Program];
}

int UnitMode(const sTextureUnit &Unit)
{
    if (!Unit.Enabled || !Unit.Texture) {
        return 0;
    }
    switch (Unit.EnvMode) {
    case LEGACY_DECAL:
        return 2;
    case LEGACY_COMBINE: // we use it with GL_ADD only
        return 3;
    default:
        return 1;
    }
}

void UseFixedProgram()
{
    if (!Context.FixedProgram) {
        GLuint Vertex = CompileFixedShader(GL_VERTEX_SHADER, VertexPrelude, FixedVertexShader);
        GLuint Fragment = CompileFixedShader(GL_FRAGMENT_SHADER, FragmentPrelude, FixedFragmentShader);
        Context.FixedProgram = glCreateProgram();
        glAttachShader(Context.FixedProgram, Vertex);
        glAttachShader(Context.FixedProgram, Fragment);
        glLinkProgram(Context.FixedProgram);
        glDeleteShader(Vertex);
        glDeleteShader(Fragment);
        FindLocations(Context.FixedProgram);
        SwitchProgram(Context.FixedProgram);
        glUniform1i(glGetUniformLocation(Context.FixedProgram, "u_Texture0"), 0);
        glUniform1i(glGetUniformLocation(Context.FixedProgram, "u_Texture1"), 1);
        Context.FixedMode[0] = glGetUniformLocation(Context.FixedProgram, "u_Mode0");
        Context.FixedMode[1] = glGetUniformLocation(Context.FixedProgram, "u_Mode1");
    }

    SwitchProgram(Context.FixedProgram);
    for (unsigned i = 0; i < 2; i++) {
        int Mode = UnitMode(Context.Units[i]);
        if (Context.FixedModeValue[i] != Mode) {
            Context.FixedModeValue[i] = Mode;
            glUniform1i(Context.FixedMode[i], Mode);
        }
    }
}

void UploadLight(sProgram &Program, unsigned Num)
{
    const sLightState &Light = Context.Lights[Num];
    if (Program.LightVersion[Num] == Light.Version) {
        return;
    }
    Program.LightVersion[Num] = Light.Version;

    const auto &Locations = Program.Lights[Num];
    glUniform4fv(Locations.Ambient, 1, Light.Ambient);
    glUniform4fv(Locations.Diffuse, 1, Light.Diffuse);
    glUniform4fv(Locations.Specular, 1, Light.Specular);
    glUniform4fv(Locations.Position, 1, Light.Position);
    glUniform3fv(Locations.Attenuation, 1, Light.Attenuation);

    // same as gl_LightSource[].halfVector: between direction to the light and direction to the viewer
    float Half[3]{Light.Position[0], Light.Position[1], Light.Position[2]};
    float Length = std::sqrt(Half[0] * Half[0] + Half[1] * Half[1] + Half[2] * Half[2]);
    if (Length > 0.0f) {
        Half[0] /= Length;
        Half[1] /= Length;
        Half[2] /= Length;
    }
    Half[2] += 1.0f;
    Length = std::sqrt(Half[0] * Half[0] + Half[1] * Half[1] + Half[2] * Half[2]);
    if (Length > 0.0f) {
        Half[0] /= Length;
        Half[1] /= Length;
        Half[2] /= Length;
    }
    glUniform3fv(Locations.HalfVector, 1, Half);
}

void PrepareProgram()
{
    if (Context.CurrentProgram) {
        SwitchProgram(Context.CurrentProgram);
    } else {
        UseFixedProgram();
    }

    sProgram &Program = *Context.RealProgramData;

    if (Program.ModelViewVersion != Context.ModelView.Version
        || Program.ProjectionVersion != Context.Projection.Version) {
        const float *ModelView = Context.ModelView.Stack.back().m;
        float ModelViewProjection[16];
        Multiply(Context.Projection.Stack.back().m, ModelView, ModelViewProjection);
        glUniformMatrix4fv(Program.ModelViewProjection, 1, GL_FALSE, ModelViewProjection);

        if (Program.ModelViewVersion != Context.ModelView.Version) {
            if (Program.ModelView != -1) {
                glUniformMatrix4fv(Program.ModelView, 1, GL_FALSE, ModelView);
            }
            if (Program.NormalMatrix != -1) {
                UploadNormalMatrix(Program.NormalMatrix, ModelView);
            }
        }
        Program.ModelViewVersion = Context.ModelView.Version;
        Program.ProjectionVersion = Context.Projection.Version;
    }

    for (unsigned i = 0; i < MAX_TEXTURE_MATRICES; i++) {
        if (Program.TextureMatrix[i] != -1
            && Program.TextureMatrixVersion[i] != Context.Texture[i].Version) {
            Program.TextureMatrixVersion[i] = Context.Texture[i].Version;
            glUniformMatrix4fv(Program.TextureMatrix[i], 1, GL_FALSE, Context.Texture[i].Stack.back().m);
        }
    }

    float AlphaRef = Context.Enabled.AlphaTest ? Context.AlphaRef : -1.0f;
    if (Program.AlphaRef != -1 && Program.AlphaRefValue != AlphaRef) {
        Program.AlphaRefValue = AlphaRef;
        glUniform1f(Program.AlphaRef, AlphaRef);
    }

    if (Program.LightsCount == -1) {
        return;
    }

    if (Program.MaterialVersion != Context.Material.Version) {
        Program.MaterialVersion = Context.Material.Version;
        glUniform4fv(Program.MaterialAmbient, 1, Context.Material.Ambient);
        glUniform4fv(Program.MaterialDiffuse, 1, Context.Material.Diffuse);
        glUniform4fv(Program.MaterialSpecular, 1, Context.Material.Specular);
        glUniform1f(Program.MaterialShininess, Context.Material.Shininess);
    }

    // lights are always enabled in a row, starting from the first
    int LightsCount{0};
    while (LightsCount < static_cast<int>(MAX_LIGHTS) && Context.Lights[LightsCount].Enabled) {
        UploadLight(Program, LightsCount);
        LightsCount++;
    }
    if (Program.LightsCountValue != LightsCount) {
        Program.LightsCountValue = LightsCount;
        glUniform1i(Program.LightsCount, LightsCount);
    }
}

// Upload client side arrays, if we have any. Arrays are always interleaved.
void PrepareClientArrays(int VertexCount)
{
    // vertex array object have all we need, only color could be missed
    const uint8_t *Start{nullptr};
    GLsizei Stride{0};
    if (!Context.VertexArray) {
        for (const auto &Array : Context.Arrays) {
            if (Array.Enabled && Array.FromClient && (!Start || Array.Pointer < Start)) {
                Start = Array.Pointer;
                Stride = Array.Stride;
            }
        }
    }

    if (Start) {
        if (!Context.StreamBuffers[0]) {
            glGenBuffers(STREAM_BUFFERS, Context.StreamBuffers.data());
        }
        Context.CurrentStreamBuffer = (Context.CurrentStreamBuffer + 1) % STREAM_BUFFERS;
        glBindBuffer(GL_ARRAY_BUFFER, Context.StreamBuffers[Context.CurrentStreamBuffer]);
        glBufferData(GL_ARRAY_BUFFER, VertexCount * Stride, Start, GL_STREAM_DRAW);
        for (unsigned i = 0; i < MAX_ATTRIBS; i++) {
            const auto &Array = Context.Arrays[i];
            if (Array.Enabled && Array.FromClient) {
                glVertexAttribPointer(i, Array.Size, GL_FLOAT, GL_FALSE, Array.Stride,
                                      reinterpret_cast<const void *>(Array.Pointer - Start));
            }
        }
        glBindBuffer(GL_ARRAY_BUFFER, Context.ArrayBuffer);
    }

    glVertexAttrib4fv(2, Context.Color);
}

void SetPointer(unsigned Attrib, GLint Size, GLsizei Stride, const void *Pointer)
{
    // part of vertex array object, always with buffer
    if (Context.VertexArray) {
        glVertexAttribPointer(Attrib, Size, GL_FLOAT, GL_FALSE, Stride, Pointer);
        return;
    }

    auto &Array = Context.Arrays[Attrib];
    Array.Size = Size;
    Array.Stride = Stride;
    Array.Pointer = static_cast<const uint8_t *>(Pointer);
    Array.FromClient = !Context.ArrayBuffer;

    if (!Array.FromClient) {
        glVertexAttribPointer(Attrib, Size, GL_FLOAT, GL_FALSE, Stride, Pointer);
    }
}

int ArrayAttrib(GLenum Array)
{
    switch (Array) {
    case LEGACY_VERTEX_ARRAY:
        return 0;
    case LEGACY_NORMAL_ARRAY:
        return 1;
    case LEGACY_COLOR_ARRAY:
        return 2;
    default:
        return 3 + static_cast<int>(Context.ActiveClientUnit);
    }
}

void SetEnabled(bool &Current, bool Status, GLenum Cap)
{
    if (Current == Status) {
        return;
    }
    Current = Status;
    if (Status) {
        glEnable(Cap);
    } else {
        glDisable(Cap);
    }
}

void SetCap(GLenum Cap, bool Status)
{
    switch (Cap) {
    case GL_CULL_FACE:
        SetEnabled(Context.Enabled.CullFace, Status, Cap);
        break;
    case GL_DEPTH_TEST:
        SetEnabled(Context.Enabled.DepthTest, Status, Cap);
        break;
    case GL_BLEND:
        SetEnabled(Context.Enabled.Blend, Status, Cap);
        break;
    case GL_POLYGON_OFFSET_FILL:
        SetEnabled(Context.Enabled.PolygonOffset, Status, Cap);
        break;
    case GL_TEXTURE_2D:
        Context.Units[Context.ActiveUnit].Enabled = Status;
        break;
    case LEGACY_ALPHA_TEST:
        Context.Enabled.AlphaTest = Status;
        break;
    case LEGACY_LIGHTING: // only our shaders care about lights
    case LEGACY_MULTISAMPLE: // always enabled in OpenGL ES
        break;
    default:
        if (Cap >= LEGACY_LIGHT0 && Cap < LEGACY_LIGHT0 + MAX_LIGHTS) {
            Context.Lights[Cap - LEGACY_LIGHT0].Enabled = Status;
        } else {
            std::cerr << __func__ << "(): " << "not supported: " << Cap << "\n";
        }
        break;
    }
}

/*
 * Functions, that caller get by GetProcAddress().
 */

void ActiveTexture(GLenum Texture)
{
    unsigned Unit = Texture - GL_TEXTURE0;
    assert(Unit < MAX_UNITS);
    if (Context.ActiveUnit != Unit) {
        Context.ActiveUnit = Unit;
        glActiveTexture(Texture);
    }
}

void ClientActiveTexture(GLenum Texture)
{
    Context.ActiveClientUnit = Texture - GL_TEXTURE0;
    assert(3 + Context.ActiveClientUnit < MAX_ATTRIBS);
}

void BindBuffer(GLenum Target, GLuint Buffer)
{
    if (Target == GL_ARRAY_BUFFER) {
        Context.ArrayBuffer = Buffer;
    }
    glBindBuffer(Target, Buffer);
}

void BindVertexArray(GLuint Array)
{
    Context.VertexArray = Array;
    glBindVertexArray(Array);
}

GLuint CreateShader(GLenum Type)
{
    GLuint Shader = glCreateShader(Type);
    Context.ShaderTypes[Shader] = Type;
    return Shader;
}

void ShaderSource(GLuint Shader, GLsizei Count, const GLchar *const *Strings, const GLint *Lengths)
{
    std::string Source{Context.ShaderTypes[Shader] == GL_VERTEX_SHADER ? VertexPrelude : FragmentPrelude};
    for (GLsizei i = 0; i < Count; i++) {
        if (Lengths && Lengths[i] >= 0) {
            Source.append(Strings[i], Lengths[i]);
        } else {
            Source.append(Strings[i]);
        }
    }
    const GLchar *tmpSource = Source.c_str();
    glShaderSource(Shader, 1, &tmpSource, nullptr);
}

void DeleteShader(GLuint Shader)
{
    Context.ShaderTypes.erase(Shader);
    glDeleteShader(Shader);
}

void LinkProgram(GLuint Program)
{
    glLinkProgram(Program);
    FindLocations(Program);
    if (Context.RealProgram == Program) {
        Context.RealProgramData = nullptr;
    }
}

void DeleteProgram(GLuint Program)
{
    if (Context.RealProgram == Program) {
        Context.RealProgram = 0;
        Context.RealProgramData = nullptr;
        glUseProgram(0);
    }
    if (Context.CurrentProgram == Program) {
        Context.CurrentProgram = 0;
    }
    Context.Programs.erase(Program);
    glDeleteProgram(Program);
}

void UseProgram(GLuint Program)
{
    Context.CurrentProgram = Program;
    // 0 is for the fixed-function pipeline, we will care about it on draw
    if (Program) {
        SwitchProgram(Program);
    }
}

// Return true, if this value is already set.
bool SameValue(GLint Location, float a, float b = 0.0f, float c = 0.0f)
{
    if (Location == -1 || !Context.RealProgramData) {
        return true;
    }
    const std::array<float, 3> New{{a, b, c}};
    auto Result = Context.RealProgramData->Values.emplace(Location, New);
    if (!Result.second) {
        if (Result.first->second == New) {
            return true;
        }
        Result.first->second = New;
    }
    return false;
}

void Uniform1i(GLint Location, GLint Value)
{
    if (!SameValue(Location, static_cast<float>(Value))) {
        glUniform1i(Location, Value);
    }
}

void Uniform1f(GLint Location, GLfloat Value)
{
    if (!SameValue(Location, Value)) {
        glUniform1f(Location, Value);
    }
}

void Uniform3f(GLint Location, GLfloat a, GLfloat b, GLfloat c)
{
    if (!SameValue(Location, a, b, c)) {
        glUniform3f(Location, a, b, c);
    }
}

void RenderbufferStorageMultisample(GLenum Target, GLsizei Samples, GLenum Format, GLsizei Width, GLsizei Height)
{
    // OpenGL ES need formats with size
    if (Format == GL_RGBA) {
        Format = GL_RGBA8;
    } else if (Format == GL_DEPTH_COMPONENT) {
        Format = GL_DEPTH_COMPONENT24;
    }
    glRenderbufferStorageMultisample(Target, Samples, Format, Width, Height);
}

void BlitFramebuffer(GLint SrcX0, GLint SrcY0, GLint SrcX1, GLint SrcY1,
                     GLint DstX0, GLint DstY0, GLint DstX1, GLint DstY1,
                     GLbitfield Mask, [[gnu::unused]] GLenum Filter)
{
    // size is always the same for us, and only GL_NEAREST allowed for multisample
    glBlitFramebuffer(SrcX0, SrcY0, SrcX1, SrcY1, DstX0, DstY0, DstX1, DstY1, Mask, GL_NEAREST);
}

} // unnamed namespace


void Reset()
{
    Context = sContext{};
    Context.Lights[0].Diffuse[0] = Context.Lights[0].Diffuse[1] = Context.Lights[0].Diffuse[2] = 1.0f;
    Context.Lights[0].Specular[0] = Context.Lights[0].Specular[1] = Context.Lights[0].Specular[2] = 1.0f;
    glGetIntegerv(GL_VIEWPORT, Context.Viewport);
}

void *GetProcAddress(const char *Name)
{
#define ORIGINAL(name) {"gl" #name, reinterpret_cast<void *>(::gl##name)}
#define REPLACED(name) {"gl" #name, reinterpret_cast<void *>(name)}
    static const std::unordered_map<std::string, void *> Functions{
        // OpenGL 1.3
        REPLACED(ActiveTexture),
        REPLACED(ClientActiveTexture),
        // OpenGL 1.5
        REPLACED(BindBuffer),
        ORIGINAL(DeleteBuffers),
        ORIGINAL(GenBuffers),
        ORIGINAL(IsBuffer),
        ORIGINAL(BufferData),
        // OpenGL 2.0
        ORIGINAL(AttachShader),
        ORIGINAL(BindAttribLocation),
        ORIGINAL(CompileShader),
        ORIGINAL(CreateProgram),
        REPLACED(CreateShader),
        REPLACED(DeleteProgram),
        REPLACED(DeleteShader),
        ORIGINAL(DetachShader),
        ORIGINAL(GetActiveAttrib),
        ORIGINAL(GetActiveUniform),
        ORIGINAL(GetAttachedShaders),
        ORIGINAL(GetAttribLocation),
        ORIGINAL(GetProgramiv),
        ORIGINAL(GetProgramInfoLog),
        ORIGINAL(GetShaderiv),
        ORIGINAL(GetShaderInfoLog),
        ORIGINAL(GetShaderSource),
        ORIGINAL(GetUniformLocation),
        ORIGINAL(GetUniformfv),
        ORIGINAL(GetUniformiv),
        ORIGINAL(IsProgram),
        ORIGINAL(IsShader),
        REPLACED(LinkProgram),
        REPLACED(ShaderSource),
        REPLACED(UseProgram),
        REPLACED(Uniform1f),
        ORIGINAL(Uniform2f),
        REPLACED(Uniform3f),
        ORIGINAL(Uniform4f),
        REPLACED(Uniform1i),
        ORIGINAL(Uniform2i),
        ORIGINAL(Uniform3i),
        ORIGINAL(Uniform4i),
        ORIGINAL(Uniform1fv),
        ORIGINAL(Uniform2fv),
        ORIGINAL(Uniform3fv),
        ORIGINAL(Uniform4fv),
        ORIGINAL(Uniform1iv),
        ORIGINAL(Uniform2iv),
        ORIGINAL(Uniform3iv),
        ORIGINAL(Uniform4iv),
        ORIGINAL(ValidateProgram),
        // OpenGL 2.1
        ORIGINAL(UniformMatrix2x3fv),
        ORIGINAL(UniformMatrix3x2fv),
        ORIGINAL(UniformMatrix2x4fv),
        ORIGINAL(UniformMatrix4x2fv),
        ORIGINAL(UniformMatrix3x4fv),
        ORIGINAL(UniformMatrix4x3fv),
        // OpenGL 3.0
        ORIGINAL(BindRenderbuffer),
        ORIGINAL(DeleteRenderbuffers),
        ORIGINAL(GenRenderbuffers),
        ORIGINAL(IsFramebuffer),
        ORIGINAL(BindFramebuffer),
        ORIGINAL(DeleteFramebuffers),
        ORIGINAL(GenFramebuffers),
        ORIGINAL(CheckFramebufferStatus),
        ORIGINAL(FramebufferTexture2D),
        ORIGINAL(FramebufferRenderbuffer),
        ORIGINAL(GetFramebufferAttachmentParameteriv),
        ORIGINAL(GenerateMipmap),
        REPLACED(BlitFramebuffer),
        REPLACED(RenderbufferStorageMultisample),
        REPLACED(BindVertexArray),
        ORIGINAL(DeleteVertexArrays),
        ORIGINAL(GenVertexArrays),
        ORIGINAL(IsVertexArray),
        // note, no glTexStorage2D() here, this one is used as a sign of OpenGL 4.2
    };
#undef ORIGINAL
#undef REPLACED

    auto tmpFunction = Functions.find(Name);
    return tmpFunction != Functions.end() ? tmpFunction->second : nullptr;
}

void SetClientVertexCount(int Count)
{
    Context.ClientVertexCount = Count;
}

void Enable(GLenum Cap)
{
    SetCap(Cap, true);
}

void Disable(GLenum Cap)
{
    SetCap(Cap, false);
}

void PushAttrib([[gnu::unused]] GLbitfield Mask) // GL_ENABLE_BIT only
{
    for (unsigned i = 0; i < MAX_UNITS; i++) {
        Context.Enabled.Textures[i] = Context.Units[i].Enabled;
    }
    Context.EnabledStack.emplace_back(Context.Enabled);
}

void PopAttrib()
{
    assert(!Context.EnabledStack.empty());
    const sEnableState State = Context.EnabledStack.back();
    Context.EnabledStack.pop_back();

    SetEnabled(Context.Enabled.CullFace, State.CullFace, GL_CULL_FACE);
    SetEnabled(Context.Enabled.DepthTest, State.DepthTest, GL_DEPTH_TEST);
    SetEnabled(Context.Enabled.Blend, State.Blend, GL_BLEND);
    SetEnabled(Context.Enabled.PolygonOffset, State.PolygonOffset, GL_POLYGON_OFFSET_FILL);
    Context.Enabled.AlphaTest = State.AlphaTest;
    for (unsigned i = 0; i < MAX_UNITS; i++) {
        Context.Units[i].Enabled = State.Textures[i];
    }
}

void GetIntegerv(GLenum Name, GLint *Params)
{
    switch (Name) {
    case GL_VIEWPORT:
        memcpy(Params, Context.Viewport, sizeof(Context.Viewport));
        break;
    case LEGACY_MAX_LIGHTS:
        *Params = MAX_LIGHTS;
        break;
    default:
        glGetIntegerv(Name, Params);
        break;
    }
}

void GetFloatv(GLenum Name, GLfloat *Params)
{
    switch (Name) {
    case GL_VIEWPORT:
        for (unsigned i = 0; i < 4; i++) {
            Params[i] = static_cast<float>(Context.Viewport[i]);
        }
        break;
    case LEGACY_MODELVIEW_MATRIX:
        memcpy(Params, Context.ModelView.Stack.back().m, sizeof(sMatrix));
        break;
    case LEGACY_PROJECTION_MATRIX:
        memcpy(Params, Context.Projection.Stack.back().m, sizeof(sMatrix));
        break;
    case LEGACY_TEXTURE_MATRIX:
        memcpy(Params, Context.Texture[Context.ActiveUnit].Stack.back().m, sizeof(sMatrix));
        break;
    default:
        glGetFloatv(Name, Params);
        break;
    }
}

void Viewport(GLint X, GLint Y, GLsizei Width, GLsizei Height)
{
    Context.Viewport[0] = X;
    Context.Viewport[1] = Y;
    Context.Viewport[2] = Width;
    Context.Viewport[3] = Height;
    glViewport(X, Y, Width, Height);
}

void DepthRange(double Near, double Far)
{
    glDepthRangef(static_cast<GLfloat>(Near), static_cast<GLfloat>(Far));
}

void ClearDepth(double Depth)
{
    glClearDepthf(static_cast<GLfloat>(Depth));
}

void BlendFunc(GLenum Src, GLenum Dst)
{
    if (Context.BlendSrc == Src && Context.BlendDst == Dst) {
        return;
    }
    Context.BlendSrc = Src;
    Context.BlendDst = Dst;
    glBlendFunc(Src, Dst);
}

void AlphaFunc(GLenum Func, float Ref)
{
    // the game use GL_GREATER only, plus GL_ALWAYS on disable
    if (Func != GL_GREATER && Func != GL_ALWAYS) {
        std::cerr << __func__ << "(): " << "not supported: " << Func << "\n";
    }
    Context.AlphaRef = (Func == GL_GREATER) ? Ref : -1.0f;
}

void Clear(GLbitfield Mask)
{
    glClear(Mask & (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT));
}

void MatrixMode(GLenum Mode)
{
    Context.MatrixMode = Mode;
}

void LoadIdentity()
{
    auto &Stack = CurrentStack();
    Stack.Stack.back() = sMatrix{};
    Stack.Version++;
}

void LoadMatrixf(const GLfloat *Matrix)
{
    auto &Stack = CurrentStack();
    memcpy(Stack.Stack.back().m, Matrix, sizeof(sMatrix));
    Stack.Version++;
}

void MultMatrixf(const GLfloat *Matrix)
{
    auto &Stack = CurrentStack();
    Multiply(Stack.Stack.back().m, Matrix, Stack.Stack.back().m);
    Stack.Version++;
}

void PushMatrix()
{
    auto &Stack = CurrentStack();
    const sMatrix tmpMatrix = Stack.Stack.back();
    Stack.Stack.emplace_back(tmpMatrix);
}

void PopMatrix()
{
    auto &Stack = CurrentStack();
    assert(Stack.Stack.size() > 1);
    Stack.Stack.pop_back();
    Stack.Version++;
}

void Translatef(GLfloat X, GLfloat Y, GLfloat Z)
{
    auto &Stack = CurrentStack();
    float *m = Stack.Stack.back().m;
    for (unsigned i = 0; i < 4; i++) {
        m[12 + i] += m[i] * X + m[4 + i] * Y + m[8 + i] * Z;
    }
    Stack.Version++;
}

void Scalef(GLfloat X, GLfloat Y, GLfloat Z)
{
    auto &Stack = CurrentStack();
    float *m = Stack.Stack.back().m;
    for (unsigned i = 0; i < 4; i++) {
        m[i] *= X;
        m[4 + i] *= Y;
        m[8 + i] *= Z;
    }
    Stack.Version++;
}

void Rotatef(GLfloat Angle, GLfloat X, GLfloat Y, GLfloat Z)
{
    float Length = std::sqrt(X * X + Y * Y + Z * Z);
    if (Angle == 0.0f || Length == 0.0f) {
        return;
    }
    X /= Length;
    Y /= Length;
    Z /= Length;
    const float Radians = Angle * 0.01745329251994329577f;
    const float s = std::sin(Radians);
    const float c = std::cos(Radians);
    const float n = 1.0f - c;
    const float Rotation[16]{
        X * X * n + c,      Y * X * n + Z * s,  X * Z * n - Y * s,  0.0f,
        X * Y * n - Z * s,  Y * Y * n + c,      Y * Z * n + X * s,  0.0f,
        X * Z * n + Y * s,  Y * Z * n - X * s,  Z * Z * n + c,      0.0f,
        0.0f,               0.0f,               0.0f,               1.0f};
    MultMatrixf(Rotation);
}

void Ortho(double Left, double Right, double Bottom, double Top, double Near, double Far)
{
    sMatrix Matrix{};
    Matrix.m[0] = static_cast<float>(2.0 / (Right - Left));
    Matrix.m[5] = static_cast<float>(2.0 / (Top - Bottom));
    Matrix.m[10] = static_cast<float>(-2.0 / (Far - Near));
    Matrix.m[12] = static_cast<float>(-(Right + Left) / (Right - Left));
    Matrix.m[13] = static_cast<float>(-(Top + Bottom) / (Top - Bottom));
    Matrix.m[14] = static_cast<float>(-(Far + Near) / (Far - Near));
    MultMatrixf(Matrix.m);
}

void Perspective(double FieldOfView, double Aspect, double Near, double Far)
{
    const double Cotangent = 1.0 / std::tan(FieldOfView * 0.01745329251994329577 / 2.0);
    sMatrix Matrix{};
    Matrix.m[0] = static_cast<float>(Cotangent / Aspect);
    Matrix.m[5] = static_cast<float>(Cotangent);
    Matrix.m[10] = static_cast<float>(-(Far + Near) / (Far - Near));
    Matrix.m[11] = -1.0f;
    Matrix.m[14] = static_cast<float>(-2.0 * Near * Far / (Far - Near));
    Matrix.m[15] = 0.0f;
    MultMatrixf(Matrix.m);
}

void LookAt(double EyeX, double EyeY, double EyeZ,
            double CenterX, double CenterY, double CenterZ,
            double UpX, double UpY, double UpZ)
{
    double f[3]{CenterX - EyeX, CenterY - EyeY, CenterZ - EyeZ};
    double Length = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (auto &tmp : f) {
        tmp /= Length;
    }
    double s[3]{f[1] * UpZ - f[2] * UpY, f[2] * UpX - f[0] * UpZ, f[0] * UpY - f[1] * UpX};
    Length = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    for (auto &tmp : s) {
        tmp /= Length;
    }
    double u[3]{s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};

    sMatrix Matrix{};
    for (unsigned i = 0; i < 3; i++) {
        Matrix.m[i * 4] = static_cast<float>(s[i]);
        Matrix.m[i * 4 + 1] = static_cast<float>(u[i]);
        Matrix.m[i * 4 + 2] = static_cast<float>(-f[i]);
    }
    MultMatrixf(Matrix.m);
    Translatef(static_cast<float>(-EyeX), static_cast<float>(-EyeY), static_cast<float>(-EyeZ));
}

void Color4f(GLfloat R, GLfloat G, GLfloat B, GLfloat A)
{
    Context.Color[0] = R;
    Context.Color[1] = G;
    Context.Color[2] = B;
    Context.Color[3] = A;
}

static void SetVector(float *Current, const float *New, unsigned Size, unsigned &Version)
{
    if (memcmp(Current, New, Size * sizeof(float)) != 0) {
        memcpy(Current, New, Size * sizeof(float));
        Version++;
    }
}

void Materialfv([[gnu::unused]] GLenum Face, GLenum Name, const GLfloat *Params)
{
    auto &Material = Context.Material;
    switch (Name) {
    case LEGACY_AMBIENT:
        SetVector(Material.Ambient, Params, 4, Material.Version);
        break;
    case LEGACY_DIFFUSE:
        SetVector(Material.Diffuse, Params, 4, Material.Version);
        break;
    case LEGACY_SPECULAR:
        SetVector(Material.Specular, Params, 4, Material.Version);
        break;
    case LEGACY_SHININESS:
        SetVector(&Material.Shininess, Params, 1, Material.Version);
        break;
    default:
        break;
    }
}

void Lightf(GLenum Light, GLenum Name, GLfloat Param)
{
    auto &State = Context.Lights[Light - LEGACY_LIGHT0];
    if (Name >= LEGACY_CONSTANT_ATTENUATION && Name <= LEGACY_QUADRATIC_ATTENUATION) {
        SetVector(State.Attenuation + (Name - LEGACY_CONSTANT_ATTENUATION), &Param, 1, State.Version);
    }
}

void Lightfv(GLenum Light, GLenum Name, const GLfloat *Params)
{
    auto &State = Context.Lights[Light - LEGACY_LIGHT0];
    switch (Name) {
    case LEGACY_AMBIENT:
        SetVector(State.Ambient, Params, 4, State.Version);
        break;
    case LEGACY_DIFFUSE:
        SetVector(State.Diffuse, Params, 4, State.Version);
        break;
    case LEGACY_SPECULAR:
        SetVector(State.Specular, Params, 4, State.Version);
        break;
    case LEGACY_POSITION: {
        const float *m = Context.ModelView.Stack.back().m;
        float Position[4];
        for (unsigned i = 0; i < 4; i++) {
            Position[i] = m[i] * Params[0] + m[4 + i] * Params[1] + m[8 + i] * Params[2] + m[12 + i] * Params[3];
        }
        SetVector(State.Position, Position, 4, State.Version);
        break;
    }
    default: // we don't have spot lights
        break;
    }
}

void BindTexture(GLenum Target, GLuint Texture)
{
    auto &Unit = Context.Units[Context.ActiveUnit];
    if (Unit.Texture != Texture) {
        Unit.Texture = Texture;
        glBindTexture(Target, Texture);
    }
}

void DeleteTextures(GLsizei Count, const GLuint *Textures)
{
    for (GLsizei i = 0; i < Count; i++) {
        Context.TextureSizes.erase(Textures[i]);
        for (auto &Unit : Context.Units) {
            if (Unit.Texture == Textures[i]) {
                Unit.Texture = 0;
            }
        }
    }
    glDeleteTextures(Count, Textures);
}

void TexEnvi([[gnu::unused]] GLenum Target, GLenum Name, GLint Param)
{
    if (Name == LEGACY_TEXTURE_ENV_MODE) {
        Context.Units[Context.ActiveUnit].EnvMode = Param;
    } else if (Name != LEGACY_COMBINE_RGB || Param != LEGACY_ADD) {
        std::cerr << __func__ << "(): " << "not supported: " << Name << " " << Param << "\n";
    }
}

void TexParameteri(GLenum Target, GLenum Name, GLint Param)
{
    if (Name == LEGACY_DEPTH_TEXTURE_MODE) {
        return;
    }
    if (Param == LEGACY_CLAMP_TO_BORDER || Param == LEGACY_MIRROR_CLAMP_TO_EDGE) {
        Param = GL_CLAMP_TO_EDGE;
    }
    glTexParameteri(Target, Name, Param);
}

void TexImage2D(GLenum Target, GLint Level, GLint InternalFormat, GLsizei Width, GLsizei Height,
                GLint Border, GLenum Format, GLenum Type, const void *Pixels)
{
    if (InternalFormat == GL_DEPTH_COMPONENT) {
        InternalFormat = GL_DEPTH_COMPONENT24;
        Type = GL_UNSIGNED_INT;
    }
    if (Level == 0) {
        Context.TextureSizes[Context.Units[Context.ActiveUnit].Texture] = {{Width, Height}};
    }
    glTexImage2D(Target, Level, InternalFormat, Width, Height, Border, Format, Type, Pixels);
}

void GetTexLevelParameterfv([[gnu::unused]] GLenum Target, [[gnu::unused]] GLint Level, GLenum Name, GLfloat *Params)
{
    auto Size = Context.TextureSizes.find(Context.Units[Context.ActiveUnit].Texture);
    if (Size == Context.TextureSizes.end()) {
        *Params = 0.0f;
        return;
    }
    *Params = static_cast<float>(Size->second[Name == LEGACY_TEXTURE_WIDTH ? 0 : 1]);
}

void EnableClientState(GLenum Array)
{
    int Attrib = ArrayAttrib(Array);
    if (!Context.VertexArray) {
        Context.Arrays[Attrib].Enabled = true;
    }
    glEnableVertexAttribArray(Attrib);
}

void DisableClientState(GLenum Array)
{
    int Attrib = ArrayAttrib(Array);
    if (!Context.VertexArray) {
        Context.Arrays[Attrib].Enabled = false;
    }
    glDisableVertexAttribArray(Attrib);
}

void VertexPointer(GLint Size, [[gnu::unused]] GLenum Type, GLsizei Stride, const void *Pointer)
{
    SetPointer(0, Size, Stride, Pointer);
}

void NormalPointer([[gnu::unused]] GLenum Type, GLsizei Stride, const void *Pointer)
{
    SetPointer(1, 3, Stride, Pointer);
}

void ColorPointer(GLint Size, [[gnu::unused]] GLenum Type, GLsizei Stride, const void *Pointer)
{
    SetPointer(2, Size, Stride, Pointer);
}

void TexCoordPointer(GLint Size, [[gnu::unused]] GLenum Type, GLsizei Stride, const void *Pointer)
{
    SetPointer(3 + Context.ActiveClientUnit, Size, Stride, Pointer);
}

void DrawArrays(GLenum Mode, GLint First, GLsizei Count)
{
    PrepareProgram();
    PrepareClientArrays(First + Count);
    glDrawArrays(Mode, First, Count);
}

void DrawElements(GLenum Mode, GLsizei Count, GLenum Type, const void *Indices)
{
    PrepareProgram();
    PrepareClientArrays(Context.ClientVertexCount);
    glDrawElements(Mode, Count, Type, Indices);
}

} // gles namespace
} // viewizard namespace

#endif // __EMSCRIPTEN__
