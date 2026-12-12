#include "dmabufimporter.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSurface>
#include <QtGui/qopenglcontext_platform.h>

#if defined(CEFQML_HAVE_EGL)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif

Q_LOGGING_CATEGORY(lcDmabuf, "cefqml.dmabuf")

namespace {

#if defined(CEFQML_HAVE_EGL)
using ImageTargetTexture2D = void (*)(GLenum target, void* image);

struct Egl {
  PFNEGLCREATEIMAGEKHRPROC createImage = nullptr;
  PFNEGLDESTROYIMAGEKHRPROC destroyImage = nullptr;
  ImageTargetTexture2D imageTargetTexture2D = nullptr;
  bool modifiers = false;
};

Egl& egl() {
  static Egl e;
  return e;
}
#endif

// The current context and surface, restored on scope exit: with the basic
// render loop the scene graph's context lives on the GUI thread too.
class CurrentContextGuard {
 public:
  CurrentContextGuard()
      : m_context(QOpenGLContext::currentContext()),
        m_surface(m_context ? m_context->surface() : nullptr) {}
  ~CurrentContextGuard() {
    if (m_context && m_surface)
      m_context->makeCurrent(m_surface);
    else if (QOpenGLContext* c = QOpenGLContext::currentContext())
      c->doneCurrent();
  }

 private:
  QOpenGLContext* m_context;
  QSurface* m_surface;
};

QString probe() {
#if !defined(CEFQML_HAVE_EGL)
  return QStringLiteral("built without EGL headers");
#else
  if (QQuickWindow::graphicsApi() != QSGRendererInterface::OpenGL)
    return QStringLiteral("Qt Quick does not render with OpenGL (QSG_RHI_BACKEND)");
  CurrentContextGuard guard;
  QOpenGLContext ctx;
  if (!ctx.create())
    return QStringLiteral("no OpenGL context");
  auto* native = ctx.nativeInterface<QNativeInterface::QEGLContext>();
  if (!native)
    return QStringLiteral("OpenGL is not on EGL here (platform %1)")
        .arg(QGuiApplication::platformName());
  const EGLDisplay display = native->display();
  const QByteArray exts = eglQueryString(display, EGL_EXTENSIONS);
  if (!exts.contains("EGL_EXT_image_dma_buf_import"))
    return QStringLiteral("EGL_EXT_image_dma_buf_import missing");
  Egl& e = egl();
  e.modifiers = exts.contains("EGL_EXT_image_dma_buf_import_modifiers");
  e.createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(
      eglGetProcAddress("eglCreateImageKHR"));
  e.destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(
      eglGetProcAddress("eglDestroyImageKHR"));
  e.imageTargetTexture2D = reinterpret_cast<ImageTargetTexture2D>(
      eglGetProcAddress("glEGLImageTargetTexture2DOES"));
  if (!e.createImage || !e.destroyImage || !e.imageTargetTexture2D)
    return QStringLiteral("EGLImage entry points missing");
  if (ctx.format().majorVersion() < 3)
    return QStringLiteral("needs OpenGL (ES) 3 for glBlitFramebuffer");
  return QString();
#endif
}

bool requested() {
  return qEnvironmentVariableIntValue("CEF_QML_ACCELERATED_PAINT") == 1;
}

const QString& reason() {
  static const QString r = requested() ? probe() : QString();
  return r;
}

}  // namespace

bool DmabufImporter::enabled() {
  if (!requested())
    return false;
  static const bool ok = [] {
    if (!reason().isEmpty()) {
      qCWarning(lcDmabuf).noquote()
          << "CEF_QML_ACCELERATED_PAINT: unavailable (" + reason() +
                 "); using CPU frames";
      return false;
    }
    qCInfo(lcDmabuf) << "CEF_QML_ACCELERATED_PAINT: importing GPU frames";
    return true;
  }();
  return ok;
}

QString DmabufImporter::unavailableReason() {
  return reason();
}

DmabufImporter::DmabufImporter() = default;

DmabufImporter::~DmabufImporter() {
  if (!m_context)
    return;
  CurrentContextGuard guard;
  if (m_context->makeCurrent(m_surface.get())) {
    QOpenGLFunctions* f = m_context->functions();
    for (Slot& s : m_slots)
      if (s.texture)
        f->glDeleteTextures(1, &s.texture);
    if (m_source)
      f->glDeleteTextures(1, &m_source);
    if (m_readFbo)
      f->glDeleteFramebuffers(1, &m_readFbo);
    if (m_drawFbo)
      f->glDeleteFramebuffers(1, &m_drawFbo);
    m_context->doneCurrent();
  }
}

bool DmabufImporter::ensureContext(QOpenGLContext* sceneGraphContext) {
  if (m_context && m_shareContext == sceneGraphContext)
    return true;
  if (m_context)
    return false;  // the window's context changed: not supported
  auto surface = std::make_unique<QOffscreenSurface>();
  surface->setFormat(sceneGraphContext->format());
  surface->create();
  auto context = std::make_unique<QOpenGLContext>();
  context->setFormat(sceneGraphContext->format());
  context->setShareContext(sceneGraphContext);
  if (!context->create() || !context->shareContext())
    return false;
  m_surface = std::move(surface);
  m_context = std::move(context);
  m_shareContext = sceneGraphContext;
  return true;
}

