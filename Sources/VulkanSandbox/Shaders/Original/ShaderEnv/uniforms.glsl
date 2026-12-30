#ifdef __cplusplus
#define UBO_PREFIX(name, bindpoint) struct name { static const uint binding = bindpoint;
#define UBO_SUFFIX(varname) };
#else
#define UBO_PREFIX(name, bindpoint) layout(binding = bindpoint, std140) uniform name {
#define UBO_SUFFIX(varname) } varname;
#endif

UBO_PREFIX(UniformMaterialBlock, 2)
	vec3 ambient;
UBO_SUFFIX(material)

#undef UBO_PREFIX

#ifndef __cplusplus

#ifdef USE_DIFFUSE_MAP
layout(binding = 10) uniform sampler2D diffuseMap;
#endif

#endif // __cplusplus
