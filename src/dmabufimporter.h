#pragma once

#include <QSize>

#include <cstdint>
#include <memory>

class QOffscreenSurface;
class QOpenGLContext;

// GPU frames from CEF without a CPU copy (opt-in: CEF_QML_ACCELERATED_PAINT=1).
//
// With CefWindowInfo::shared_texture_enabled, CEF delivers each frame as a
// dmabuf in CefRenderHandler::OnAcceleratedPaint instead of a CPU buffer in
// OnPaint. The buffer belongs to CEF's pool and must be copied before the
// callback returns. DmabufImporter does that copy on the GPU: in the
// callback (GUI thread) it imports the dmabuf as an EGLImage into its own GL
// context, which shares objects with the Qt Quick scene graph's context, and
// blits it into one of a small ring of textures. updatePaintNode() then shows
// the newest one (FrameNode::setExternalTexture).
//
// Needs Qt Quick on OpenGL over EGL (Wayland, eglfs, xcb with
// QT_XCB_GL_INTEGRATION=xcb_egl) and EGL_EXT_image_dma_buf_import; enabled()
// is false otherwise and CefWebView keeps the OnPaint path.
class DmabufImporter {
 public:
  struct Plane {
    int fd = -1;
    uint32_t stride = 0;
    uint64_t offset = 0;
  };
  struct Frame {
    // Buffer size, and the part of it that holds the frame.
    int width = 0;
    int height = 0;
    int visibleX = 0;
    int visibleY = 0;
    int visibleWidth = 0;
    int visibleHeight = 0;
    uint32_t fourcc = 0;  // DRM_FORMAT_*
    uint64_t modifier = 0;
    int planeCount = 0;
    Plane planes[4];
  };

  // CEF_QML_ACCELERATED_PAINT=1 and this process can import dmabufs into
  // the scene graph's GL. GUI thread; probed once.
  static bool enabled();
  // Why enabled() is false ("" when it is true or was not requested).
  static QString unavailableReason();

  DmabufImporter();
  ~DmabufImporter();

  // GUI thread, inside OnAcceleratedPaint. `sceneGraphContext` is the
  // window's QOpenGLContext (QSGRendererInterface::OpenGLContextResource).
  // Returns false (and keeps the previous frame) when the import fails.
  bool import(QOpenGLContext* sceneGraphContext, const Frame& frame);

  // updatePaintNode() (render thread, GUI thread blocked): the newest frame's
  // texture, 0 before the first one. Marks it as shown, so the next imports
  // do not overwrite it while the scene graph may still sample it.
  unsigned int takeFront(QSize* size);
  bool hasFrame() const { return m_front >= 0; }
  // Forget the current frame (GUI thread; textures are kept for reuse).
  void clearFrame() { m_front = -1; }

 private:
  bool ensureContext(QOpenGLContext* sceneGraphContext);

  static constexpr int kSlots = 4;
  struct Slot {
    unsigned int texture = 0;
    QSize size;
  };
  Slot m_slots[kSlots];
  int m_front = -1;  // newest import
  int m_shown = -1;  // last taken by the render thread
  int m_next = 0;
  unsigned int m_source = 0;  // EGLImage target
  unsigned int m_readFbo = 0;
  unsigned int m_drawFbo = 0;
  std::unique_ptr<QOpenGLContext> m_context;
  std::unique_ptr<QOffscreenSurface> m_surface;
  QOpenGLContext* m_shareContext = nullptr;
  bool m_warned = false;
};
