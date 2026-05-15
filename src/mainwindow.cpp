// ─────────────────────────────────────────────────────────────────────────────
// mainwindow.cpp — UI construction, file loading, and threading
// ─────────────────────────────────────────────────────────────────────────────

#include "mainwindow.h"

#include "meshviewer.h"

// Qt widget headers — included here (in the .cpp) rather than in the .h to
// keep compile times down.  Only this translation unit needs the full type.
#include <QApplication>     // qApp — global application object
#include <QDoubleSpinBox>   // floating-point spinbox (for slice thickness)
#include <QFileDialog>      // open-file and directory picker dialogs
#include <QFileInfo>        // extract filename from a full path
#include <QGroupBox>        // visual grouping box
#include <QHBoxLayout>      // horizontal layout manager
#include <QLabel>           // non-interactive text / image widget
#include <QLineEdit>        // single-line text input (for directory path)
#include <QMenuBar>         // menu bar (File menu)
#include <QMessageBox>      // modal error/info dialog
#include <QProgressBar>     // progress indicator
#include <QPushButton>      // clickable button
#include <QSpinBox>         // integer spinbox (for image resolution)
#include <QStatusBar>       // status bar at the bottom of QMainWindow
#include <QVBoxLayout>      // vertical layout manager

// QtConcurrent: runs a callable on Qt's global thread pool and returns a
// QFuture<T> that can be monitored without blocking the main thread.
#include <QtConcurrent/QtConcurrent>

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// Constructor
// ─────────────────────────────────────────────────────────────────────────────
MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("cppSlicer");
    setMinimumWidth(720);

    buildUI();

    // ── Wire up the future watcher ────────────────────────────────────────────
    // QFutureWatcher::finished is emitted on the main thread when the monitored
    // QFuture completes.  We connect it to our onSliceFinished slot so we can
    // re-enable the UI and show the result without any manual polling.
    //
    // connect(sender, signal, receiver, slot) is Qt's signal-slot connection.
    // The & syntax (pointer-to-member-function) is the type-safe Qt5/6 form.
    connect(&m_watcher, &QFutureWatcher<bool>::finished,
            this,       &MainWindow::onSliceFinished);

    // ── File menu ─────────────────────────────────────────────────────────────
    QMenu* fileMenu = menuBar()->addMenu("&File");

    QAction* openAction = fileMenu->addAction("&Open…");
    openAction->setShortcut(QKeySequence::Open);  // Cmd+O on macOS, Ctrl+O elsewhere
    connect(openAction, &QAction::triggered, this, &MainWindow::onOpenFile);

    fileMenu->addSeparator();

    QAction* quitAction = fileMenu->addAction("&Quit");
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, qApp, &QCoreApplication::quit);
}

