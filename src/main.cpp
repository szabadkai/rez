// ─────────────────────────────────────────────────────────────────────────────
// main.cpp — application entry point
//
// Every Qt application follows this minimal structure:
//   1. Create a QApplication object — initialises the Qt platform layer,
//      parses command-line arguments, loads platform plugins (e.g., cocoa
//      on macOS), and sets up the event loop infrastructure.
//   2. Create and show the main window.
//   3. Call app.exec() — enters the event loop.  This function blocks until
//      the last window is closed (or QApplication::quit() is called).
//      While blocked it continuously processes OS events (mouse clicks,
//      key presses, timer fires, network data, …) and dispatches them to
//      the appropriate widgets and slots.
//   4. Return the exit code from exec() to the OS.  0 = success.
// ─────────────────────────────────────────────────────────────────────────────

#include <QApplication>    // QApplication — must exist before any Qt widget
#include <QSurfaceFormat>  // QSurfaceFormat — requested OpenGL context format
#include "mainwindow.h"

int main(int argc, char* argv[]) {
    // Request a modern OpenGL context before QApplication is constructed.
    // QOpenGLWidget uses this default format when it creates its internal
    // context.  OpenGL 3.2 Core is the baseline profile supported by macOS for
    // shader-based rendering, and it is enough for VBOs/VAOs/depth testing.
    QSurfaceFormat glFormat;
    glFormat.setVersion(3, 2);
    glFormat.setProfile(QSurfaceFormat::CoreProfile);
    glFormat.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(glFormat);

    // QApplication processes argc/argv for Qt-specific flags (e.g. -style,
    // -platform) and removes them, leaving only application-specific args.
    QApplication app(argc, argv);

    // Application metadata — shown in dialogs, macOS dock info, etc.
    app.setApplicationName("cppSlicer");
    app.setApplicationVersion("1.0");
    app.setOrganizationName("cppSlicer");

    // Construct the main window.  Because no parent is passed, it becomes a
    // top-level window.  Its destructor will run when main() returns.
    cppSlicer::MainWindow window;

    // show() makes the window visible.  Without this it would be created but
    // never appear on screen.  For a QMainWindow, show() displays the window
    // in its "normal" (non-maximised, non-fullscreen) state.
    window.show();

    // Enter the event loop.  Returns when the application quits.
    return app.exec();
}
