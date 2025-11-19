#include "UtilsVTK.h"
#include <vtkPolyData.h>
#include <vtkTriangleFilter.h>
#include <vtkCellArray.h>
#include <vtkIdList.h>
#include <vtkPoints.h>
#include <vtkSmartPointer.h>
#include <cmath>

namespace utils
{

    vtkSmartPointer<vtkPolyData> EnsureTriangles(vtkPolyData *in)
    {
        if (!in)
            return nullptr;
        vtkSmartPointer<vtkPolyData> pd(in);
        // quick check: if all polys already triangles, skip
        vtkCellArray *polys = pd->GetPolys();
        if (!polys)
            return pd;

        vtkIdType npts;
        const vtkIdType *ids;
        bool allTri = true;
        polys->InitTraversal();
        while (polys->GetNextCell(npts, ids))
        {
            if (npts != 3)
            {
                allTri = false;
                break;
            }
        }
        if (allTri)
            return pd;

        vtkSmartPointer<vtkTriangleFilter> tri = vtkSmartPointer<vtkTriangleFilter>::New();
        tri->SetInputData(pd);
        tri->Update();
        vtkSmartPointer<vtkPolyData> out = vtkSmartPointer<vtkPolyData>::New();
        out->ShallowCopy(tri->GetOutput());
        return out;
    }

    vtkSmartPointer<vtkPolyData> DeepCopyPolyData(vtkPolyData *in)
    {
        if (!in)
            return nullptr;
        vtkSmartPointer<vtkPolyData> copy = vtkSmartPointer<vtkPolyData>::New();
        copy->DeepCopy(in);
        return copy;
    }

    static inline double dist3(const double a[3], const double b[3])
    {
        const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    double MeanEdgeLength(vtkPolyData *pd)
    {
        if (!pd)
            return 0.0;
        vtkPoints *P = pd->GetPoints();
        vtkCellArray *polys = pd->GetPolys();
        if (!P || !polys || P->GetNumberOfPoints() == 0)
            return 0.0;

        vtkIdType npts;
        const vtkIdType *ids;
        polys->InitTraversal();

        double p0[3], p1[3], p2[3];
        double sum = 0.0;
        long long cnt = 0;

        while (polys->GetNextCell(npts, ids))
        {
            if (npts != 3)
                continue;
            P->GetPoint(ids[0], p0);
            P->GetPoint(ids[1], p1);
            P->GetPoint(ids[2], p2);
            sum += dist3(p0, p1) + dist3(p1, p2) + dist3(p2, p0);
            cnt += 3;
        }
        if (cnt == 0)
            return 0.0;
        return sum / static_cast<double>(cnt);
    }

    const char *PreviewActorName()
    {
        return "__preview_mesh_actor__";
    }

} // namespace utils
