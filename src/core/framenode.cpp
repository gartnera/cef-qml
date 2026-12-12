#include "framenode.h"

#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QtGui/qtguiglobal.h>

#if QT_CONFIG(opengl)
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QtQuick/qsgtexture_platform.h>
#endif

#include <algorithm>
#include <vector>

#ifndef GL_BGRA
#define GL_BGRA 0x80E1  // == GL_BGRA_EXT (EXT_texture_format_BGRA8888)
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif

namespace {

enum class Layout { Other, BGRA, RGBA };

Layout layoutOf(const QImage& image) {
  switch (image.format()) {
    case QImage::Format_ARGB32:
    case QImage::Format_ARGB32_Premultiplied:
    case QImage::Format_RGB32:
      // 0xAARRGGBB words: B, G, R, A in memory on little endian.
      return QSysInfo::ByteOrder == QSysInfo::LittleEndian ? Layout::BGRA
                                                           : Layout::Other;
    case QImage::Format_RGBA8888:
    case QImage::Format_RGBA8888_Premultiplied:
    case QImage::Format_RGBX8888:
      return Layout::RGBA;
    default:
      return Layout::Other;
  }
}

// Merged [top, bottom) row ranges covering `dirty`, clamped to `height`.
// Whole rows are uploaded: a row band is contiguous in the image, so this
// needs no GL_UNPACK_ROW_LENGTH (absent from OpenGL ES 2).
std::vector<std::pair<int, int>> rowBands(const QRegion& dirty, int height) {
  std::vector<std::pair<int, int>> bands;
  for (const QRect& r : dirty) {
    const int top = std::max(0, r.top());
    const int bottom = std::min(height, r.top() + r.height());
    if (top < bottom)
      bands.emplace_back(top, bottom);
  }
  std::sort(bands.begin(), bands.end());
  std::vector<std::pair<int, int>> merged;
  for (const auto& b : bands) {
    if (!merged.empty() && b.first <= merged.back().second)
      merged.back().second = std::max(merged.back().second, b.second);
    else
      merged.push_back(b);
  }
  return merged;
}

}  // namespace

FrameNode::FrameNode() {
  setFiltering(QSGTexture::Linear);
}

FrameNode::~FrameNode() {
  releaseOwned();
}

bool FrameNode::glUploadAllowed() {
  static const bool allowed =
      qgetenv("CEFQML_FRAME_UPLOAD").trimmed().toLower() != "image";
  return allowed;
}

QString FrameNode::pathName(Path path) {
  switch (path) {
    case Path::Image:
      return QStringLiteral("image");
    case Path::GLTexture:
      return QStringLiteral("gl-texture");
    case Path::External:
      return QStringLiteral("external");
    case Path::None:
      break;
  }
  return QString();
}

// Leaves the node's texture pointer dangling: callers set a new texture
// right away (QSGSimpleTextureNode::setTexture() does not take null), and
// the base destructor does not touch a texture it does not own.
void FrameNode::releaseOwned() {
  delete m_owned;
  m_owned = nullptr;
#if QT_CONFIG(opengl)
  if (m_glTexture) {
    // Nodes are destroyed on the render thread, normally with the scene
    // graph's context current. Without it (context already gone) the
    // texture went with the context.
    QOpenGLContext* current = QOpenGLContext::currentContext();
    if (current && m_glContext && QOpenGLContext::areSharing(current, m_glContext))
      current->functions()->glDeleteTextures(1, &m_glTexture);
    m_glTexture = 0;
  }
#endif
  m_glSize = QSize();
  m_glContext = nullptr;
}

void FrameNode::setExternalTexture(QSGTexture* texture) {
  if (m_path != Path::External)
    releaseOwned();
  m_path = Path::External;
  if (QSGSimpleTextureNode::texture() != texture)
    QSGSimpleTextureNode::setTexture(texture);
  else
    markDirty(QSGNode::DirtyMaterial);
}

