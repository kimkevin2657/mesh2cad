#pragma once
#include <vtkSmartPointer.h>

class vtkPolyData;

namespace pre
{

    // 5.1 Statistical outlier removal
    struct StatOutlierParams
    {
        int kNeighbors = 20;          // e.g., 20
        double stdDevMulThresh = 2.0; // e.g., 2.0
    };

    // 5.2 Duplicate removal (vertex weld)
    struct WeldParams
    {
        double weldEps = 1e-5; // absolute epsilon in model units
    };

    // 5.3 Taubin smoothing (non-shrinking)
    struct TaubinParams
    {
        int iterations = 20;
        double passBand = 0.1; // controls smoothing strength; Taubin-style in VTK
        bool featureEdgePreserve = true;
        double featureAngleDeg = 45.0;
        bool boundarySmoothing = false;
    };

    // 5.4 Isotropic-ish remeshing
    struct RemeshParams
    {
        double targetEdgeLen = 0.0; // if 0, auto = mean edge length
        double minEdgeLen = 0.0;    // reserved (not strictly enforced here)
        double maxEdgeLen = 0.0;    // reserved
        int iterations = 1;         // how many refinement/decimation passes
        bool protectSharpEdges = true;
    };

    // 5.5 Hole filling
    struct HoleFillParams
    {
        double maxHoleDiameter = 0.0; // in model units; if 0 => auto (fraction of bbox)
        double bboxFraction = 0.05;   // used if maxHoleDiameter == 0
    };

    // === Pass implementations ===
    vtkSmartPointer<vtkPolyData> RemoveOutliers(vtkPolyData *in, const StatOutlierParams &p);
    vtkSmartPointer<vtkPolyData> WeldDuplicates(vtkPolyData *in, const WeldParams &p, int *collapsedCount = nullptr);
    vtkSmartPointer<vtkPolyData> SmoothTaubin(vtkPolyData *in, const TaubinParams &p);
    vtkSmartPointer<vtkPolyData> RemeshIsotropic(vtkPolyData *in, const RemeshParams &p);
    vtkSmartPointer<vtkPolyData> FillHoles(vtkPolyData *in, const HoleFillParams &p);

} // namespace pre
