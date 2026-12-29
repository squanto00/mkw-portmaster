// Shared minimal OpenGL ES 3.1 solid-quad + 5x7 bitmap font renderer for launcher & remap overlay.
#pragma once

#include <GLES3/gl31.h>

#include <functional>
#include <string>
#include <vector>

namespace gcrt::ui {

struct Color {
    float r, g, b, a;
};

struct Vertex {
    float x, y, r, g, b, a;
};

void push_quad(std::vector<Vertex>& verts, float x, float y, float w, float h, const Color& c);
void push_border(std::vector<Vertex>& verts, float x, float y, float w, float h, float thick, const Color& c);
void push_text(std::vector<Vertex>& verts, float x, float y, int scale, const std::string& text, const Color& c);

class Canvas {
public:
    ~Canvas();

    bool ensure(const std::function<void(const char*)>& logger);
    void destroy();

    // Draw verts in pixel coordinates (0,0 top-left) while preserving caller's GL state.
    void flush(int width, int height, const std::vector<Vertex>& verts, bool clear_bg = false,
               const Color& bg = {0.04f, 0.06f, 0.10f, 1.0f});

    // Redraw this canvas's most recent geometry without uploading a fresh buffer.
    void replay(int width, int height);

private:
    void draw(int width, int height, const std::vector<Vertex>* verts, bool clear_bg, const Color& bg);
    GLsizei buffered_ = 0;
    bool ready_ = false;
    bool failed_ = false;
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint loc_screen_ = -1;
};

} // namespace gcrt::ui
