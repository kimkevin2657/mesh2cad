#include "MainWindow.h"
#include "Preprocess.h"
#include "UtilsVTK.h"

#include <QAction>
#include <QFileDialog>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCleanPolyData.h>
#include <vtkDataSetReader.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkNamedColors.h>
#include <vtkNew.h>
#include <vtkOBJReader.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataNormals.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
#include <vtkSTLReader.h>
#include <vtkTriangleFilter.h>
#include <vtkXMLPolyDataReader.h>
#include <vtkXMLUnstructuredGridReader.h>
#include <vtkUnstructuredGrid.h>
#include <vtkCellArray.h>

#include <nlohmann/json.hpp>
#include <fstream>
#include <stack>

using json = nlohmann::json;

class MainWindow::Impl
{
public:
    vtkNew<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkNew<vtkRenderer> renderer;

    vtkSmartPointer<vtkActor> actorRaw;       // “Mesh (Raw)”
    vtkSmartPointer<vtkActor> actorProcessed; // “Mesh (Preprocessed)”
    vtkSmartPointer<vtkActor> actorPreview;   // temporary preview

    vtkSmartPointer<vtkPolyData> rawPoly;
    vtkSmartPointer<vtkPolyData> processedPoly; // result after passes
    vtkSmartPointer<vtkPolyData> previewPoly;   // temporary

    std::stack<vtkSmartPointer<vtkPolyData>> undoStack; // 5.6

    Impl()
    {
        renderer->SetBackground(0.1, 0.1, 0.12);
        renderer->SetUseDepthPeeling(1);
        renderer->SetMaximumNumberOfPeels(50);
        renderer->SetOcclusionRatio(0.1);
    }
};

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), impl_(std::make_unique<Impl>())
{
    buildUi();
    makeMenus();

    impl_->renderWindow->AddRenderer(impl_->renderer);
    vtkWidget_->setRenderWindow(impl_->renderWindow);

    showStatus("Ready. File → Open to load .stl / .obj / .vtu / .vtp / .vtk");
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);

    vtkWidget_ = new QVTKOpenGLNativeWidget(central);
    layout->addWidget(vtkWidget_);

    setCentralWidget(central);

    statusLabel_ = new QLabel(this);
    statusBar()->addPermanentWidget(statusLabel_);
}

void MainWindow::makeMenus()
{
    auto *fileMenu = menuBar()->addMenu("&File");

    auto *openAct = new QAction("&Open…", this);
    openAct->setShortcut(QKeySequence::Open);
    connect(openAct, &QAction::triggered, this, &MainWindow::openFile);

    auto *exportAct = new QAction("&Export Points && Triangles (JSON)…", this);
    connect(exportAct, &QAction::triggered, this, &MainWindow::exportPointsTrianglesJSON);

    auto *quitAct = new QAction("&Quit", this);
    quitAct->setShortcut(QKeySequence::Quit);
    connect(quitAct, &QAction::triggered, this, &QWidget::close);

    fileMenu->addAction(openAct);
    fileMenu->addAction(exportAct);
    fileMenu->addSeparator();
    fileMenu->addAction(quitAct);

    auto *ppMenu = menuBar()->addMenu("&Preprocess");

    auto *outlierAct = new QAction("5.1 &Statistical Outliers…", this);
    connect(outlierAct, &QAction::triggered, this, &MainWindow::passStatOutliers);

    auto *weldAct = new QAction("5.2 &Weld Duplicates…", this);
    connect(weldAct, &QAction::triggered, this, &MainWindow::passWeldDuplicates);

    auto *smoothAct = new QAction("5.3 &Smooth (Taubin)…", this);
    connect(smoothAct, &QAction::triggered, this, &MainWindow::passSmoothTaubin);

    auto *remeshAct = new QAction("5.4 &Remesh (Isotropic-ish)…", this);
    connect(remeshAct, &QAction::triggered, this, &MainWindow::passRemeshIsotropic);

    auto *holesAct = new QAction("5.5 &Fill Holes…", this);
    connect(holesAct, &QAction::triggered, this, &MainWindow::passFillHoles);

    auto *undoAct = new QAction("&Undo Preprocess", this);
    undoAct->setShortcut(QKeySequence::Undo);
    connect(undoAct, &QAction::triggered, this, &MainWindow::undoLast);

    ppMenu->addAction(outlierAct);
    ppMenu->addAction(weldAct);
    ppMenu->addAction(smoothAct);
    ppMenu->addAction(remeshAct);
    ppMenu->addAction(holesAct);
    ppMenu->addSeparator();
    ppMenu->addAction(undoAct);
}