void FrameNode::setImage(QQuickWindow* window, const QImage& image,
                         const QRegion& dirty, bool opaque) {
  if (!m_glUnusable && glUploadAllowed() && uploadGL(window, image, dirty, opaque)) {
    m_path = Path::GLTexture;
    return;
  }

  // Fallback: a new texture holding the whole image.
  if (m_glTexture)
    releaseOwned();
  QQuickWindow::CreateTextureOptions opts;
  if (opaque)
    opts |= QQuickWindow::TextureIsOpaque;
  QSGTexture* old = m_owned;
  m_owned = window->createTextureFromImage(image, opts);
  QSGSimpleTextureNode::setTexture(m_owned);
  delete old;
  m_path = Path::Image;
}

bool FrameNode::uploadGL(QQuickWindow* window, const QImage& image,
                         const QRegion& dirty, bool opaque) {
#if QT_CONFIG(opengl)
  if (window->rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL)
    return false;
  QOpenGLContext* ctx = QOpenGLContext::currentContext();
  if (!ctx) {
    // Not called with the scene graph's context current (some render loop
    // we do not know): stay on the portable path.
    m_glUnusable = true;
    return false;
  }
  const Layout layout = layoutOf(image);
  if (layout == Layout::Other || image.bytesPerLine() != image.width() * 4)
    return false;  // this frame only; the next one may be uploadable

  int internalFormat = 0;
  int format = 0;
  if (layout == Layout::RGBA) {
    internalFormat = ctx->isOpenGLES() ? GL_RGBA : GL_RGBA8;
    format = GL_RGBA;
  } else if (!ctx->isOpenGLES()) {
    internalFormat = GL_RGBA8;
    format = GL_BGRA;
  } else if (ctx->hasExtension("GL_EXT_texture_format_BGRA8888")) {
    internalFormat = GL_BGRA;  // ES: internal format must match
    format = GL_BGRA;
  } else {
    m_glUnusable = true;  // ES without BGRA uploads: every CEF frame fails
    return false;
  }

  QOpenGLFunctions* f = ctx->functions();
  GLint prevTexture = 0;
  GLint prevAlignment = 4;
  f->glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTexture);
  f->glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevAlignment);
  f->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

  const QSize size = image.size();
  bool full = dirty.isEmpty();
  const bool recreate = !m_glTexture || m_glSize != size || m_glFormat != format ||
                        !m_glContext || !QOpenGLContext::areSharing(ctx, m_glContext);
  if (recreate) {
    releaseOwned();
    f->glGenTextures(1, &m_glTexture);
    f->glBindTexture(GL_TEXTURE_2D, m_glTexture);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    f->glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, size.width(), size.height(),
                    0, GLenum(format), GL_UNSIGNED_BYTE, image.constBits());
    m_glSize = size;
    m_glFormat = format;
    m_glContext = ctx;
    full = false;  // uploaded already
  } else {
    f->glBindTexture(GL_TEXTURE_2D, m_glTexture);
    if (full) {
      f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size.width(), size.height(),
                         GLenum(format), GL_UNSIGNED_BYTE, image.constBits());
    } else {
      for (const auto& [top, bottom] : rowBands(dirty, size.height()))
        f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, top, size.width(), bottom - top,
                           GLenum(format), GL_UNSIGNED_BYTE, image.constScanLine(top));
    }
  }

  f->glBindTexture(GL_TEXTURE_2D, GLuint(prevTexture));
  f->glPixelStorei(GL_UNPACK_ALIGNMENT, prevAlignment);

  if (!m_owned || recreate || m_glOpaque != opaque) {
    QQuickWindow::CreateTextureOptions opts;
    if (!opaque)
      opts |= QQuickWindow::TextureHasAlphaChannel;
    delete m_owned;
    m_owned = QNativeInterface::QSGOpenGLTexture::fromNative(m_glTexture, window,
                                                             size, opts);
    m_glOpaque = opaque;
    QSGSimpleTextureNode::setTexture(m_owned);
  } else {
    if (texture() != m_owned)
      QSGSimpleTextureNode::setTexture(m_owned);
    // Same texture object, new contents.
    markDirty(QSGNode::DirtyMaterial);
  }
  return true;
#else
  Q_UNUSED(window);
  Q_UNUSED(image);
  Q_UNUSED(dirty);
  Q_UNUSED(opaque);
  return false;
#endif
}
