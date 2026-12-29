#include "ui_draw.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace gcrt::ui {
namespace {

// Compact 5x7 ASCII bitmap font (bit 4 = left column, bit 0 = right column).
std::array<std::uint8_t, 7> glyph(char c) {
    switch (c) {
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    case 'a': return {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F};
    case 'b': return {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E};
    case 'c': return {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E};
    case 'd': return {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F};
    case 'e': return {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E};
    case 'f': return {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08};
    case 'g': return {0x00, 0x0F, 0x11, 0x0F, 0x01, 0x11, 0x0E};
    case 'h': return {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11};
    case 'i': return {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E};
    case 'j': return {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C};
    case 'k': return {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12};
    case 'l': return {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'm': return {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11};
    case 'n': return {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11};
    case 'o': return {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E};
    case 'p': return {0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10};
    case 'q': return {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x01};
    case 'r': return {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10};
    case 's': return {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E};
    case 't': return {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06};
    case 'u': return {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D};
    case 'v': return {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'w': return {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A};
    case 'x': return {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11};
    case 'y': return {0x00, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E};
    case 'z': return {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F};
    case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
    case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
    case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
    case '=': return {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};
    case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
    case ',': return {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08};
    case '/': return {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10};
    case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
    case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
    case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    case '>': return {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10};
    case '<': return {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
    case '^': return {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00};
    case '&': return {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case '?': return {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
    case '|': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

GLuint compile_shader(GLenum type, const char* src, const std::function<void(const char*)>& logger) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char logbuf[256] = {};
        glGetShaderInfoLog(sh, sizeof logbuf, nullptr, logbuf);
        if (logger) logger((std::string("UI shader compile error: ") + logbuf + "\n").c_str());
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

} // namespace

void push_quad(std::vector<Vertex>& verts, float x, float y, float w, float h, const Color& c) {
    const float x2 = x + w, y2 = y + h;
    verts.push_back({x, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y2, c.r, c.g, c.b, c.a});
    verts.push_back({x, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y2, c.r, c.g, c.b, c.a});
    verts.push_back({x, y2, c.r, c.g, c.b, c.a});
}

void push_border(std::vector<Vertex>& verts, float x, float y, float w, float h, float t, const Color& c) {
    push_quad(verts, x, y, w, t, c);
    push_quad(verts, x, y + h - t, w, t, c);
    push_quad(verts, x, y + t, t, h - 2.0f * t, c);
    push_quad(verts, x + w - t, y + t, t, h - 2.0f * t, c);
}

void push_text(std::vector<Vertex>& verts, float x, float y, int scale, const std::string& text, const Color& c) {
    float cx = x;
    const float s = float(scale);
    for (char ch : text) {
        const auto rows = glyph(ch);
        for (int ry = 0; ry < 7; ++ry) {
            const std::uint8_t bits = rows[ry];
            if (!bits) continue;
            // One rectangle per contiguous run, with exactly the same pixel coverage.
            for (int rx = 0; rx < 5;) {
                if (!(bits & (16 >> rx))) { ++rx; continue; }
                const int start = rx++;
                while (rx < 5 && (bits & (16 >> rx))) ++rx;
                push_quad(verts, cx + start * s, y + ry * s, (rx - start) * s, s, c);
            }
        }
        cx += 6.0f * s;
    }
}

Canvas::~Canvas() {
    // Call destroy() explicitly while the GL context is current; do not touch GL blindly in static dtors.
}

bool Canvas::ensure(const std::function<void(const char*)>& logger) {
    if (ready_) return true;
    if (failed_) return false;
    static const char* kVert =
        "#version 310 es\n"
        "layout(location = 0) in vec2 a_pos;\n"
        "layout(location = 1) in vec4 a_col;\n"
        "uniform vec2 u_screen;\n"
        "out vec4 v_col;\n"
        "void main() {\n"
        "    vec2 ndc = vec2(a_pos.x / u_screen.x * 2.0 - 1.0, 1.0 - a_pos.y / u_screen.y * 2.0);\n"
        "    gl_Position = vec4(ndc, 0.0, 1.0);\n"
        "    v_col = a_col;\n"
        "}\n";
    static const char* kFrag =
        "#version 310 es\n"
        "precision mediump float;\n"
        "in vec4 v_col;\n"
        "out vec4 out_col;\n"
        "void main() { out_col = v_col; }\n";
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVert, logger);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFrag, logger);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        failed_ = true;
        return false;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char logbuf[256] = {};
        glGetProgramInfoLog(prog, sizeof logbuf, nullptr, logbuf);
        if (logger) logger((std::string("UI shader link error: ") + logbuf + "\n").c_str());
        glDeleteProgram(prog);
        failed_ = true;
        return false;
    }
    program_ = prog;
    loc_screen_ = glGetUniformLocation(prog, "u_screen");
    GLint previous_vao = 0, previous_vbo = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous_vbo);
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(2 * sizeof(float)));
    glBindVertexArray(previous_vao);
    glBindBuffer(GL_ARRAY_BUFFER, previous_vbo);
    ready_ = true;
    return true;
}

void Canvas::destroy() {
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    vbo_ = 0;
    vao_ = 0;
    program_ = 0;
    loc_screen_ = -1;
    buffered_ = 0;
    ready_ = false;
    failed_ = false;
}

void Canvas::flush(int width, int height, const std::vector<Vertex>& verts, bool clear_bg, const Color& bg) {
    draw(width, height, &verts, clear_bg, bg);
}

void Canvas::replay(int width, int height) {
    if (buffered_) draw(width, height, nullptr, false, {});
}

void Canvas::draw(int width, int height, const std::vector<Vertex>* verts, bool clear_bg, const Color& bg) {
    if (!ready_ || width <= 0 || height <= 0) return;
    if (verts) buffered_ = GLsizei(verts->size());

    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_fbo = 0;
    GLint prev_viewport[4] = {};
    GLboolean prev_mask[4] = {};
    GLint prev_src_rgb = 0, prev_dst_rgb = 0, prev_src_a = 0, prev_dst_a = 0;
    GLint prev_eq_rgb = 0, prev_eq_a = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_mask);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_eq_a);
    const GLboolean prev_blend = glIsEnabled(GL_BLEND);
    const GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);
    const GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (clear_bg) {
        glClearColor(bg.r, bg.g, bg.b, bg.a);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    if (buffered_) {
        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(program_);
        glUniform2f(loc_screen_, float(width), float(height));
        glBindVertexArray(vao_);
        if (verts) {
            glBindBuffer(GL_ARRAY_BUFFER, vbo_);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(verts->size() * sizeof(Vertex)), verts->data(), GL_STREAM_DRAW);
        }
        glDrawArrays(GL_TRIANGLES, 0, buffered_);
    }

    glUseProgram(prev_prog);
    glBindVertexArray(prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, prev_vbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_fbo);
    glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
    glColorMask(prev_mask[0], prev_mask[1], prev_mask[2], prev_mask[3]);
    glBlendEquationSeparate(prev_eq_rgb, prev_eq_a);
    glBlendFuncSeparate(prev_src_rgb, prev_dst_rgb, prev_src_a, prev_dst_a);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
}

} // namespace gcrt::ui
