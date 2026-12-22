/* See vk_shaders.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_folder(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_folder(p) mkdir(p, 0755)
#endif
#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>
#include "vk_shaders.h"
#ifndef _MSC_VER
void qpr2_glslang_entry_point(void *shader);
#endif

static char cache_folder[900];

void VkShaders_Open(const char *folder)
{
    snprintf(cache_folder, sizeof cache_folder, "%s", folder);
    make_folder(cache_folder);
    glslang_initialize_process();
}

static uint32_t *read_cached(const char *path, size_t *bytes)
{
    FILE *f = fopen(path, "rb");
    uint32_t *words = NULL;
    long length;

    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    length = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (length > 20 && length % 4 == 0 && (words = malloc((size_t)length)) != NULL
        && (fread(words, 1, (size_t)length, f) != (size_t)length || words[0] != 0x07230203u)) {
        free(words);
        words = NULL;
    }
    fclose(f);
    *bytes = (size_t)length;
    return words;
}

uint32_t *VkShaders_Build(const char *code, int pixel, size_t *bytes)
{
    uint64_t hash = 14695981039346656037ull;    /* FNV-1a */
    glslang_input_t input;
    glslang_shader_t *shader;
    glslang_program_t *program;
    uint32_t *words = NULL;
    char path[1024];
    const char *c;
    FILE *f;

    for (c = code; *c; c++)
        hash = (hash ^ (uint8_t)*c) * 1099511628211ull;
    snprintf(path, sizeof path, "%s/%016llx.%s.spv", cache_folder, (unsigned long long)hash,
             pixel ? "frag" : "vert");
    words = read_cached(path, bytes);
    if (words)
        return words;

    memset(&input, 0, sizeof input);
    input.language = GLSLANG_SOURCE_HLSL;
    input.stage = pixel ? GLSLANG_STAGE_FRAGMENT : GLSLANG_STAGE_VERTEX;
    input.client = GLSLANG_CLIENT_VULKAN;
    input.client_version = GLSLANG_TARGET_VULKAN_1_1;
    input.target_language = GLSLANG_TARGET_SPV;
    input.target_language_version = GLSLANG_TARGET_SPV_1_3;
    input.code = code;
    input.default_version = 100;
    input.default_profile = GLSLANG_NO_PROFILE;
    input.messages = (glslang_messages_t)(GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT
                                          | GLSLANG_MSG_READ_HLSL_BIT);
    input.resource = glslang_default_resource();

    shader = glslang_shader_create(&input);
#ifdef _MSC_VER
    glslang_shader_set_entry_point(shader, "main");
#else
    qpr2_glslang_entry_point(shader);       /* vk_entry_point.cpp */
#endif
    if (pixel) {
        glslang_shader_shift_binding(shader, GLSLANG_RESOURCE_TYPE_TEXTURE, SLOT_TEXTURES);
        glslang_shader_shift_binding(shader, GLSLANG_RESOURCE_TYPE_SAMPLER, SLOT_SAMPLERS);
    } else {
        glslang_shader_shift_binding(shader, GLSLANG_RESOURCE_TYPE_TEXTURE, SLOT_VERTEX_DATA);
        glslang_shader_shift_binding(shader, GLSLANG_RESOURCE_TYPE_SSBO, SLOT_VERTEX_DATA);
    }
    if (!glslang_shader_preprocess(shader, &input) || !glslang_shader_parse(shader, &input)) {
        fprintf(stderr, "[VULKAN] shader error:\n%s\n", glslang_shader_get_info_log(shader));
        glslang_shader_delete(shader);
        return NULL;
    }
    program = glslang_program_create();
    glslang_program_add_shader(program, shader);
    if (!glslang_program_link(program, input.messages) || !glslang_program_map_io(program)) {
        fprintf(stderr, "[VULKAN] shader error:\n%s\n", glslang_program_get_info_log(program));
    } else {
        glslang_program_SPIRV_generate(program, input.stage);
        *bytes = glslang_program_SPIRV_get_size(program) * 4;
        words = malloc(*bytes);
        if (words) {
            glslang_program_SPIRV_get(program, words);
            f = fopen(path, "wb");
            if (f) {
                fwrite(words, 1, *bytes, f);
                fclose(f);
            }
        }
    }
    glslang_program_delete(program);
    glslang_shader_delete(shader);
    return words;
}
