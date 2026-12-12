#pragma once

// A WPEPlatform implementation (WPEDisplay, WPEToplevel, WPEView) whose
// views draw into a QQuickItem: WebKit hands each rendered frame to
// render_buffer, which passes it to the item (WpeWebView); the item reports
// back when the frame is on screen so WebKit paces itself to Qt's frames.
//
// One display per process (the first one constructed is WPE's primary
// display); one toplevel per view, sized like the item.

#include <wpe/wpe-platform.h>

class WpeWebView;

G_BEGIN_DECLS

#define CEFQML_TYPE_WPE_DISPLAY (cefqml_wpe_display_get_type())
G_DECLARE_FINAL_TYPE(CefQmlWpeDisplay, cefqml_wpe_display, CEFQML, WPE_DISPLAY, WPEDisplay)

#define CEFQML_TYPE_WPE_TOPLEVEL (cefqml_wpe_toplevel_get_type())
G_DECLARE_FINAL_TYPE(CefQmlWpeToplevel, cefqml_wpe_toplevel, CEFQML, WPE_TOPLEVEL, WPEToplevel)

#define CEFQML_TYPE_WPE_VIEW (cefqml_wpe_view_get_type())
G_DECLARE_FINAL_TYPE(CefQmlWpeView, cefqml_wpe_view, CEFQML, WPE_VIEW, WPEView)

G_END_DECLS

// The process-wide display (created and connected on first use).
WPEDisplay* cefqmlWpeDisplay();
// The item a view draws into; null detaches it (frames are then dropped).
void cefqmlWpeViewSetItem(CefQmlWpeView* view, WpeWebView* item);