void MainWindow::showStatus(const QString &msg, int ms)
{
    statusBar()->showMessage(msg, ms);
    statusLabel_->setText(msg);
}

QString MainWindow::guessFormatFromExtension(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "stl")
        return "STL";
    if (ext == "obj")
        return "OBJ";
    if (ext == "vtp")
        return "VTP";
    if (ext == "vtu")
        return "VTU";
    if (ext == "vtk")
        return "VTK";
    return "UNKNOWN";
}

// ---------- Feature 1: load/visualize/export ----------

void MainWindow::openFile()
{
    const QString filters =
        "Mesh Files (*.stl *.obj *.vtp *.vtu *.vtk);;"
        "STL (*.stl);;OBJ (*.obj);;VTK PolyData (*.vtp);;"
        "VTK Unstructured Grid (*.vtu);;Legacy VTK (*.vtk);;All Files (*)";

    QString path = QFileDialog::getOpenFileName(this, "Open Mesh", QString(), filters);
    if (path.isEmpty())
        return;

    if (loadMeshFile(path))
    {
        QFileInfo fi(path);
        QString fmt = guessFormatFromExtension(path);
        showStatus(QString("Loaded: %1 (%2)").arg(fi.fileName(), fmt));
    }
    else
    {
        showStatus("Failed to load file.", 4000);
    }
}

bool MainWindow::loadMeshFile(const QString &path)
{
    const QString fmt = guessFormatFromExtension(path);
    vtkSmartPointer<vtkPolyData> poly;

    if (fmt == "STL")
    {
        vtkNew<vtkSTLReader> r;
        r->SetFileName(path.toUtf8().constData());
        r->Update();
        if (!r->GetOutput() || r->GetOutput()->GetNumberOfPoints() == 0)
        {
            QMessageBox::warning(this, "Load Error", "Failed to read STL or file is empty.");
            return false;
        }
        poly = r->GetOutput();
    }
    else if (fmt == "OBJ")
    {
        vtkNew<vtkOBJReader> r;
        r->SetFileName(path.toUtf8().constData());
        r->Update();
        if (!r->GetOutput() || r->GetOutput()->GetNumberOfPoints() == 0)
        {
            QMessageBox::warning(this, "Load Error", "Failed to read OBJ or file is empty.");
            return false;
        }
        poly = r->GetOutput();
    }
    else if (fmt == "VTP")
    {
        vtkNew<vtkXMLPolyDataReader> r;
        r->SetFileName(path.toUtf8().constData());
        r->Update();
        if (!r->GetOutput() || r->GetOutput()->GetNumberOfPoints() == 0)
        {
            QMessageBox::warning(this, "Load Error", "Failed to read VTP or file is empty.");
            return false;
        }
        poly = r->GetOutput();
    }
    else if (fmt == "VTU")
    {
        vtkNew<vtkXMLUnstructuredGridReader> r;
        r->SetFileName(path.toUtf8().constData());
        r->Update();
        if (!r->GetOutput() || r->GetOutput()->GetNumberOfCells() == 0)
        {
            QMessageBox::warning(this, "Load Error", "Failed to read VTU or dataset has no cells.");
            return false;
        }
        vtkNew<vtkDataSetSurfaceFilter> surf;
        surf->SetInputData(r->GetOutput());
        surf->Update();
        poly = surf->GetOutput();
    }
    else if (fmt == "VTK")
    {
        vtkNew<vtkDataSetReader> r;
        r->SetFileName(path.toUtf8().constData());
        r->Update();
        if (auto *pd = vtkPolyData::SafeDownCast(r->GetOutput()))
        {
            if (pd->GetNumberOfPoints() == 0)
            {
                QMessageBox::warning(this, "Load Error", "VTK PolyData has no points.");
                return false;
            }
            poly = pd;
        }
        else if (auto *ug = vtkUnstructuredGrid::SafeDownCast(r->GetOutput()))
        {
            if (ug->GetNumberOfCells() == 0)
            {
                QMessageBox::warning(this, "Load Error", "Legacy VTK has 0 cells.");
                return false;
            }
            vtkNew<vtkDataSetSurfaceFilter> surf;
            surf->SetInputData(ug);
            surf->Update();
            poly = surf->GetOutput();
        }
        else
        {
            QMessageBox::warning(this, "Load Error", "Unsupported legacy VTK dataset type.");
            return false;
        }
    }
    else
    {
        QMessageBox::warning(this, "Unsupported Format", "Supported: STL / OBJ / VTP / VTU / VTK");
        return false;
    }

    // Normalize for visualization: triangle + normals
    vtkNew<vtkTriangleFilter> tri;
    tri->SetInputData(poly);
    vtkNew<vtkCleanPolyData> clean;
    clean->SetInputConnection(tri->GetOutputPort());
    clean->PointMergingOn();
    vtkNew<vtkPolyDataNormals> norms;
    norms->SetInputConnection(clean->GetOutputPort());
    norms->SetFeatureAngle(60.0);
    norms->SplittingOn();
    norms->ConsistencyOn();
    norms->AutoOrientNormalsOn();
    norms->Update();

    impl_->rawPoly = utils::DeepCopyPolyData(norms->GetOutput());
    impl_->processedPoly = utils::DeepCopyPolyData(impl_->rawPoly);
    while (!impl_->undoStack.empty())
        impl_->undoStack.pop();

    showPolyData(impl_->rawPoly, /*preprocessedLayer*/ false);
    showPolyData(impl_->processedPoly, /*preprocessedLayer*/ true);

    // Update Feature-1 arrays
    MeshArrays arrays;
    if (extractArrays(arrays))
    {
        arrays.file_format = guessFormatFromExtension(path).toStdString();
        arrays.file_path = path.toStdString();
        lastMesh_ = std::move(arrays);
        showStatus(QString("Loaded. Points: %1, Triangles: %2")
                       .arg((long long)lastMesh_.points.size())
                       .arg((long long)lastMesh_.triangles.size()),
                   5000);
    }
    return true;
}

