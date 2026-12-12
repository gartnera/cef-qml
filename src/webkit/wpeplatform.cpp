#include "wpeplatform.h"

#include "wpewebview.h"

struct _CefQmlWpeDisplay {
  WPEDisplay parent_instance;
};

struct _CefQmlWpeToplevel {
  WPEToplevel parent_instance;
};

struct _CefQmlWpeView {
  WPEView parent_instance;
  WpeWebView* item;
};

G_DEFINE_FINAL_TYPE(CefQmlWpeDisplay, cefqml_wpe_display, WPE_TYPE_DISPLAY)
G_DEFINE_FINAL_TYPE(CefQmlWpeToplevel, cefqml_wpe_toplevel, WPE_TYPE_TOPLEVEL)
G_DEFINE_FINAL_TYPE(CefQmlWpeView, cefqml_wpe_view, WPE_TYPE_VIEW)

// --- Display ---------------------------------------------------------------

static gboolean displayConnect(WPEDisplay*, GError**) {
  return TRUE;
}

// WPEDisplay gives each new view a toplevel of its own (create_toplevel),
// as WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL defaults to true.
static WPEView* displayCreateView(WPEDisplay* display) {
  return WPE_VIEW(g_object_new(CEFQML_TYPE_WPE_VIEW, "display", display, nullptr));
}

static WPEToplevel* displayCreateToplevel(WPEDisplay* display, guint) {
  return WPE_TOPLEVEL(g_object_new(CEFQML_TYPE_WPE_TOPLEVEL, "display", display, nullptr));
}

// No get_drm_device / get_egl_display: WebKit renders with its CPU
// (Skia raster) path into shared-memory buffers, which FrameNode uploads.

static void cefqml_wpe_display_class_init(CefQmlWpeDisplayClass* klass) {
  WPEDisplayClass* displayClass = WPE_DISPLAY_CLASS(klass);
  displayClass->connect = displayConnect;
  displayClass->create_view = displayCreateView;
  displayClass->create_toplevel = displayCreateToplevel;
}

static void cefqml_wpe_display_init(CefQmlWpeDisplay*) {}

WPEDisplay* cefqmlWpeDisplay() {
  static WPEDisplay* display = [] {
    auto* d = WPE_DISPLAY(g_object_new(CEFQML_TYPE_WPE_DISPLAY, nullptr));
    GError* error = nullptr;
    if (!wpe_display_connect(d, &error)) {
      g_warning("WebKitWebView: cannot connect the WPE display: %s", error->message);
      g_error_free(error);
    }
    wpe_display_set_primary(d);
    return d;  // kept for the process lifetime
  }();
  return display;
}

// --- Toplevel ----------------------------------------------------------------

static void toplevelConstructed(GObject* object) {
  G_OBJECT_CLASS(cefqml_wpe_toplevel_parent_class)->constructed(object);
  wpe_toplevel_state_changed(WPE_TOPLEVEL(object), WPE_TOPLEVEL_STATE_ACTIVE);
}

static gboolean toplevelResize(WPEToplevel* toplevel, int width, int height) {
  wpe_toplevel_resized(toplevel, width, height);
  wpe_toplevel_foreach_view(
      toplevel,
      [](WPEToplevel* t, WPEView* view, gpointer) -> gboolean {
        int w, h;
        wpe_toplevel_get_size(t, &w, &h);
        wpe_view_resized(view, w, h);
        return FALSE;
      },
      nullptr);
  return TRUE;
}

static gboolean toplevelSetFullscreen(WPEToplevel* toplevel, gboolean fullscreen) {
  auto state = wpe_toplevel_get_state(toplevel);
  state = WPEToplevelState(fullscreen ? (state | WPE_TOPLEVEL_STATE_FULLSCREEN)
                                      : (state & ~WPE_TOPLEVEL_STATE_FULLSCREEN));
  wpe_toplevel_state_changed(toplevel, state);
  return TRUE;
}

static void cefqml_wpe_toplevel_class_init(CefQmlWpeToplevelClass* klass) {
  G_OBJECT_CLASS(klass)->constructed = toplevelConstructed;
  WPEToplevelClass* toplevelClass = WPE_TOPLEVEL_CLASS(klass);
  toplevelClass->resize = toplevelResize;
  toplevelClass->set_fullscreen = toplevelSetFullscreen;
}

static void cefqml_wpe_toplevel_init(CefQmlWpeToplevel*) {}

// --- View --------------------------------------------------------------------

static gboolean viewRenderBuffer(WPEView* view, WPEBuffer* buffer, const WPERectangle* damage,
                                 guint nDamage, GError** error) {
  auto* self = CEFQML_WPE_VIEW(view);
  if (self->item)
    return self->item->wpeRenderBuffer(buffer, damage, nDamage, error);
  // Nobody to show it to: let WebKit go on.
  wpe_view_buffer_rendered(view, buffer);
  wpe_view_buffer_released(view, buffer);
  return TRUE;
}

static void viewSetCursorFromName(WPEView* view, const char* name) {
  auto* self = CEFQML_WPE_VIEW(view);
  if (self->item)
    self->item->wpeSetCursor(name);
}

static gboolean viewCanBeMapped(WPEView*) {
  return TRUE;
}

// A view in a toplevel takes its size and is mapped (shown); the item
// controls visibility and focus from there.
static void viewToplevelChanged(WPEView* view, GParamSpec*, gpointer) {
  auto* toplevel = wpe_view_get_toplevel(view);
  if (!toplevel) {
    wpe_view_focus_out(view);
    wpe_view_unmap(view);
    return;
  }
  int width = 0;
  int height = 0;
  wpe_toplevel_get_size(toplevel, &width, &height);
  if (width && height)
    wpe_view_resized(view, width, height);
  wpe_view_map(view);
}

static void viewConstructed(GObject* object) {
  G_OBJECT_CLASS(cefqml_wpe_view_parent_class)->constructed(object);
  g_signal_connect(object, "notify::toplevel", G_CALLBACK(viewToplevelChanged), nullptr);
}

static void cefqml_wpe_view_class_init(CefQmlWpeViewClass* klass) {
  G_OBJECT_CLASS(klass)->constructed = viewConstructed;
  WPEViewClass* viewClass = WPE_VIEW_CLASS(klass);
  viewClass->render_buffer = viewRenderBuffer;
  viewClass->set_cursor_from_name = viewSetCursorFromName;
  viewClass->can_be_mapped = viewCanBeMapped;
}

static void cefqml_wpe_view_init(CefQmlWpeView* view) {
  view->item = nullptr;
}

void cefqmlWpeViewSetItem(CefQmlWpeView* view, WpeWebView* item) {
  view->item = item;
}
