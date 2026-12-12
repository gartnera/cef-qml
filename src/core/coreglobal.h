#pragma once

#include <QtGlobal>

#if defined(CEFQML_CORE_LIBRARY)
#define CEFQML_CORE_EXPORT Q_DECL_EXPORT
#else
#define CEFQML_CORE_EXPORT Q_DECL_IMPORT
#endif
