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
#include <QPixmap>          // QPixmap — display rendered layer previews
#include <QPushButton>      // clickable button
#include <QSlider>          // horizontal slider for layer preview
#include <QSpinBox>         // integer spinbox (for image resolution)
#include <QStatusBar>       // status bar at the bottom of QMainWindow
#include <QFrame>           // QFrame — simple styled sidebar container
#include <QGridLayout>      // QGridLayout — compact form-like settings layout
#include <QSignalBlocker>   // QSignalBlocker — suppress slider signals during reset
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
    setMinimumSize(980, 640);

    buildUI();

    // ── Wire up the future watcher ────────────────────────────────────────────
    // QFutureWatcher::finished is emitted on the main thread when the monitored
    // QFuture completes.  We connect it to our onSliceFinished slot so we can
    // re-enable the UI and show the result without any manual polling.
    //
    // connect(sender, signal, receiver, slot) is Qt's signal-slot connection.
    // The & syntax (pointer-to-member-function) is the type-safe Qt5/6 form.
    connect(&m_watcher, &QFutureWatcher<SliceJobResult>::finished,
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

    // The outermost layout is now a two-column workbench:
    //   left  — the main 3D viewport, given all stretchable space
    //   right — a fixed-width control sidebar
    //
    // This matches the mental model of slicer/CAD tools: inspect the model in
    // the main canvas, adjust settings in a side panel.
    QHBoxLayout* rootLayout = new QHBoxLayout(central);
    rootLayout->setSpacing(0);
    rootLayout->setContentsMargins(0, 0, 0, 0);

    // ── Main viewer column ────────────────────────────────────────────────────
    {
        QWidget* viewerPane = new QWidget(central);
        viewerPane->setObjectName("viewerPane");
        QVBoxLayout* viewerLayout = new QVBoxLayout(viewerPane);
        viewerLayout->setContentsMargins(18, 16, 18, 18);
        viewerLayout->setSpacing(12);

        QWidget* viewerHeader = new QWidget(viewerPane);
        viewerHeader->setObjectName("viewerHeader");
        QHBoxLayout* headerLayout = new QHBoxLayout(viewerHeader);
        headerLayout->setContentsMargins(0, 0, 0, 0);
        headerLayout->setSpacing(8);

        QLabel* viewerTitle = new QLabel("Model View", viewerHeader);
        viewerTitle->setObjectName("viewerTitle");

        QLabel* viewerHint = new QLabel("Left drag orbit  ·  Right drag pan  ·  Wheel zoom", viewerHeader);
        viewerHint->setObjectName("viewerHint");

        headerLayout->addWidget(viewerTitle);
        headerLayout->addStretch();
        headerLayout->addWidget(viewerHint);
        viewerLayout->addWidget(viewerHeader);

        // MeshViewer owns the camera and handles mouse gestures.  Giving it the
        // stretchable side of the layout makes it the primary application area.
        m_meshViewer = new MeshViewer(viewerPane);
        m_meshViewer->setObjectName("meshViewport");
        viewerLayout->addWidget(m_meshViewer, 1);

        rootLayout->addWidget(viewerPane, 1);
    }

    // ── Sidebar column ────────────────────────────────────────────────────────
    QFrame* sidebar = new QFrame(central);
    sidebar->setObjectName("sidebar");
    sidebar->setFrameShape(QFrame::NoFrame);
    sidebar->setFixedWidth(360);

    QVBoxLayout* sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setSpacing(14);
    sidebarLayout->setContentsMargins(18, 18, 18, 18);

    {
        QLabel* title = new QLabel("cppSlicer", sidebar);
        title->setObjectName("sidebarTitle");

        QLabel* subtitle = new QLabel("Inspect meshes and export SLA-style layers", sidebar);
        subtitle->setObjectName("sidebarSubtitle");

        sidebarLayout->addWidget(title);
        sidebarLayout->addWidget(subtitle);
    }

    // ── File picker ───────────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("3D File", sidebar);
        QVBoxLayout* vbox = new QVBoxLayout(group);
        vbox->setSpacing(10);

        m_fileLabel = new QLabel("(no file loaded)", group);
        m_fileLabel->setObjectName("fileLabel");
        m_fileLabel->setWordWrap(true);
        m_fileLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        QPushButton* openBtn = new QPushButton("Open Mesh…", group);
        openBtn->setObjectName("secondaryButton");
        connect(openBtn, &QPushButton::clicked, this, &MainWindow::onOpenFile);

        m_sampleBtn = new QPushButton("Load Sample Rook", group);
        m_sampleBtn->setObjectName("secondaryButton");
        connect(m_sampleBtn, &QPushButton::clicked, this, &MainWindow::onLoadSampleModel);

        vbox->addWidget(m_fileLabel);
        vbox->addWidget(openBtn);
        vbox->addWidget(m_sampleBtn);
        sidebarLayout->addWidget(group);
    }

    // ── Slice settings ────────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("Slice Settings", sidebar);
        QGridLayout* grid = new QGridLayout(group);
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(10);

        // Thickness spinbox
        {
            QLabel* label = new QLabel("Layer height", group);
            m_thicknessBox = new QDoubleSpinBox(group);
            m_thicknessBox->setRange(0.01, 10.0);   // min / max in mm
            m_thicknessBox->setValue(0.1);           // default: 0.1 mm
            m_thicknessBox->setSingleStep(0.05);
            m_thicknessBox->setSuffix(" mm");
            // setDecimals controls how many decimal places are displayed.
            m_thicknessBox->setDecimals(3);
            grid->addWidget(label, 0, 0);
            grid->addWidget(m_thicknessBox, 0, 1);
        }

        // Resolution spinbox
        {
            QLabel* label = new QLabel("Image width", group);
            m_resolutionBox = new QSpinBox(group);
            m_resolutionBox->setRange(64, 8192);
            m_resolutionBox->setValue(1024);
            m_resolutionBox->setSingleStep(128);
            m_resolutionBox->setSuffix(" px");
            grid->addWidget(label, 1, 0);
            grid->addWidget(m_resolutionBox, 1, 1);
        }

        sidebarLayout->addWidget(group);
    }

    // ── Layer preview ────────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("Layer Preview", sidebar);
        QVBoxLayout* vbox = new QVBoxLayout(group);
        vbox->setSpacing(10);

        m_layerPreviewLabel = new QLabel("Slice a mesh to preview layers", group);
        m_layerPreviewLabel->setObjectName("layerPreview");
        m_layerPreviewLabel->setAlignment(Qt::AlignCenter);
        m_layerPreviewLabel->setMinimumHeight(180);
        m_layerPreviewLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        m_layerInfoLabel = new QLabel("No layers generated", group);
        m_layerInfoLabel->setObjectName("layerInfo");

        m_layerSlider = new QSlider(Qt::Horizontal, group);
        m_layerSlider->setRange(0, 0);
        m_layerSlider->setEnabled(false);
        connect(m_layerSlider, &QSlider::valueChanged,
                this, &MainWindow::onLayerSliderChanged);

        vbox->addWidget(m_layerPreviewLabel);
        vbox->addWidget(m_layerInfoLabel);
        vbox->addWidget(m_layerSlider);
        sidebarLayout->addWidget(group);
    }

    // ── Output directory ──────────────────────────────────────────────────────
    {
        QGroupBox* group = new QGroupBox("Output Directory", sidebar);
        QVBoxLayout* vbox = new QVBoxLayout(group);
        vbox->setSpacing(10);

        m_outDirEdit = new QLineEdit(group);
        // Suggest the user's Desktop as a default output location.
        m_outDirEdit->setText(
            QDir::homePath() + "/Desktop/slices");
        m_outDirEdit->setPlaceholderText("Path to output folder…");

        m_browseBtn = new QPushButton("Choose Folder…", group);
        m_browseBtn->setObjectName("secondaryButton");
        connect(m_browseBtn, &QPushButton::clicked,
                this, &MainWindow::onBrowseOutputDir);

        vbox->addWidget(m_outDirEdit);
        vbox->addWidget(m_browseBtn);
        sidebarLayout->addWidget(group);
    }

    // Push the primary action and status toward the bottom of the sidebar.
    sidebarLayout->addStretch();

    // ── Slice button ──────────────────────────────────────────────────────────
    {
        m_sliceBtn = new QPushButton("Export Slices", sidebar);
        m_sliceBtn->setObjectName("primaryButton");
        m_sliceBtn->setEnabled(false);   // disabled until a mesh is loaded
        // Make the Slice button slightly taller to be the primary action.
        m_sliceBtn->setMinimumHeight(42);

        // Connect clicked signal to our slot.
        connect(m_sliceBtn, &QPushButton::clicked, this, &MainWindow::onSlice);
        sidebarLayout->addWidget(m_sliceBtn);
    }

    // ── Progress bar ──────────────────────────────────────────────────────────
    {
        m_progressBar = new QProgressBar(sidebar);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(0);
        m_progressBar->hide();  // hidden until slicing starts
        sidebarLayout->addWidget(m_progressBar);
    }

    // ── Status label ──────────────────────────────────────────────────────────
    {
        m_statusLabel = new QLabel("Ready.", sidebar);
        m_statusLabel->setObjectName("statusLabel");
        m_statusLabel->setWordWrap(true);
        m_statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        sidebarLayout->addWidget(m_statusLabel);
    }

    rootLayout->addWidget(sidebar);

    // A small local stylesheet keeps the new layout visually coherent without
    // introducing a separate theme system.  Object names target only this
    // window's structural widgets.
    central->setStyleSheet(
        "#viewerPane {"
        "  background: #17191d;"
        "}"
        "#viewerHeader {"
        "  min-height: 34px;"
        "}"
        "#viewerTitle {"
        "  color: #f8fafc;"
        "  font-size: 15px;"
        "  font-weight: 700;"
        "}"
        "#viewerHint {"
        "  color: #9ca3af;"
        "  font-size: 12px;"
        "}"
        "#meshViewport {"
        "  border: 1px solid #2f333a;"
        "  border-radius: 8px;"
        "}"
        "#sidebar {"
        "  background: #f7f8fb;"
        "  border-left: 1px solid #d9dee8;"
        "}"
        "#sidebarTitle {"
        "  color: #101828;"
        "  font-size: 25px;"
        "  font-weight: 700;"
        "}"
        "#sidebarSubtitle {"
        "  color: #667085;"
        "  font-size: 12px;"
        "  margin-bottom: 10px;"
        "}"
        "QGroupBox {"
        "  background: #ffffff;"
        "  border: 1px solid #d9dee8;"
        "  border-radius: 8px;"
        "  margin-top: 12px;"
        "  padding: 14px 10px 10px 10px;"
        "  font-weight: 600;"
        "  color: #1f2937;"
        "}"
        "QGroupBox::title {"
        "  subcontrol-origin: margin;"
        "  left: 8px;"
        "  padding: 0 4px;"
        "}"
        "QLabel {"
        "  color: #344054;"
        "  font-size: 12px;"
        "}"
        "#fileLabel, #statusLabel {"
        "  color: #667085;"
        "  line-height: 140%;"
        "}"
        "#layerPreview {"
        "  background: #0f1115;"
        "  border: 1px solid #d9dee8;"
        "  border-radius: 7px;"
        "  color: #98a2b3;"
        "}"
        "#layerInfo {"
        "  color: #667085;"
        "}"
        "QLineEdit, QDoubleSpinBox, QSpinBox {"
        "  min-height: 30px;"
        "  background: #ffffff;"
        "  border: 1px solid #cfd6e1;"
        "  border-radius: 6px;"
        "  padding: 3px 8px;"
        "  color: #101828;"
        "  selection-background-color: #bfdbfe;"
        "}"
        "QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus {"
        "  border: 1px solid #3b82f6;"
        "}"
        "QDoubleSpinBox::up-button, QDoubleSpinBox::down-button,"
        "QSpinBox::up-button, QSpinBox::down-button {"
        "  width: 18px;"
        "  border: none;"
        "}"
        "QPushButton {"
        "  min-height: 32px;"
        "  border-radius: 6px;"
        "  border: 1px solid #cfd6e1;"
        "  background: #ffffff;"
        "  color: #1f2937;"
        "  font-weight: 600;"
        "}"
        "QPushButton:hover {"
        "  background: #f1f5f9;"
        "  border-color: #b8c2d2;"
        "}"
        "QPushButton:pressed {"
        "  background: #e5eaf2;"
        "}"
        "QPushButton:disabled {"
        "  color: #98a2b3;"
        "  background: #eef1f5;"
        "  border-color: #d9dee8;"
        "}"
        "#primaryButton {"
        "  background: #2563eb;"
        "  color: white;"
        "  border: 1px solid #1d4ed8;"
        "  border-radius: 7px;"
        "  font-weight: 700;"
        "  font-size: 13px;"
        "}"
        "#primaryButton:hover {"
        "  background: #1d4ed8;"
        "}"
        "#primaryButton:pressed {"
        "  background: #1e40af;"
        "}"
        "#primaryButton:disabled {"
        "  background: #b8c0cc;"
        "  border-color: #b8c0cc;"
        "  color: #f8fafc;"
        "}"
        "QProgressBar {"
        "  min-height: 9px;"
        "  border: none;"
        "  border-radius: 4px;"
        "  background: #e5eaf2;"
        "  text-align: center;"
        "  color: transparent;"
        "}"
        "QProgressBar::chunk {"
        "  border-radius: 4px;"
        "  background: #2563eb;"
        "}"
        "QSlider::groove:horizontal {"
        "  height: 6px;"
        "  border-radius: 3px;"
        "  background: #e5eaf2;"
        "}"
        "QSlider::handle:horizontal {"
        "  width: 16px;"
        "  height: 16px;"
        "  margin: -5px 0;"
        "  border-radius: 8px;"
        "  background: #2563eb;"
        "}"
        "QSlider::handle:horizontal:disabled {"
        "  background: #b8c0cc;"
        "}"
    );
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
    m_sampleBtn->setEnabled(enabled);
    m_layerSlider->setEnabled(enabled && !m_layers.empty());
    menuBar()->setEnabled(enabled);
}

