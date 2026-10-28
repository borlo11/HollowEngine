#include "Engine/Assets/AssetManifest.h"
#include "TestSupport.h"
using namespace hollow; using namespace hollow::test;
HOLLOW_TEST(AssetManifestRoundTripsAndRejectsDuplicates) { AssetManifest m; RequireOk(m.Add({"Models/a.obj","model",{"Materials/a.mtl"}})); Require(m.Find("Models/a.obj")!=nullptr,"entry found"); const auto text=RequireValue(m.Save()); const auto parsed=RequireValue(AssetManifest::Parse(text)); Require(parsed.Find("Models/a.obj")!=nullptr,"round trip"); RequireError(m.Add({"Models/a.obj","model",{}}),ErrorCode::InvalidArgument,"duplicated"); }
int main(int argc,char**argv){return RunAll("HollowAssetManifestTests",argc,argv);}