// ─────────────────────────────────────────────────────────────────────────────
// buildUI — construct and lay out all widgets
//
// Qt Layout Managers:
//   QVBoxLayout — stacks children vertically (top to bottom)
//   QHBoxLayout — arranges children horizontally (left to right)
//   addWidget   — adds a widget and gives it stretch priority 0 (natural size)
//   addStretch  — adds a flexible empty spacer (pushes widgets to the edges)
//
// Parent-child ownership:
//   When you pass `parent` to a widget constructor, Qt takes ownership and
//   will delete the child when the parent is destroyed.  Passing a layout
//   to setLayout()/addLayout() also transfers ownership.
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::buildUI() {
    // The central widget is the main content area of QMainWindow.
    // Everything we add goes into it.
    QWidget* central = new QWidget(this);
    setCentralWidget(central);

    // The outermost layout: a vertical stack of rows.
    QVBoxLayout* mainLayout = new QVBoxLayout(central);
    mainLayout->setSpacing(10);
    mainLayout->setContentsMargins(12, 12, 12, 12);

    // ── Row 1: File picker ────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("3D File", central);
        QHBoxLayout* row = new QHBoxLayout(group);

        m_fileLabel = new QLabel("(no file loaded)", group);
        // The label should expand to fill available horizontal space.
        m_fileLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        QPushButton* openBtn = new QPushButton("Open…", group);
        connect(openBtn, &QPushButton::clicked, this, &MainWindow::onOpenFile);

        row->addWidget(m_fileLabel);
        row->addWidget(openBtn);
        mainLayout->addWidget(group);
    }

    // ── Row 2: 3D preview ─────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("3D Preview", central);
        QVBoxLayout* vbox = new QVBoxLayout(group);

        // MeshViewer is intentionally a normal widget from the layout's point
        // of view.  Internally it owns the camera and handles mouse gestures.
        m_meshViewer = new MeshViewer(group);
        vbox->addWidget(m_meshViewer);

        mainLayout->addWidget(group, 1);
    }

    // ── Row 3: Slice settings ─────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("Slice Settings", central);
        QVBoxLayout* vbox = new QVBoxLayout(group);

        // Thickness spinbox
        {
            QHBoxLayout* row = new QHBoxLayout;
            row->addWidget(new QLabel("Slice thickness:"));
            m_thicknessBox = new QDoubleSpinBox(group);
            m_thicknessBox->setRange(0.01, 10.0);   // min / max in mm
            m_thicknessBox->setValue(0.1);           // default: 0.1 mm
            m_thicknessBox->setSingleStep(0.05);
            m_thicknessBox->setSuffix(" mm");
            // setDecimals controls how many decimal places are displayed.
            m_thicknessBox->setDecimals(3);
            row->addWidget(m_thicknessBox);
            row->addStretch();  // push everything left
            vbox->addLayout(row);
        }

        // Resolution spinbox
        {
            QHBoxLayout* row = new QHBoxLayout;
            row->addWidget(new QLabel("Image width:"));
            m_resolutionBox = new QSpinBox(group);
            m_resolutionBox->setRange(64, 8192);
            m_resolutionBox->setValue(1024);
            m_resolutionBox->setSingleStep(128);
            m_resolutionBox->setSuffix(" px");
            row->addWidget(m_resolutionBox);
            row->addStretch();
            vbox->addLayout(row);
        }

        mainLayout->addWidget(group);
    }

    // ── Row 4: Output directory ───────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("Output Directory", central);
        QHBoxLayout* row = new QHBoxLayout(group);

        m_outDirEdit = new QLineEdit(group);
        // Suggest the user's Desktop as a default output location.
        m_outDirEdit->setText(
            QDir::homePath() + "/Desktop/slices");
        m_outDirEdit->setPlaceholderText("Path to output folder…");

        m_browseBtn = new QPushButton("Browse…", group);
        connect(m_browseBtn, &QPushButton::clicked,
                this, &MainWindow::onBrowseOutputDir);

        row->addWidget(m_outDirEdit);
        row->addWidget(m_browseBtn);
        mainLayout->addWidget(group);
    }

    // ── Row 5: Slice button ───────────────────────────────────────────────────
    {
        m_sliceBtn = new QPushButton("Slice", central);
        m_sliceBtn->setEnabled(false);   // disabled until a mesh is loaded
        // Make the Slice button slightly taller to be the primary action.
        m_sliceBtn->setMinimumHeight(36);

        // Connect clicked signal to our slot.
        connect(m_sliceBtn, &QPushButton::clicked, this, &MainWindow::onSlice);
        mainLayout->addWidget(m_sliceBtn);
    }

    // ── Row 6: Progress bar ───────────────────────────────────────────────────
    {
        m_progressBar = new QProgressBar(central);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(0);
        m_progressBar->hide();  // hidden until slicing starts
        mainLayout->addWidget(m_progressBar);
    }

    // ── Row 7: Status label ───────────────────────────────────────────────────
    {
        m_statusLabel = new QLabel("Ready.", central);
        m_statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        mainLayout->addWidget(m_statusLabel);
    }

    // addStretch at the end pushes all the above rows to the top.
    mainLayout->addStretch();
}

