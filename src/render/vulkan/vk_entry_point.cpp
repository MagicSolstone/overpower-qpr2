// Names the shaders' entry point where the system's glslang has no C call for it
// (Ubuntu 24.04 ships such a version). Not built with Microsoft's compiler.
#include <glslang/Public/ShaderLang.h>

extern "C" void qpr2_glslang_entry_point(void *shader)
{
    // glslang's C interface keeps the C++ shader as its first member.
    (*static_cast<glslang::TShader **>(shader))->setEntryPoint("main");
}
