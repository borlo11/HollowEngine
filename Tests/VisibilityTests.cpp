#include "Engine/Renderer/Visibility.h"
#include "TestSupport.h"
#include <limits>

using namespace hollow;
using namespace hollow::test;

namespace {
DirectX::XMFLOAT4X4 Matrix(DirectX::FXMMATRIX value) {
    DirectX::XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(&result,value);
    return result;
}
const MeshBounds unit{{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
}

HOLLOW_TEST(VisibilityUsesDirect3DNearFarAndAllSidePlanes) {
    const auto f=ExtractFrustum(Matrix(DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2,1,1,100)));
    Require(f.valid,"perspective frustum is usable");
    const auto at=[&](float x,float y,float z) { return IntersectsFrustum(f,unit,Matrix(DirectX::XMMatrixTranslation(x,y,z))); };
    Require(at(0,0,5),"front object visible");
    Require(at(0,0,.5f),"bounds touching near plane retained");
    Require(at(0,0,100.5f),"bounds touching far plane retained");
    Require(!at(0,0,-5) && !at(0,0,102),"behind camera and past far culled");
    Require(!at(-20,0,5) && !at(20,0,5) && !at(0,-20,5) && !at(0,20,5),"four side planes reject");
}

HOLLOW_TEST(VisibilityUsesMeshOffsetAndFullSizeInsteadOfEntityOrigin) {
    const auto f=ExtractFrustum(Matrix(DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2,1,1,100)));
    const auto world=Matrix(DirectX::XMMatrixIdentity());
    Require(IntersectsFrustum(f,{{-100,-1,5},{100,1,8}},world),"large strip crossing view retained even with origin behind near plane");
    Require(!IntersectsFrustum(f,{{100,0,5},{110,2,8}},world),"local offset mesh outside view rejected");
    Require(IntersectsFrustum(f,{{100,0,5},{110,2,8}},Matrix(DirectX::XMMatrixTranslation(-105,0,0))),"offset local geometry transformed into view retained");
}

HOLLOW_TEST(VisibilityHandlesOrthographicRotationReflectionAndShear) {
    const auto f=ExtractFrustum(Matrix(DirectX::XMMatrixOrthographicOffCenterLH(-3,7,-4,6,1,20)));
    auto world=Matrix(DirectX::XMMatrixScaling(-4,2,3)*DirectX::XMMatrixRotationY(.7f)*DirectX::XMMatrixTranslation(5,1,5));
    world._21=.6f;
    Require(IntersectsFrustum(f,unit,world),"rotated reflected sheared visible bounds retained");
    world._41=30;
    Require(!IntersectsFrustum(f,unit,world),"same bounds outside light volume rejected");
    world=Matrix(DirectX::XMMatrixTranslation(0,0,-100));
    Require(!IntersectsFrustum(f,unit,world),"ordinary depth planes reject distant caster");
    Require(IntersectsFrustum(f,unit,world,false),"depth-clamped shadow rasterizer retains caster toward light");
}

HOLLOW_TEST(VisibilityRetainsUnreliableDataConservatively) {
    auto invalid=Matrix(DirectX::XMMatrixIdentity());
    invalid._11=std::numeric_limits<float>::quiet_NaN();
    const auto bad=ExtractFrustum(invalid);
    Require(!bad.valid && IntersectsFrustum(bad,unit,invalid),"invalid plane cannot hide geometry");
    const auto f=ExtractFrustum(Matrix(DirectX::XMMatrixIdentity()));
    Require(IntersectsFrustum(f,{{1,1,1},{-1,-1,-1}},Matrix(DirectX::XMMatrixIdentity())),"inverted bounds treated unknown");
}

int main(int argc,char** argv) { return RunAll("HollowVisibilityTests",argc,argv); }