void MainWindow::showPolyData(vtkPolyData *pd, bool preprocessedLayer)
{
    if (!pd)
        return;

    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(pd);
    mapper->ScalarVisibilityOff();

    vtkNew<vtkNamedColors> colors;

    vtkSmartPointer<vtkActor> actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    if (preprocessedLayer)
    {
        actor->GetProperty()->SetColor(colors->GetColor3d("LightSteelBlue").GetData());
        actor->GetProperty()->EdgeVisibilityOn();
        actor->GetProperty()->SetEdgeColor(colors->GetColor3d("SlateGray").GetData());
        impl_->actorProcessed = actor;
    }
    else
    {
        actor->GetProperty()->SetColor(colors->GetColor3d("Silver").GetData());
        actor->GetProperty()->SetOpacity(0.25); // faint raw layer under processed
        impl_->actorRaw = actor;
    }

    // Remove old layer actor if exists
    if (preprocessedLayer && impl_->actorProcessed)
        impl_->renderer->RemoveActor(impl_->actorProcessed);
    if (!preprocessedLayer && impl_->actorRaw)
        impl_->renderer->RemoveActor(impl_->actorRaw);

    impl_->renderer->AddActor(actor);
    impl_->renderer->ResetCamera();
    impl_->renderWindow->Render();
}

bool MainWindow::extractArrays(MeshArrays &out) const
{
    vtkPolyData *pd = impl_->processedPoly ? impl_->processedPoly.GetPointer()
                                           : (impl_->rawPoly ? impl_->rawPoly.GetPointer() : nullptr);
    if (!pd)
        return false;

    auto *pts = pd->GetPoints();
    auto *polys = pd->GetPolys();
    if (!pts || !polys || pts->GetNumberOfPoints() == 0)
        return false;

    out.points.clear();
    out.triangles.clear();
    out.points.reserve(static_cast<size_t>(pts->GetNumberOfPoints()));
    double p[3];
    for (vtkIdType i = 0; i < pts->GetNumberOfPoints(); ++i)
    {
        pts->GetPoint(i, p);
        out.points.push_back({p[0], p[1], p[2]});
    }
    vtkIdType n;
    const vtkIdType *tri;
    polys->InitTraversal();
    while (polys->GetNextCell(n, tri))
    {
        if (n == 3)
            out.triangles.push_back({(int)tri[0], (int)tri[1], (int)tri[2]});
    }
    return !(out.points.empty() || out.triangles.empty());
}

