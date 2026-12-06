#version 450

layout(location = 0) out vec2 uv;


layout( push_constant ) uniform constants{
    mat4 projection;
    uint width;
    uint height;
} pc;

vec2 positions[6] = vec2[](
    vec2(-1.0, -1.0),
    vec2(1.0, -1.0),
    vec2(-1.0, 1.0),

    vec2(-1.0, 1.0),
    vec2(1.0, -1.0),
    vec2(1.0, 1.0)
);


void main() {
    vec2 position = positions[gl_VertexIndex];
    position.x = position.x;
    position.y = position.y;

    gl_Position = pc.projection * vec4(position, 0.0, 1.0);// + vec4(0,0,0.5,0);
    uv = positions[gl_VertexIndex]/2.0 + vec2(0.5,0.5);
}