bool DmabufImporter::import(QOpenGLContext* sceneGraphContext, const Frame& frame) {
#if !defined(CEFQML_HAVE_EGL)
  Q_UNUSED(sceneGraphContext);
  Q_UNUSED(frame);
  return false;
#else
  auto fail = [this](const char* what) {
    if (!m_warned)
      qCWarning(lcDmabuf) << "GPU frame import failed:" << what;
    m_warned = true;
    return false;
  };
  if (!sceneGraphContext || frame.planeCount < 1 || frame.planeCount > 4 ||
      frame.width <= 0 || frame.height <= 0 || frame.visibleWidth <= 0 ||
      frame.visibleHeight <= 0)
    return fail("no scene graph context or bad frame");

  CurrentContextGuard guard;
  if (!ensureContext(sceneGraphContext) || !m_context->makeCurrent(m_surface.get()))
    return fail("cannot make a shared GL context current");
  auto* native = m_context->nativeInterface<QNativeInterface::QEGLContext>();
  if (!native)
    return fail("not an EGL context");
  const Egl& e = egl();

  // EGL_DMA_BUF_PLANEn_{FD,OFFSET,PITCH,MODIFIER_LO,MODIFIER_HI}_EXT.
  static const EGLint planeAttrs[4][5] = {
      {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
       EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT,
       EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
       EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT,
       EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
  };
  constexpr uint64_t kInvalidModifier = 0x00ffffffffffffffULL;  // DRM_FORMAT_MOD_INVALID
  const bool withModifier = e.modifiers && frame.modifier != kInvalidModifier;
  EGLint attrs[64];
  int n = 0;
  attrs[n++] = EGL_WIDTH;
  attrs[n++] = frame.width;
  attrs[n++] = EGL_HEIGHT;
  attrs[n++] = frame.height;
  attrs[n++] = EGL_LINUX_DRM_FOURCC_EXT;
  attrs[n++] = EGLint(frame.fourcc);
  for (int i = 0; i < frame.planeCount; ++i) {
    attrs[n++] = planeAttrs[i][0];
    attrs[n++] = frame.planes[i].fd;
    attrs[n++] = planeAttrs[i][1];
    attrs[n++] = EGLint(frame.planes[i].offset);
    attrs[n++] = planeAttrs[i][2];
    attrs[n++] = EGLint(frame.planes[i].stride);
    if (withModifier) {
      attrs[n++] = planeAttrs[i][3];
      attrs[n++] = EGLint(frame.modifier & 0xffffffffu);
      attrs[n++] = planeAttrs[i][4];
      attrs[n++] = EGLint(frame.modifier >> 32);
    }
  }
  attrs[n++] = EGL_NONE;

  const EGLDisplay display = native->display();
  EGLImageKHR image =
      e.createImage(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attrs);
  if (image == EGL_NO_IMAGE_KHR)
    return fail("eglCreateImageKHR");

  QOpenGLExtraFunctions* f = m_context->extraFunctions();
  if (!m_source) {
    f->glGenTextures(1, &m_source);
    f->glGenFramebuffers(1, &m_readFbo);
    f->glGenFramebuffers(1, &m_drawFbo);
  }
  f->glBindTexture(GL_TEXTURE_2D, m_source);
  e.imageTargetTexture2D(GL_TEXTURE_2D, image);

  // Round robin over the slots the scene graph is not showing and did not
  // just take: the oldest free one has had the longest to leave the GPU.
  int slot = m_next;
  while (slot == m_front || slot == m_shown)
    slot = (slot + 1) % kSlots;
  m_next = (slot + 1) % kSlots;
  Slot& s = m_slots[slot];
  const QSize size(frame.visibleWidth, frame.visibleHeight);
  if (!s.texture || s.size != size) {
    if (!s.texture)
      f->glGenTextures(1, &s.texture);
    f->glBindTexture(GL_TEXTURE_2D, s.texture);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.width(), size.height(), 0, GL_RGBA,
                    GL_UNSIGNED_BYTE, nullptr);
    s.size = size;
  }

  f->glBindFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
  f->glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                            m_source, 0);
  f->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);
  f->glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                            s.texture, 0);
  const bool complete =
      f->glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
      f->glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  if (complete)
    f->glBlitFramebuffer(frame.visibleX, frame.visibleY, frame.visibleX + size.width(),
                         frame.visibleY + size.height(), 0, 0, size.width(),
                         size.height(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
  f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
  // The copy must be complete before CEF reuses the buffer (when this
  // callback returns) and before the scene graph's context samples it.
  f->glFinish();
  e.destroyImage(display, image);
  m_context->doneCurrent();
  if (!complete)
    return fail("framebuffer incomplete");
  m_front = slot;
  return true;
#endif
}

unsigned int DmabufImporter::takeFront(QSize* size) {
  if (m_front < 0)
    return 0;
  m_shown = m_front;
  if (size)
    *size = m_slots[m_front].size;
  return m_slots[m_front].texture;
}
