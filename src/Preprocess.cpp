#include "Preprocess.h"
#include "UtilsVTK.h"

#include <vtkPolyData.h>
#include <vtkSmartPointer.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkIdList.h>
#include <vtkPointData.h>
#include <vtkDataArray.h>
#include <vtkStaticPointLocator.h>
#include <vtkWindowedSincPolyDataFilter.h> // If missing in your VTK, swap to vtkSmoothPolyDataFilter (see note)
#include <vtkCleanPolyData.h>
#include <vtkFillHolesFilter.h>
#include <vtkTriangleFilter.h>
#include <vtkDecimatePro.h>
#include <vtkLoopSubdivisionFilter.h>
#include <vtkFeatureEdges.h>
#include <vtkAppendPolyData.h>
#include <vtkBoundingBox.h>

#include <vector>
#include <algorithm>
#include <numeric>
#include <cmath>

namespace pre
{

    // ---- 5.1 Statistical outlier removal ----
    vtkSmartPointer<vtkPolyData> RemoveOutliers(vtkPolyData *in, const StatOutlierParams &p)
    {
        if (!in || in->GetNumberOfPoints() == 0)
            return utils::DeepCopyPolyData(in);

        auto pd = utils::EnsureTriangles(in);
        vtkPoints *P = pd->GetPoints();
        const vtkIdType n = P->GetNumberOfPoints();

        vtkSmartPointer<vtkStaticPointLocator> loc = vtkSmartPointer<vtkStaticPointLocator>::New();
        loc->SetDataSet(pd);
        loc->BuildLocator();

        std::vector<double> meanDist(n, 0.0);

        double pt[3], q[3];
        for (vtkIdType i = 0; i < n; ++i)
        {
            P->GetPoint(i, pt);
            vtkIdList *neigh = vtkIdList::New();
            loc->FindClosestNPoints(p.kNeighbors + 1, pt, neigh); // includes itself
            double sum = 0.0;
            int cnt = 0;
            for (vtkIdType k = 0; k < neigh->GetNumberOfIds(); ++k)
            {
                vtkIdType j = neigh->GetId(k);
                if (j == i)
                    continue;
                P->GetPoint(j, q);
                const double dx = pt[0] - q[0], dy = pt[1] - q[1], dz = pt[2] - q[2];
                sum += std::sqrt(dx * dx + dy * dy + dz * dz);
                ++cnt;
            }
            neigh->Delete();
            meanDist[i] = (cnt > 0) ? (sum / cnt) : 0.0;
        }

        const double mean = std::accumulate(meanDist.begin(), meanDist.end(), 0.0) / std::max<vtkIdType>(n, 1);
        double var = 0.0;
        for (double v : meanDist)
        {
            const double d = v - mean;
            var += d * d;
        }
        var /= std::max<vtkIdType>(n - 1, 1);
        const double sd = std::sqrt(var);
        const double thresh = mean + p.stdDevMulThresh * sd;

        std::vector<char> keep(n, 1);
        for (vtkIdType i = 0; i < n; ++i)
        {
            if (meanDist[i] > thresh)
                keep[i] = 0;
        }

        vtkSmartPointer<vtkPolyData> out = vtkSmartPointer<vtkPolyData>::New();
        vtkSmartPointer<vtkPoints> P2 = vtkSmartPointer<vtkPoints>::New();
        P2->SetDataTypeToDouble();

        std::vector<vtkIdType> oldToNew(n, -1);
        for (vtkIdType i = 0; i < n; ++i)
        {
            if (!keep[i])
                continue;
            double a[3];
            P->GetPoint(i, a);
            vtkIdType ni = P2->InsertNextPoint(a);
            oldToNew[i] = ni;
        }

        vtkSmartPointer<vtkCellArray> polysIn = pd->GetPolys();
        vtkSmartPointer<vtkCellArray> polysOut = vtkSmartPointer<vtkCellArray>::New();

        polysIn->InitTraversal();
        vtkIdType m;
        const vtkIdType *tri;
        while (polysIn->GetNextCell(m, tri))
        {
            if (m != 3)
                continue;
            const vtkIdType a = tri[0], b = tri[1], c = tri[2];
            if (!keep[a] || !keep[b] || !keep[c])
                continue;
            vtkIdType na = oldToNew[a], nb = oldToNew[b], nc = oldToNew[c];
            if (na < 0 || nb < 0 || nc < 0)
                continue;
            if (na == nb || nb == nc || nc == na)
                continue;
            polysOut->InsertNextCell(3);
            polysOut->InsertCellPoint(na);
            polysOut->InsertCellPoint(nb);
            polysOut->InsertCellPoint(nc);
        }

        out->SetPoints(P2);
        out->SetPolys(polysOut);
        out->BuildCells();
        out->BuildLinks();
        return out;
    }

