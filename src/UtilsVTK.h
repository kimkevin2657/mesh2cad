#pragma once
#include <vtkSmartPointer.h>

class vtkPolyData;
class vtkPoints;

namespace utils
{

    // Deep-copy a polydata (safe snapshot for undo)
    vtkSmartPointer<vtkPolyData> DeepCopyPolyData(vtkPolyData *in);

    // Compute mean edge length (triangles)
    double MeanEdgeLength(vtkPolyData *pd);

    // Make a temporary preview name string (for UI)
    const char *PreviewActorName();

    // Rebuild polys to be strictly triangles if needed
    vtkSmartPointer<vtkPolyData> EnsureTriangles(vtkPolyData *in);

} // namespace utils
