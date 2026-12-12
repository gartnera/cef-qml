#include "servoapi.h"

#include <QByteArray>
#include <QtGlobal>

#include <type_traits>

#include <dlfcn.h>

namespace {

bool inProcess() {
  return qEnvironmentVariableIntValue("SERVO_QML_IN_PROCESS") == 1;
}

// libservo_qml.so, found through this plugin's RUNPATH (the build
// directory, or the runtime directory next to libcef.so).
const ServoApi* loadInProcess() {
  void* lib = ::dlopen("libservo_qml.so", RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    qWarning("ServoWebView: cannot load libservo_qml.so: %s", ::dlerror());
    return nullptr;
  }
  static ServoApi api{};
  bool ok = true;
  auto sym = [&](auto& slot, const char* name) {
    void* p = ::dlsym(lib, name);
    if (!p) {
      qWarning("ServoWebView: libservo_qml.so lacks %s", name);
      ok = false;
    }
    slot = reinterpret_cast<std::remove_reference_t<decltype(slot)>>(p);
  };
  sym(api.init, "servo_qml_init");
  sym(api.spin, "servo_qml_spin");
  sym(api.shutdown, "servo_qml_shutdown");
  sym(api.running, "servo_qml_running");
  sym(api.view_new, "servo_qml_view_new");
  sym(api.view_free, "servo_qml_view_free");
  sym(api.view_load, "servo_qml_view_load");
  sym(api.view_reload, "servo_qml_view_reload");
  sym(api.view_go_back, "servo_qml_view_go_back");
  sym(api.view_go_forward, "servo_qml_view_go_forward");
  sym(api.view_resize, "servo_qml_view_resize");
  sym(api.view_set_scale, "servo_qml_view_set_scale");
  sym(api.view_set_zoom, "servo_qml_view_set_zoom");
  sym(api.view_set_visible, "servo_qml_view_set_visible");
  sym(api.view_set_focused, "servo_qml_view_set_focused");
  sym(api.view_mouse_move, "servo_qml_view_mouse_move");
  sym(api.view_mouse_leave, "servo_qml_view_mouse_leave");
  sym(api.view_mouse_button, "servo_qml_view_mouse_button");
  sym(api.view_wheel, "servo_qml_view_wheel");
  sym(api.view_key, "servo_qml_view_key");
  sym(api.view_evaluate_javascript, "servo_qml_view_evaluate_javascript");
  return ok ? &api : nullptr;
}

}  // namespace

const ServoApi* servoApi() {
  static const ServoApi* api = inProcess() ? loadInProcess() : servoIpcApi();
  return api;
}

QString servoApiMode() {
  return inProcess() ? QStringLiteral("in-process") : QStringLiteral("process");
}
