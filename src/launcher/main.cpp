// cef-qml: runs a QML browser frame with the CefQml (and, when installed,
// ServoQml / WebKitQml) modules on the import path, so a frame needs no
// build step of its own.
//
//   cef-qml [--dev] [file.qml] [urls...]
//   cef-qml --init [--force]
//
// Without a file it runs main.qml (dev.qml with --dev) from the user's frame
// directory, $XDG_CONFIG_HOME/cef-qml (inside the Flatpak:
// ~/.var/app/<app id>/config/cef-qml), and falls back to the bundled
// reference browser. --init copies the reference browser there as a starting
// point. Other arguments reach QML through Qt.application.arguments.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QUrl>

#include <cstdio>

namespace {

// Paths of the installed tree relative to this executable (meson.build).
QString installedPath(const char* relative) {
  return QDir::cleanPath(QCoreApplication::applicationDirPath() + QLatin1Char('/') +
                         QString::fromUtf8(relative));
}

QString userFrameDir() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
         QStringLiteral("/cef-qml");
}

QString bundledBrowserDir() {
  return installedPath(CEFQML_LAUNCHER_DATA_DIR "/examples/browser");
}

void usage(FILE* out) {
  std::fprintf(out,
               "Usage: cef-qml [--dev] [file.qml] [urls...]\n"
               "       cef-qml --init [--force]\n"
               "\n"
               "Runs a QML browser frame. Without file.qml: main.qml (dev.qml with --dev,\n"
               "which reloads on save) from %s,\n"
               "else the bundled reference browser.\n"
               "\n"
               "  --init     copy the reference browser to that directory to customize\n"
               "  --force    with --init: overwrite files already there\n"
               "  --dev      run dev.qml instead of main.qml (live reload)\n",
               qPrintable(QDir::toNativeSeparators(userFrameDir())));
}

int init(bool force) {
  const QDir from(bundledBrowserDir());
  const QString to = userFrameDir();
  if (!from.exists()) {
    std::fprintf(stderr, "cef-qml: reference browser not found at %s\n", qPrintable(from.path()));
    return 1;
  }
  if (!QDir().mkpath(to)) {
    std::fprintf(stderr, "cef-qml: cannot create %s\n", qPrintable(to));
    return 1;
  }
  int copied = 0;
  for (const QFileInfo& f : from.entryInfoList({QStringLiteral("*.qml"), QStringLiteral("*.js")},
                                               QDir::Files)) {
    const QString target = to + QLatin1Char('/') + f.fileName();
    if (QFileInfo::exists(target)) {
      if (!force) {
        std::fprintf(stderr, "cef-qml: %s exists (--force overwrites)\n", qPrintable(target));
        continue;
      }
      QFile::remove(target);
    }
    if (!QFile::copy(f.filePath(), target)) {
      std::fprintf(stderr, "cef-qml: cannot write %s\n", qPrintable(target));
      return 1;
    }
    // Copies of read-only installed files would be read-only too.
    QFile::setPermissions(target, QFile::permissions(target) | QFile::WriteOwner);
    ++copied;
  }
  std::printf("cef-qml: %d file(s) in %s\n"
              "Edit BrowserApp.qml there; 'cef-qml' runs it, 'cef-qml --dev' reloads it on save.\n",
              copied, qPrintable(QDir::toNativeSeparators(to)));
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  bool dev = false, doInit = false, force = false, help = false;
  QString file;
  for (int i = 1; i < argc; ++i) {
    const QString a = QString::fromLocal8Bit(argv[i]);
    if (a == QLatin1String("--help") || a == QLatin1String("-h"))
      help = true;
    else if (a == QLatin1String("--dev"))
      dev = true;
    else if (a == QLatin1String("--init"))
      doInit = true;
    else if (a == QLatin1String("--force"))
      force = true;
    else if (file.isEmpty() && a.endsWith(QLatin1String(".qml")))
      file = a;
  }
  QCoreApplication::setApplicationName(QStringLiteral("cef-qml"));
  if (help || doInit) {
    // No window: these work without a display.
    QCoreApplication app(argc, argv);
    if (help) {
      usage(stdout);
      return 0;
    }
    return init(force);
  }

  QGuiApplication app(argc, argv);
  // In a Flatpak the window's app id must match the exported desktop
  // file for the shell to give it the right name and icon.
  const QByteArray flatpakId = qgetenv("FLATPAK_ID");
  if (!flatpakId.isEmpty())
    QGuiApplication::setDesktopFileName(QString::fromUtf8(flatpakId));
  if (file.isEmpty()) {
    const QString name = dev ? QStringLiteral("dev.qml") : QStringLiteral("main.qml");
    file = userFrameDir() + QLatin1Char('/') + name;
    if (!QFileInfo::exists(file))
      file = bundledBrowserDir() + QLatin1Char('/') + name;
  }
  if (!QFileInfo::exists(file)) {
    std::fprintf(stderr, "cef-qml: %s not found\n", qPrintable(file));
    usage(stderr);
    return 1;
  }

  QQmlApplicationEngine engine;
  engine.addImportPath(installedPath(CEFQML_LAUNCHER_QML_DIR));
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
      [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.load(QUrl::fromLocalFile(QFileInfo(file).absoluteFilePath()));
  return app.exec();
}
