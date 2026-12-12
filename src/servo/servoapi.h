#pragma once

#include <QString>

#include "servo_qml.h"

// The servo_qml C API (servo/include/servo_qml.h) as a table, so that
// ServoWebView can run Servo either
//  - out of process (default): servo-qml-host runs libservo_qml.so and
//    this table talks to it over a socket (servoipcclient.cpp). A crash of
//    Servo takes down the host, not the application: views get `crashed`
//    and the next view starts a new host.
//  - in process (SERVO_QML_IN_PROCESS=1): libservo_qml.so is loaded into
//    this process and the table points at it.
// Both implement the same contract (threading, callbacks inside spin).
struct ServoApi {
  bool (*init)(const ServoQmlConfig* config);
  void (*spin)(void);
  void (*shutdown)(void);
  bool (*running)(void);
  ServoQmlView* (*view_new)(uint32_t width, uint32_t height, float scale, const char* url,
                            const ServoQmlViewCallbacks* callbacks, void* user);
  void (*view_free)(ServoQmlView* view);
  bool (*view_load)(ServoQmlView* view, const char* url);
  void (*view_reload)(ServoQmlView* view);
  void (*view_go_back)(ServoQmlView* view);
  void (*view_go_forward)(ServoQmlView* view);
  void (*view_resize)(ServoQmlView* view, uint32_t width, uint32_t height);
  void (*view_set_scale)(ServoQmlView* view, float scale);
  void (*view_set_zoom)(ServoQmlView* view, float zoom);
  void (*view_set_visible)(ServoQmlView* view, bool visible);
  void (*view_set_focused)(ServoQmlView* view, bool focused);
  void (*view_mouse_move)(ServoQmlView* view, float x, float y);
  void (*view_mouse_leave)(ServoQmlView* view);
  void (*view_mouse_button)(ServoQmlView* view, bool down, int button, float x, float y);
  void (*view_wheel)(ServoQmlView* view, double dx, double dy, int mode, float x, float y);
  void (*view_key)(ServoQmlView* view, bool down, const char* key, const char* code,
                   int location, uint32_t modifiers, bool repeat);
  void (*view_evaluate_javascript)(ServoQmlView* view, const char* script,
                                   ServoQmlJsCallback done, void* user);

  // Out of process only (null in process).
  // The host's process id, 0 when it is not running.
  qint64 (*process_id)(void);
  // Makes the host abort (SERVO_QML_ALLOW_TEST_CRASH=1 only).
  void (*crash_for_testing)(void);
};

// The table in use, chosen on first call; nullptr (with a warning) when
// the in-process library cannot be loaded.
const ServoApi* servoApi();
// "process" or "in-process".
QString servoApiMode();

// servoipcclient.cpp
const ServoApi* servoIpcApi();
