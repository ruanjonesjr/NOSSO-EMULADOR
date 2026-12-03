#version 450
layout(location = 0) in vec4 inPosition;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec4 inNormal;
layout(location = 3) in vec4 inTexcoord;
layout(location = 0) out vec4 vertexColor;
layout(location = 1) out vec4 vertexNormal;
layout(location = 2) out vec4 vertexTexcoord;

void main() {
    gl_Position = inPosition;
    vertexColor = inColor;
    vertexNormal = inNormal;
    vertexTexcoord = inTexcoord;
}
