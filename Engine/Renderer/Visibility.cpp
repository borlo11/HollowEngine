#include "Engine/Renderer/Visibility.h"

#include <cmath>

namespace hollow {

VisibilityFrustum ExtractFrustum(const DirectX::XMFLOAT4X4& m) noexcept {
    VisibilityFrustum result;
    result.planes = {{{m._14+m._11,m._24+m._21,m._34+m._31,m._44+m._41},
        {m._14-m._11,m._24-m._21,m._34-m._31,m._44-m._41},
        {m._14+m._12,m._24+m._22,m._34+m._32,m._44+m._42},
        {m._14-m._12,m._24-m._22,m._34-m._32,m._44-m._42},
        {m._13,m._23,m._33,m._43},
        {m._14-m._13,m._24-m._23,m._34-m._33,m._44-m._43}}};
    for (auto& p:result.planes) {
        const double length=std::sqrt(double(p.x)*p.x+double(p.y)*p.y+double(p.z)*p.z);
        if (!std::isfinite(length) || length<1.e-20 || !std::isfinite(p.w)) return {};
        p={float(p.x/length),float(p.y/length),float(p.z/length),float(p.w/length)};
        if (!std::isfinite(p.w)) return {};
    }
    result.valid=true;
    return result;
}

bool IntersectsFrustum(const VisibilityFrustum& frustum,const MeshBounds& b,
    const DirectX::XMFLOAT4X4& m,bool includeDepthPlanes) noexcept {
    if (!frustum.valid) return true;
    const double cx=(double(b.min.x)+b.max.x)*.5, cy=(double(b.min.y)+b.max.y)*.5,
        cz=(double(b.min.z)+b.max.z)*.5;
    const double ex=(double(b.max.x)-b.min.x)*.5, ey=(double(b.max.y)-b.min.y)*.5,
        ez=(double(b.max.z)-b.min.z)*.5;
    const double x=cx*m._11+cy*m._21+cz*m._31+m._41;
    const double y=cx*m._12+cy*m._22+cz*m._32+m._42;
    const double z=cx*m._13+cy*m._23+cz*m._33+m._43;
    const double hx=ex*std::abs(double(m._11))+ey*std::abs(double(m._21))+ez*std::abs(double(m._31));
    const double hy=ex*std::abs(double(m._12))+ey*std::abs(double(m._22))+ez*std::abs(double(m._32));
    const double hz=ex*std::abs(double(m._13))+ey*std::abs(double(m._23))+ez*std::abs(double(m._33));
    if (ex<0 || ey<0 || ez<0 || !std::isfinite(x+y+z+hx+hy+hz)) return true;
    const std::size_t count=includeDepthPlanes?6:4;
    for (std::size_t i=0;i<count;++i) {
        const auto& p=frustum.planes[i];
        const double distance=p.x*x+p.y*y+p.z*z+p.w;
        const double radius=std::abs(p.x)*hx+std::abs(p.y)*hy+std::abs(p.z)*hz;
        // A scale-aware margin prevents edge popping from float camera/projection rounding.
        const double margin=1.e-5*(1+std::abs(distance)+radius);
        if (distance+radius < -margin) return false;
    }
    return true;
}

} // namespace hollow