void MainWindow::exportPointsTrianglesJSON()
{
    if (lastMesh_.points.empty() || lastMesh_.triangles.empty())
    {
        QMessageBox::warning(this, "Export", "No mesh arrays available. Load a mesh first.");
        return;
    }
    const QString defaultName = QFileInfo(QString::fromStdString(lastMesh_.file_path)).completeBaseName() + "_mesh.json";
    const QString outPath = QFileDialog::getSaveFileName(this, "Save Points & Triangles (JSON)", defaultName, "JSON (*.json);;All Files (*)");
    if (outPath.isEmpty())
        return;

    json j;
    j["file_path"] = lastMesh_.file_path;
    j["file_format"] = lastMesh_.file_format;
    j["points"] = json::array();
    for (const auto &p : lastMesh_.points)
        j["points"].push_back({p[0], p[1], p[2]});
    j["triangles"] = json::array();
    for (const auto &t : lastMesh_.triangles)
        j["triangles"].push_back({t[0], t[1], t[2]});

    try
    {
        std::ofstream ofs(outPath.toStdString());
        ofs << j.dump(2) << std::endl;
        ofs.close();
        showStatus(QString("Saved JSON: %1").arg(outPath), 4000);
    }
    catch (const std::exception &e)
    {
        QMessageBox::warning(this, "Export Error", QString("Failed to write JSON:\n%1").arg(e.what()));
    }
}

// ---------- Feature 2: Preprocess passes with preview/apply and undo ----------