    // ---- 5.2 Duplicate removal (weld) ----
    vtkSmartPointer<vtkPolyData> WeldDuplicates(vtkPolyData *in, const WeldParams &p, int *collapsedCount)
    {
        if (collapsedCount)
            *collapsedCount = 0;
        if (!in)
            return nullptr;

        vtkSmartPointer<vtkCleanPolyData> clean = vtkSmartPointer<vtkCleanPolyData>::New();
        clean->SetInputData(in);
        clean->SetTolerance(p.weldEps);
        clean->ToleranceIsAbsoluteOn();
        clean->PointMergingOn();
        clean->ConvertPolysToLinesOff();
        clean->ConvertLinesToPointsOff();
        clean->Update();

        if (collapsedCount)
        {
            const vtkIdType before = in->GetNumberOfPoints();
            const vtkIdType after = clean->GetOutput()->GetNumberOfPoints();
            *collapsedCount = static_cast<int>((before > after) ? (before - after) : 0);
        }

        auto out = vtkSmartPointer<vtkPolyData>::New();
        out->ShallowCopy(clean->GetOutput());
        return out;
    }

    // ---- 5.3 Taubin smoothing (non-shrinking via WindowedSinc) ----
    vtkSmartPointer<vtkPolyData> SmoothTaubin(vtkPolyData *in, const TaubinParams &p)
    {
        if (!in)
            return nullptr;

        vtkSmartPointer<vtkWindowedSincPolyDataFilter> f = vtkSmartPointer<vtkWindowedSincPolyDataFilter>::New();
        f->SetInputData(in);
        f->SetNumberOfIterations(p.iterations);
        f->SetPassBand(p.passBand); // lower = smoother
        f->BoundarySmoothingOff();
        if (p.boundarySmoothing)
            f->BoundarySmoothingOn();

        if (p.featureEdgePreserve)
        {
            f->FeatureEdgeSmoothingOff(); // preserve features
            f->SetFeatureAngle(p.featureAngleDeg);
            f->SetEdgeAngle(p.featureAngleDeg);
            f->SetNonManifoldSmoothing(false);
        }
        else
        {
            f->FeatureEdgeSmoothingOn();
        }

        f->NormalizeCoordinatesOn(); // non-shrinking behavior
        f->Update();

        auto out = vtkSmartPointer<vtkPolyData>::New();
        out->ShallowCopy(f->GetOutput());
        return out;
    }

    // ---- 5.4 Isotropic-ish remeshing (heuristic) ----
    vtkSmartPointer<vtkPolyData> RemeshIsotropic(vtkPolyData *in, const RemeshParams &p)
    {
        if (!in)
            return nullptr;

        auto pd = utils::EnsureTriangles(in);
        double meanLen = utils::MeanEdgeLength(pd);
        double target = (p.targetEdgeLen > 0.0 ? p.targetEdgeLen : meanLen);

        vtkSmartPointer<vtkPolyData> current = pd;

        for (int it = 0; it < std::max(1, p.iterations); ++it)
        {
            meanLen = utils::MeanEdgeLength(current);
            if (meanLen <= 0.0 || target <= 0.0)
                break;

            if (meanLen > target * 1.05)
            {
                // Refine via Loop subdivision
                vtkSmartPointer<vtkLoopSubdivisionFilter> sub = vtkSmartPointer<vtkLoopSubdivisionFilter>::New();
                sub->SetInputData(current);
                sub->SetNumberOfSubdivisions(1);
                sub->Update();
                current = utils::EnsureTriangles(sub->GetOutput());
            }
            else if (meanLen < target * 0.95)
            {
                // Coarsen via DecimatePro
                vtkSmartPointer<vtkDecimatePro> dec = vtkSmartPointer<vtkDecimatePro>::New();
                dec->SetInputData(current);

                double ratio = meanLen / target;                             // < 1
                double targetReduction = std::clamp(1.0 - ratio, 0.05, 0.9); // heuristic
                dec->SetTargetReduction(targetReduction);

                dec->PreserveTopologyOn();
                dec->BoundaryVertexDeletionOff();
                dec->SplittingOff(); // <-- keep sharp edges (no new splits)
                if (p.protectSharpEdges)
                {
                    dec->SetFeatureAngle(30.0);
                    dec->SetPreserveTopology(1);
                }
                dec->Update();
                current = utils::EnsureTriangles(dec->GetOutput());
            }
            else
            {
                break; // close enough
            }
        }

        return current;
    }

    // ---- 5.5 Hole filling ----
    vtkSmartPointer<vtkPolyData> FillHoles(vtkPolyData *in, const HoleFillParams &p)
    {
        if (!in)
            return nullptr;

        double useDiameter = p.maxHoleDiameter;
        if (useDiameter <= 0.0)
        {
            double b[6];
            in->GetBounds(b);
            double dx = (b[1] - b[0]), dy = (b[3] - b[2]), dz = (b[5] - b[4]);
            const double diag = std::sqrt(dx * dx + dy * dy + dz * dz);
            useDiameter = p.bboxFraction * diag;
        }

        vtkSmartPointer<vtkFillHolesFilter> fill = vtkSmartPointer<vtkFillHolesFilter>::New();
        fill->SetInputData(in);
        fill->SetHoleSize(useDiameter); // roughly radius in world units
        fill->Update();

        auto out = vtkSmartPointer<vtkPolyData>::New();
        out->ShallowCopy(fill->GetOutput());
        return out;
    }

} // namespace pre
