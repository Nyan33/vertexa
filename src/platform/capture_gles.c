// GLES offscreen targets are rendered with logical y=0 at texture row zero.
// Read the resolved RGBA8 texture without vertically flipping or unpremultiplying;
// the shared export pipeline composites it over the document paper for Home.
#include "platform/platform.h"
#include <GLES3/gl3.h>

bool plat_read_image(sg_image img, int w, int h, u8 *out) {
    if (!out || w <= 0 || h <= 0 || sg_query_image_state(img) != SG_RESOURCESTATE_VALID ||
        sg_query_image_width(img) != w || sg_query_image_height(img) != h ||
        sg_query_image_sample_count(img) != 1 || sg_query_image_pixelformat(img) != SG_PIXELFORMAT_RGBA8)
        return false;
    sg_gl_image_info info = sg_gl_query_image_info(img);
    GLuint tex = info.tex[info.active_slot];
    if (!tex || info.tex_target != GL_TEXTURE_2D) return false;

    // Vertexa owns the GLES context. Preserve Sokol's framebuffer bindings and
    // use a tightly packed CPU buffer even if the previous pass changed packing.
    GLint previous, alignment, length, skip_rows, skip_pixels, pack;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &length);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skip_rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip_pixels);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (!fbo) return false;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    bool ok = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out);
        ok = glGetError() == GL_NO_ERROR;
        glPixelStorei(GL_PACK_ALIGNMENT, alignment);
        glPixelStorei(GL_PACK_ROW_LENGTH, length);
        glPixelStorei(GL_PACK_SKIP_ROWS, skip_rows);
        glPixelStorei(GL_PACK_SKIP_PIXELS, skip_pixels);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous);
    glDeleteFramebuffers(1, &fbo);
    return ok;
}
