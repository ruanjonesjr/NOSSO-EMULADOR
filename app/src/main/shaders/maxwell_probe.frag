#version 450
layout(location = 0) in vec4 vertexColor;
layout(location = 1) in vec4 vertexNormal;
layout(location = 2) in vec4 vertexTexcoord;
layout(location = 0) out vec4 outColor;

void main() {
    // A small fixed-function lighting stage while guest shader translation is
    // not yet available. Normals are interpolated by Vulkan across the face.
    vec3 normal = normalize(vertexNormal.xyz);
    vec3 lightDirection = normalize(vec3(0.35, 0.55, 0.76));
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float illumination = 0.18 + 0.82 * diffuse;
    outColor = vec4(vertexColor.rgb * illumination, vertexColor.a);
}