bool MainWindow::previewAndMaybeApply(const QString &title, vtkSmartPointer<vtkPolyData> preview)
{
    if (!preview)
    {
        QMessageBox::warning(this, title, "Preview failed.");
        return false;
    }

    // Show preview as temporary actor (cyan wireframe overlay)
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(preview);
    mapper->ScalarVisibilityOff();
    vtkNew<vtkNamedColors> colors;
    vtkSmartPointer<vtkActor> prev = vtkSmartPointer<vtkActor>::New();
    prev->SetMapper(mapper);
    prev->GetProperty()->SetColor(colors->GetColor3d("Cyan").GetData());
    prev->GetProperty()->SetRepresentationToWireframe();
    prev->GetProperty()->SetLineWidth(1.5);

    if (impl_->actorPreview)
        impl_->renderer->RemoveActor(impl_->actorPreview);
    impl_->actorPreview = prev;
    impl_->renderer->AddActor(prev);
    impl_->renderWindow->Render();

    const auto res = QMessageBox::question(this, title, "Apply changes?", QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    impl_->renderer->RemoveActor(prev);
    impl_->actorPreview = nullptr;
    impl_->renderWindow->Render();

    if (res == QMessageBox::Yes)
    {
        pushUndoSnapshot(impl_->processedPoly);
        impl_->processedPoly = preview;
        showPolyData(impl_->processedPoly, /*preprocessedLayer*/ true);
        // refresh Feature-1 arrays for export convenience
        extractArrays(lastMesh_);
        return true;
    }
    return false;
}

void MainWindow::pushUndoSnapshot(vtkPolyData *pd)
{
    if (!pd)
        return;
    impl_->undoStack.push(utils::DeepCopyPolyData(pd));
}

vtkSmartPointer<vtkPolyData> MainWindow::popUndoSnapshot()
{
    if (impl_->undoStack.empty())
        return nullptr;
    auto top = impl_->undoStack.top();
    impl_->undoStack.pop();
    return top;
}

void MainWindow::undoLast()
{
    auto prev = popUndoSnapshot();
    if (!prev)
    {
        showStatus("Nothing to undo.", 3000);
        return;
    }
    impl_->processedPoly = prev;
    showPolyData(impl_->processedPoly, /*preprocessedLayer*/ true);
    extractArrays(lastMesh_);
    showStatus("Undo applied.", 2000);
}

// --- 5.1 statistical outliers ---
void MainWindow::passStatOutliers()
{
    if (!impl_->processedPoly)
        return;
    bool ok1 = false, ok2 = false;
    int k = QInputDialog::getInt(this, "Statistical Outliers", "kNeighbors:", 20, 5, 200, 1, &ok1);
    double s = QInputDialog::getDouble(this, "Statistical Outliers", "stdDevMulThresh:", 2.0, 0.1, 10.0, 2, &ok2);
    if (!ok1 || !ok2)
        return;

    pre::StatOutlierParams p;
    p.kNeighbors = k;
    p.stdDevMulThresh = s;
    auto preview = pre::RemoveOutliers(impl_->processedPoly, p);
    previewAndMaybeApply("Statistical Outliers", preview);
}

// --- 5.2 weld duplicates ---
void MainWindow::passWeldDuplicates()
{
    if (!impl_->processedPoly)
        return;
    bool ok = false;
    double eps = QInputDialog::getDouble(this, "Weld Duplicates", "weldEps (world units):", 1e-5, 0.0, 1.0, 6, &ok);
    if (!ok)
        return;

    pre::WeldParams p;
    p.weldEps = eps;
    int collapsed = 0;
    auto preview = pre::WeldDuplicates(impl_->processedPoly, p, &collapsed);
    if (previewAndMaybeApply("Weld Duplicates", preview))
    {
        showStatus(QString("Welded ~%1 points.").arg(collapsed), 4000);
    }
}

// --- 5.3 smooth (Taubin) ---
void MainWindow::passSmoothTaubin()
{
    if (!impl_->processedPoly)
        return;
    bool ok1 = false, ok2 = false, ok3 = false;
    int it = QInputDialog::getInt(this, "Smooth (Taubin)", "iterations:", 20, 1, 200, 1, &ok1);
    double pb = QInputDialog::getDouble(this, "Smooth (Taubin)", "passBand (0.01–0.3):", 0.1, 0.01, 0.99, 2, &ok2);
    double feat = QInputDialog::getDouble(this, "Smooth (Taubin)", "featureAngleDeg:", 45.0, 0.0, 180.0, 0, &ok3);
    if (!ok1 || !ok2 || !ok3)
        return;

    pre::TaubinParams p;
    p.iterations = it;
    p.passBand = pb;
    p.featureEdgePreserve = true;
    p.featureAngleDeg = feat;
    p.boundarySmoothing = false;
    auto preview = pre::SmoothTaubin(impl_->processedPoly, p);
    previewAndMaybeApply("Smooth (Taubin)", preview);
}

// --- 5.4 remesh (isotropic-ish) ---
void MainWindow::passRemeshIsotropic()
{
    if (!impl_->processedPoly)
        return;
    bool ok1 = false, ok2 = false;
    double mean = utils::MeanEdgeLength(impl_->processedPoly);
    double tgt = QInputDialog::getDouble(this, "Remesh (Isotropic-ish)",
                                         QString("targetEdgeLen (mean≈%1):").arg(mean, 0, 'f', 4),
                                         std::max(1e-6, mean), 1e-9, 1e+6, 6, &ok1);
    int it = QInputDialog::getInt(this, "Remesh (Isotropic-ish)", "iterations:", 1, 1, 10, 1, &ok2);
    if (!ok1 || !ok2)
        return;

    pre::RemeshParams p;
    p.targetEdgeLen = tgt;
    p.iterations = it;
    p.protectSharpEdges = true;
    auto preview = pre::RemeshIsotropic(impl_->processedPoly, p);
    previewAndMaybeApply("Remesh (Isotropic-ish)", preview);
}

// --- 5.5 fill holes ---
void MainWindow::passFillHoles()
{
    if (!impl_->processedPoly)
        return;
    bool ok1 = false, ok2 = false;
    double diameter = QInputDialog::getDouble(this, "Fill Holes", "maxHoleDiameter (0=auto):", 0.0, 0.0, 1e6, 6, &ok1);
    double frac = QInputDialog::getDouble(this, "Fill Holes", "bboxFraction (used if diameter=0):", 0.05, 0.0, 1.0, 3, &ok2);
    if (!ok1 || !ok2)
        return;

    pre::HoleFillParams p;
    p.maxHoleDiameter = diameter;
    p.bboxFraction = frac;
    auto preview = pre::FillHoles(impl_->processedPoly, p);
    previewAndMaybeApply("Fill Holes", preview);
}