// ─────────────────────────────────────────────────────────────────────────────
// setUIEnabled — enable/disable interactive controls
//
// Called with false when slicing starts (so the user can't change settings
// mid-run) and true when the job finishes.
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::setUIEnabled(bool enabled) {
    m_sliceBtn->setEnabled(enabled && !m_mesh.isEmpty());
    m_thicknessBox->setEnabled(enabled);
    m_resolutionBox->setEnabled(enabled);
    m_outDirEdit->setEnabled(enabled);
    m_browseBtn->setEnabled(enabled);
    menuBar()->setEnabled(enabled);
}

// ─────────────────────────────────────────────────────────────────────────────
// updateStatus — convenience wrapper for m_statusLabel
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::updateStatus(const QString& msg) {
    m_statusLabel->setText(msg);
}

// ─────────────────────────────────────────────────────────────────────────────
// onOpenFile — slot triggered by "Open…" button / menu action
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onOpenFile() {
    // QFileDialog::getOpenFileName shows a native OS file picker and returns
    // the selected path, or an empty string if the user cancelled.
    const QString path = QFileDialog::getOpenFileName(
        this,
        "Open 3D Mesh",
        QString(),  // empty = start in the last-used directory
        "3D Files (*.stl *.obj);;STL Files (*.stl);;OBJ Files (*.obj);;All Files (*)"
    );
    if (path.isEmpty()) return;  // user cancelled

    // Load the mesh.  The call might take a second for large files.
    // For very large files (>100MB), we'd want to run this on a thread too,
    // but for simplicity we load synchronously here.
    std::string errMsg;
    bool ok = false;

    // Dispatch to the right loader based on file extension.
    // Qt::CaseInsensitive makes the comparison work on all platforms.
    if (path.endsWith(".obj", Qt::CaseInsensitive)) {
        ok = m_mesh.loadOBJ(path.toStdString(), errMsg);
    } else {
        // Assume STL for anything else (including .stl explicitly).
        ok = m_mesh.loadSTL(path.toStdString(), errMsg);
    }

    if (!ok) {
        // QMessageBox::critical shows a modal error dialog and waits for OK.
        QMessageBox::critical(this, "Load Error",
                              QString::fromStdString(errMsg));
        return;
    }

    // Update UI to reflect the loaded file.
    const QFileInfo fi(path);
    m_meshViewer->setMesh(m_mesh);
    m_fileLabel->setText(
        QString("%1  (%2 triangles)")
            .arg(fi.fileName())
            .arg(m_mesh.triangles.size())
    );
    m_sliceBtn->setEnabled(true);

    updateStatus(
        QString("Loaded. Z range: %1 – %2 mm  |  %3 triangles")
            .arg(m_mesh.bounds.zMin(), 0, 'f', 2)
            .arg(m_mesh.bounds.zMax(), 0, 'f', 2)
            .arg(m_mesh.triangles.size())
    );
}

