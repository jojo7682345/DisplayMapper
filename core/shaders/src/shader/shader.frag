#version 450

layout(location = 0) in vec2 uv;

layout(location = 0) out vec4 outColor;

layout(binding = 0) uniform sampler2D texSampler;

layout( push_constant ) uniform constants{
	mat4 projection;
    uint width;
    uint height;
} pc;

void main() {
    
    outColor = vec4(texture(texSampler, uv).rgb, 1.0);
}