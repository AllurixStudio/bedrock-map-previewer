#include "shaders.hpp"

#include "render/visibility.hpp"
#include <iostream>

namespace mp {
DrawArena::DrawArena() {
    glGenBuffers(1, &data);
    glBindBuffer(GL_ARRAY_BUFFER, data);
    glBufferData(GL_ARRAY_BUFFER, sizeof(Instance) * capacity, nullptr, GL_STATIC_DRAW);
}

GLuint DrawArena::textureBuffer() {
    if (!texture) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_BUFFER, texture);
        glTexBuffer(GL_TEXTURE_BUFFER, GL_R32UI, data);
    }
    return texture;
}

DrawArena::~DrawArena() {
    if (texture) {
        glDeleteTextures(1, &texture);
    }
    glDeleteBuffers(1, &data);
}

GLuint Accelerator::compile(const char* src) {
    auto s = glCreateShader(0x91b9);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint valid = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &valid);
    if (!valid) {
        char msg[2048];
        glGetShaderInfoLog(s, 2048, nullptr, msg);
        glDeleteShader(s);
        std::cerr << msg << std::endl;
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, s);
    glLinkProgram(prog);
    glDeleteShader(s);
    glGetProgramiv(prog, GL_LINK_STATUS, &valid);
    if (!valid) {
        glDeleteProgram(prog);
        std::cerr << "Compute shader link failed" << std::endl;
        return 0;
    }
    return prog;
}

void Accelerator::init() {
    int major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor < 43 || std::getenv("MP_NO_COMPUTE")) {
        return;
    }
    launch = (Dispatch)SDL_GL_GetProcAddress("glDispatchCompute");
    barrier = (Barrier)SDL_GL_GetProcAddress("glMemoryBarrier");
    draw = (Draw)SDL_GL_GetProcAddress("glDrawArraysIndirect");
    if (!launch || !barrier || !draw) {
        return;
    }
    filter = compile(shaders::visibility_comp);
    scan = compile(shaders::prefix_comp);
    write = compile(shaders::compact_comp);
    if (!filter || !scan || !write) {
        return;
    }
    auto make = [](GLuint& id, size_t bytes) {
        glGenBuffers(1, &id);
        glBindBuffer(GL_ARRAY_BUFFER, id);
        glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_DYNAMIC_DRAW);
    };
    make(bits, maxGroups * 16);
    make(offsets, maxGroups * 4);
    make(command, 16);
    make(stream, maxGroups * 128 * 16);
    make(work, maxGroups * sizeof(Work));
    glGenBuffers(1, &rects);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, stream);
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 4, GL_UNSIGNED_INT, 16, nullptr);
    glVertexAttribDivisor(0, 1);
    glBindVertexArray(0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_BUFFER, tex);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, work);
    GLint samples = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetIntegerv(GL_SAMPLES, &samples);
    if (samples > 8) {
        return;
    }
    glUseProgram(filter);
    sampleCount = std::max(1, samples);
    std::array<glm::vec2, 8> positions{};
    for (int i = 0; i < samples; ++i) {
        glGetMultisamplefv(GL_SAMPLE_POSITION, i, &positions[i].x);
        positions[i] -= glm::vec2(.5f);
    }
    glUniform2fv(glGetUniformLocation(filter, "subpixel"), std::max(1, samples), &positions.front().x);
    glUseProgram(0);
    ok = true;
}

void Accelerator::update(const std::vector<Vertex>& verts) {
    if (rectCount == verts.size()) {
        return;
    }
    boxes.clear();
    for (size_t i = 0; i < verts.size(); i += 6) {
        auto lo = verts[i].position, hi = lo;
        for (size_t j = i + 1; j < i + 6; ++j) {
            lo = glm::min(lo, verts[j].position);
            hi = glm::max(hi, verts[j].position);
        }
        boxes.push_back(lo);
        boxes.push_back(hi);
    }
    glBindBuffer(Storage, rects);
    glBufferData(Storage, boxes.size() * sizeof(glm::vec4), boxes.data(), GL_STATIC_DRAW);
    rectCount = verts.size();
}

void Accelerator::render(GLuint id, GLuint arena, const Camera& camera, const glm::mat4& m) {
    if (tasks.empty()) {
        return;
    }
    ensure(tasks.size() <= maxGroups, "Visibility job count");
    auto count = GLuint(tasks.size());
    glBindBuffer(Storage, work);
    glBufferData(Storage, maxGroups * sizeof(Work), nullptr, GL_STREAM_DRAW);
    glBufferSubData(Storage, 0, count * sizeof(Work), tasks.data());

    glBindBufferBase(Storage, 0, arena);
    glBindBufferBase(Storage, 1, work);
    glBindBufferBase(Storage, 2, rects);
    glBindBufferBase(Storage, 3, bits);
    glBindBufferBase(Storage, 4, offsets);
    glBindBufferBase(Storage, 5, command);
    glBindBufferBase(Storage, 6, stream);
    glUseProgram(filter);
    glUniformMatrix4fv(glGetUniformLocation(filter, "view"), 1, GL_FALSE, &m[0][0]);
    glUniform2f(glGetUniformLocation(filter, "size"), float(camera.width), float(camera.height));
    glUniform1i(glGetUniformLocation(filter, "sampleCount"), camera.multisample ? sampleCount : 0);
    launch(count, 1, 1);
    barrier(0x2000);
    tasks.clear();
    glUseProgram(scan);
    glUniform1ui(glGetUniformLocation(scan, "total"), count);
    launch(1, 1, 1);
    barrier(0x2000);
    glUseProgram(write);
    launch(count, 1, 1);
    barrier(0x2041);
    glUseProgram(id);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_BUFFER, tex);
    glBindVertexArray(vao);
    glBindBuffer(Indirect, command);
    draw(GL_TRIANGLES, nullptr);
    glBindBuffer(Indirect, 0);
    barrier(0x2000);
}

Accelerator::~Accelerator() {
    for (GLuint obj : {filter, scan, write}) {
        if (obj) {
            glDeleteProgram(obj);
        }
    }
    for (GLuint buf : {bits, offsets, command, stream, work, rects}) {
        if (buf) {
            glDeleteBuffers(1, &buf);
        }
    }
    if (vao) {
        glDeleteVertexArrays(1, &vao);
    }
    if (tex) {
        glDeleteTextures(1, &tex);
    }
}
} // namespace mp
