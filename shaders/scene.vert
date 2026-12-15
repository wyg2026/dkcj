#version 330 core

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
layout (location = 3) in float aMat;

uniform mat4 uView;
uniform mat4 uProj;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
flat out int vMat;

void main()
{
    vWorld = aPos;
    vNormal = aNormal;
    vUV = aUV;
    vMat = int(aMat + 0.5);
    gl_Position = uProj * uView * vec4(aPos, 1.0);
}
