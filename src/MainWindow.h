#pragma once
#include <QMainWindow>
#include <memory>
#include <string>
#include <vector>
#include <array>

class QVTKOpenGLNativeWidget;
class QLabel;
class QAction;

class vtkPolyData;
template <typename T>
class vtkSmartPointer;

// Simple POD to expose mesh arrays (Feature 1 output)
struct MeshArrays
{
    std::vector<std::array<double, 3>> points;
    std::vector<std::array<int, 3>> triangles;
    std::string file_format;
    std::string file_path;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    // Feature 1
    void openFile();
    void exportPointsTrianglesJSON();

    // Feature 2: preprocess actions
    void passStatOutliers();
    void passWeldDuplicates();
    void passSmoothTaubin();
    void passRemeshIsotropic();
    void passFillHoles();
    void undoLast();

private:
    // UI/plumbing
    void buildUi();
    void makeMenus();
    void showStatus(const QString &msg, int ms = 3000);
    bool loadMeshFile(const QString &path);
    static QString guessFormatFromExtension(const QString &path);
    bool extractArrays(MeshArrays &out) const;

    // Rendering helpers
    void showPolyData(vtkPolyData *pd, bool preprocessedLayer = false);
    bool previewAndMaybeApply(const QString &title, vtkSmartPointer<vtkPolyData> preview);

    // Undo support
    void pushUndoSnapshot(vtkPolyData *pd);
    vtkSmartPointer<vtkPolyData> popUndoSnapshot();

private:
    QVTKOpenGLNativeWidget *vtkWidget_ = nullptr;
    QLabel *statusLabel_ = nullptr;

    class Impl; // hides VTK members
    std::unique_ptr<Impl> impl_;

    MeshArrays lastMesh_; // Feature 1 cache
};