// ─────────────────────────────────────────────────────────────────────────────
// onBrowseOutputDir — slot for the "Browse…" button
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onBrowseOutputDir() {
    const QString dir = QFileDialog::getExistingDirectory(
        this,
        "Select Output Directory",
        m_outDirEdit->text()  // start picker in the currently typed path
    );
    if (!dir.isEmpty()) {
        m_outDirEdit->setText(dir);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// onSlice — slot for the "Slice" button
//
// This launches the slicing pipeline on a background thread via
// QtConcurrent::run(), which submits a callable to Qt's global QThreadPool.
//
// We capture everything the worker needs by VALUE (copies), because the
// lambda runs asynchronously — if we captured by reference, the referenced
// objects might be destroyed or mutated on the main thread before the worker
// reads them.
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onSlice() {
    if (m_mesh.isEmpty()) return;

    // Collect parameters from the UI.
    SliceParams sliceParams;
    sliceParams.thickness  = static_cast<float>(m_thicknessBox->value());
    sliceParams.imageWidth = m_resolutionBox->value();

    RenderParams renderParams;
    renderParams.imageWidth = sliceParams.imageWidth;

    const QString outDir = m_outDirEdit->text().trimmed();
    if (outDir.isEmpty()) {
        QMessageBox::warning(this, "No Output Directory",
                             "Please specify an output directory.");
        return;
    }

    // Estimate layer count for the progress bar range.
    const float zRange = m_mesh.bounds.height();
    m_totalLayers = static_cast<int>(zRange / sliceParams.thickness);

    // Configure progress bar: phase 1 = slicing, phase 2 = saving.
    // We use 2× the layer count as the total so both phases share the bar.
    m_progressBar->setRange(0, m_totalLayers * 2);
    m_progressBar->setValue(0);
    m_progressBar->show();

    setUIEnabled(false);
    updateStatus("Slicing…");

    // ── Copy data the worker needs ────────────────────────────────────────────
    // m_mesh could be large (hundreds of MB for complex models).
    // For correctness we copy it so the main thread can't modify it during
    // slicing.  In a production app you'd use a shared_ptr<const Mesh> to
    // avoid the copy cost.
    Mesh meshCopy = m_mesh;

    // ── Launch the worker lambda on a thread pool thread ──────────────────────
    // QtConcurrent::run() returns a QFuture<bool>.  The lambda captures
    // everything by value so it owns its own data and needs no synchronisation.
    //
    // IMPORTANT: All GUI updates inside the lambda MUST go through
    // QMetaObject::invokeMethod with Qt::QueuedConnection.  This posts
    // a "call this function on the main thread" event to the Qt event queue —
    // the actual slot call happens on the main thread, safely.
    auto future = QtConcurrent::run(
        [this, meshCopy = std::move(meshCopy), sliceParams, renderParams, outDir]()
        -> bool
        {
            // ── Phase 1: Slice ────────────────────────────────────────────────
            Slicer slicer;
            auto layers = slicer.slice(
                meshCopy,
                sliceParams,
                [this](int current, int total) {
                    // Cross-thread progress update for the slicing phase.
                    QMetaObject::invokeMethod(this, [this, current, total] {
                        m_totalLayers = total;
                        m_progressBar->setRange(0, total * 2);
                        m_progressBar->setValue(current);
                        updateStatus(QString("Slicing… layer %1 / %2")
                                     .arg(current).arg(total));
                    }, Qt::QueuedConnection);
                }
            );

            // ── Phase 2: Render and save ──────────────────────────────────────
            SliceRenderer renderer;
            const bool ok = renderer.saveAllLayers(
                layers,
                meshCopy.bounds,
                renderParams,
                outDir,
                [this](int saved, int total) {
                    // Cross-thread progress update for the save phase.
                    // We offset by m_totalLayers so the bar continues from
                    // where Phase 1 left off.
                    QMetaObject::invokeMethod(this, [this, saved, total] {
                        m_progressBar->setRange(0, m_totalLayers * 2);
                        m_progressBar->setValue(m_totalLayers + saved);
                        updateStatus(QString("Saving… %1 / %2 images")
                                     .arg(saved).arg(total));
                    }, Qt::QueuedConnection);
                }
            );

            return ok;
        }
    );

    // Hand the future to the watcher.  When the future completes,
    // QFutureWatcher emits finished() → our onSliceFinished() slot runs
    // on the main thread.
    m_watcher.setFuture(future);
}

// ─────────────────────────────────────────────────────────────────────────────
// onSliceFinished — slot called when the background job completes
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onSliceFinished() {
    setUIEnabled(true);
    m_progressBar->hide();

    // QFutureWatcher::result() retrieves the return value of the lambda.
    // This is safe to call here because we're in the finished() signal context,
    // meaning the future is guaranteed to be complete.
    const bool ok = m_watcher.result();

    if (ok) {
        updateStatus(
            QString("Done! %1 slices saved to: %2")
                .arg(m_totalLayers)
                .arg(m_outDirEdit->text())
        );
        QMessageBox::information(this, "Slicing Complete",
            QString("%1 PNG files written to:\n%2")
                .arg(m_totalLayers)
                .arg(m_outDirEdit->text()));
    } else {
        updateStatus("Error: could not save slice images.");
        QMessageBox::critical(this, "Slice Error",
            "Failed to save one or more slice images.\n"
            "Check the output directory and available disk space.");
    }
}

} // namespace cppSlicer
