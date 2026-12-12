#pragma once

#include <QImage>
#include <QPointer>
#include <QRegion>
#include <QSGSimpleTextureNode>

#include "coreglobal.h"

class QOpenGLContext;
class QQuickWindow;

// A scene graph node showing an engine's frame: what CefWebView and
// ServoWebView return from updatePaintNode().
//
// setImage() takes a CPU frame plus the region that changed since the last
// call. When the scene graph renders with OpenGL, the node keeps one GL
// texture for the lifetime of the frame size and uploads only the changed
// rows (glTexSubImage2D), instead of creating a new texture from the whole
// image every frame. With any other graphics API (software, Vulkan, ...) it
// falls back to QQuickWindow::createTextureFromImage().
//
// setTexture() shows a texture produced elsewhere (e.g. a GPU frame imported
// from the engine), which the node does not own.
//
// Call from updatePaintNode() only (render thread, GUI thread blocked).
class CEFQML_CORE_EXPORT FrameNode : public QSGSimpleTextureNode {
 public:
  enum class Path {
    None,
    // createTextureFromImage(): a new texture and a full upload per frame.
    Image,
    // Persistent GL texture, dirty rows uploaded with glTexSubImage2D.
    GLTexture,
    // A texture from setExternalTexture() (zero CPU copies).
    External,
  };

  FrameNode();
  ~FrameNode() override;

  // `image` is Format_ARGB32(_Premultiplied) or Format_RGB32 (BGRA bytes
  // on little endian, as CEF paints) or Format_RGBA8888(_Premultiplied) or
  // Format_RGBX8888 (as Servo paints). Other formats are converted.
  // `dirty` is in image pixels; an empty region means "everything".
  void setImage(QQuickWindow* window, const QImage& image, const QRegion& dirty,
                bool opaque);
  // Shows `texture` (not owned; must outlive its use by this node). Releases
  // the node's own texture.
  void setExternalTexture(QSGTexture* texture);

  Path path() const { return m_path; }
  static QString pathName(Path path);

  // CEFQML_FRAME_UPLOAD=image forces the createTextureFromImage() path
  // (for comparison and as an escape hatch).
  static bool glUploadAllowed();

 private:
  bool uploadGL(QQuickWindow* window, const QImage& image, const QRegion& dirty,
                bool opaque);
  void releaseOwned();

  Path m_path = Path::None;
  QSGTexture* m_owned = nullptr;  // our texture (Image or GLTexture path)
  unsigned int m_glTexture = 0;
  QSize m_glSize;
  int m_glFormat = 0;
  bool m_glOpaque = false;
  bool m_glUnusable = false;  // tried and failed: stay on the Image path
  QPointer<QOpenGLContext> m_glContext;
};
