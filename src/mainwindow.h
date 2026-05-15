#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// mainwindow.h — the application's main window
//
// Qt's MVC-style app structure:
//   QApplication  — manages the event loop and platform resources
//   QMainWindow   — the top-level window frame (menu bar, status bar, central widget)
//   QWidget       — everything visible is a QWidget (button, label, text box …)
//
// This class owns:
//   - The entire UI (built programmatically, no .ui file)
//   - The loaded Mesh data
//   - A QFutureWatcher to monitor background work done with QtConcurrent
//
// Threading model:
//   Qt's GUI runs entirely on the MAIN thread.  All widget operations (setText,
//   setValue, show, hide …) must happen on the main thread.
//   Long operations (slicing millions of triangles, writing hundreds of PNGs)
//   run on a WORKER THREAD via QtConcurrent::run().
//   Progress updates cross the thread boundary using QMetaObject::invokeMethod
//   with Qt::QueuedConnection, which posts an event to the main-thread queue.
// ─────────────────────────────────────────────────────────────────────────────

// Qt module includes
#include <QFutureWatcher>   // QFutureWatcher — monitors QFuture from any thread
#include <QMainWindow>      // QMainWindow — top-level window with menu/status bar

// Our data types
#include "mesh.h"
#include "slicer.h"
#include "slicerenderer.h"

// Forward-declare Qt widget types used only as pointers in this header.
// This avoids pulling in the heavy Qt widget headers into every .cpp that
// includes mainwindow.h.  The full headers are included in mainwindow.cpp.
QT_BEGIN_NAMESPACE
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
QT_END_NAMESPACE

namespace cppSlicer {

class MeshViewer;

struct SliceJobResult {
    bool ok = false;
    std::vector<Layer> layers;
};

class MainWindow : public QMainWindow {
    // Q_OBJECT is a mandatory macro for any class that uses Qt signals/slots.
    // It triggers the Meta-Object Compiler (moc) to generate boilerplate code
    // for signal/slot introspection at runtime.
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    // ── Slots ─────────────────────────────────────────────────────────────────
    // A "slot" is a regular member function that can also be connected to
    // a Qt "signal".  When the signal fires, the slot is called automatically.
    // The `slots` keyword is processed by moc (not standard C++).

    // Called when the user clicks "Open…" to pick a 3D file.
    void onOpenFile();

    // Called when the user clicks "Load Sample Rook".
    void onLoadSampleModel();

    // Called when the user clicks "Browse…" to pick an output directory.
    void onBrowseOutputDir();

    // Called when the user clicks "Slice" to start the slicing pipeline.
    void onSlice();

    // Called by m_watcher when the background slice job finishes.
    void onSliceFinished();

    // Called when the user moves the layer preview slider.
    void onLayerSliderChanged(int value);

private:
    // ── UI construction ───────────────────────────────────────────────────────
    void buildUI();

    // Enable or disable all interactive controls.
    // Called with false at the start of slicing, true when done.
    void setUIEnabled(bool enabled);

    // Update the status label text.
    void updateStatus(const QString& msg);

    // Shared loader used by both file dialog and bundled sample model.
    bool loadMeshFromPath(const QString& path);

    // Layer preview helpers.
    void resetLayerPreview();
    void updateLayerPreview(int layerIndex);

    // ── Widget pointers ───────────────────────────────────────────────────────
    // These are raw pointers managed by Qt's parent-child ownership system.
    // When a parent widget is destroyed, it deletes all its children.
    // We never call `delete` on these directly.

    QLabel*        m_fileLabel     = nullptr;  // shows current file name
    MeshViewer*    m_meshViewer    = nullptr;  // interactive 3D mesh preview
    QPushButton*   m_sampleBtn     = nullptr;  // loads bundled rook model
    QDoubleSpinBox* m_thicknessBox = nullptr;  // slice thickness in mm
    QSpinBox*      m_resolutionBox = nullptr;  // output image width in px
    QLineEdit*     m_outDirEdit    = nullptr;  // output directory path
    QPushButton*   m_browseBtn     = nullptr;  // "Browse…" button
    QPushButton*   m_sliceBtn      = nullptr;  // "Slice" button
    QProgressBar*  m_progressBar   = nullptr;  // progress during slicing
    QLabel*        m_layerPreviewLabel = nullptr; // rendered layer image
    QLabel*        m_layerInfoLabel = nullptr;    // current layer / Z text
    QSlider*       m_layerSlider = nullptr;       // scrolls generated layers
    QLabel*        m_statusLabel   = nullptr;  // status text at the bottom

    // ── Application data ──────────────────────────────────────────────────────
    Mesh m_mesh;                       // the currently loaded 3D mesh
    std::vector<Layer> m_layers;       // last generated layers for preview
    RenderParams m_lastRenderParams;   // render settings used for preview
    int  m_totalLayers = 0;            // filled in when the slicer reports total count

    // QFutureWatcher<T> monitors a QFuture<T> returned by QtConcurrent::run().
    // It emits finished() when the job completes, allowing us to retrieve the
    // result on the main thread without polling.
    // T = SliceJobResult (success flag + generated layers for preview).
    QFutureWatcher<SliceJobResult> m_watcher;
};

} // namespace cppSlicer