// ─────────────────────────────────────────────────────────────────────────────
// updateStatus — convenience wrapper for m_statusLabel
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::updateStatus(const QString& msg) {
    m_statusLabel->setText(msg);
}

// ─────────────────────────────────────────────────────────────────────────────
// loadMeshFromPath — shared mesh loading path
// ─────────────────────────────────────────────────────────────────────────────
bool MainWindow::loadMeshFromPath(const QString& path) {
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
        QMessageBox::critical(this, "Load Error",
                              QString::fromStdString(errMsg));
        return false;
    }

    // Loading a new mesh invalidates the previous layer stack.
    resetLayerPreview();

    const QFileInfo fi(path);
    m_meshViewer->setMesh(m_mesh);
    m_fileLabel->setText(
        QString("%1  (%2 triangles)")
            .arg(fi.fileName())
            .arg(m_mesh.triangles.size())
    );
    m_sliceBtn->setEnabled(true);

    updateStatus(
        QString("Loaded. Z range: %1 - %2 mm  |  %3 triangles")
            .arg(m_mesh.bounds.zMin(), 0, 'f', 2)
            .arg(m_mesh.bounds.zMax(), 0, 'f', 2)
            .arg(m_mesh.triangles.size())
    );

    return true;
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

    loadMeshFromPath(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// onLoadSampleModel — load the bundled rook model
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onLoadSampleModel() {
#ifdef CPPSLICER_SAMPLE_MODEL_PATH
    loadMeshFromPath(QString::fromUtf8(CPPSLICER_SAMPLE_MODEL_PATH));
#else
    QMessageBox::warning(this, "Sample Missing",
                         "This build does not define a bundled sample model path.");
#endif
}

// ─────────────────────────────────────────────────────────────────────────────
// resetLayerPreview
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::resetLayerPreview() {
    m_layers.clear();
    const QSignalBlocker blocker(m_layerSlider);
    m_layerSlider->setRange(0, 0);
    m_layerSlider->setValue(0);
    m_layerSlider->setEnabled(false);
    m_layerInfoLabel->setText("No layers generated");
    m_layerPreviewLabel->setPixmap(QPixmap());
    m_layerPreviewLabel->setText("Slice a mesh to preview layers");
}

// ─────────────────────────────────────────────────────────────────────────────
// updateLayerPreview
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::updateLayerPreview(int layerIndex) {
    if (layerIndex < 0 || layerIndex >= static_cast<int>(m_layers.size())) {
        resetLayerPreview();
        return;
    }

    RenderParams previewParams = m_lastRenderParams;
    previewParams.imageWidth = 512;
    previewParams.imageHeight = 0;
    previewParams.marginFrac = 0.04f;

    const SliceRenderer renderer;
    const QImage image = renderer.renderLayer(
        m_layers[static_cast<size_t>(layerIndex)],
        m_mesh.bounds,
        previewParams
    );

    const QPixmap pixmap = QPixmap::fromImage(image).scaled(
        m_layerPreviewLabel->size(),
        Qt::KeepAspectRatio,
        Qt::SmoothTransformation
    );

    m_layerPreviewLabel->setText(QString());
    m_layerPreviewLabel->setPixmap(pixmap);
    m_layerInfoLabel->setText(
        QString("Layer %1 / %2  |  Z %3 mm")
            .arg(layerIndex + 1)
            .arg(m_layers.size())
            .arg(m_layers[static_cast<size_t>(layerIndex)].z, 0, 'f', 3)
    );
}

// ─────────────────────────────────────────────────────────────────────────────
// onLayerSliderChanged
// ─────────────────────────────────────────────────────────────────────────────
void MainWindow::onLayerSliderChanged(int value) {
    updateLayerPreview(value);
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
    m_lastRenderParams = renderParams;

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
    resetLayerPreview();

    setUIEnabled(false);
    updateStatus("Slicing…");

    // ── Copy data the worker needs ────────────────────────────────────────────
    // m_mesh could be large (hundreds of MB for complex models).
    // For correctness we copy it so the main thread can't modify it during
    // slicing.  In a production app you'd use a shared_ptr<const Mesh> to
    // avoid the copy cost.
    Mesh meshCopy = m_mesh;

    // ── Launch the worker lambda on a thread pool thread ──────────────────────
    // QtConcurrent::run() returns a QFuture<SliceJobResult>.  The lambda captures
    // everything by value so it owns its own data and needs no synchronisation.
    //
    // IMPORTANT: All GUI updates inside the lambda MUST go through
    // QMetaObject::invokeMethod with Qt::QueuedConnection.  This posts
    // a "call this function on the main thread" event to the Qt event queue —
    // the actual slot call happens on the main thread, safely.
    auto future = QtConcurrent::run(
        [this, meshCopy = std::move(meshCopy), sliceParams, renderParams, outDir]()
        -> SliceJobResult
        {
            SliceJobResult result;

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
            result.ok = renderer.saveAllLayers(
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

            result.layers = std::move(layers);
            return result;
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
    const SliceJobResult result = m_watcher.result();
    m_layers = result.layers;
    m_totalLayers = static_cast<int>(m_layers.size());

    if (result.ok) {
        if (!m_layers.empty()) {
            m_layerSlider->setRange(0, static_cast<int>(m_layers.size()) - 1);
            m_layerSlider->setValue(0);
            m_layerSlider->setEnabled(true);
            updateLayerPreview(0);
        }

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
