// Forest pilot cameras included by AshValleyVisualAudit.cpp.
// The close-up cameras target the authored forest detail locations.
constexpr View kForestNear{"forest-near", {-10.5f, 1.65f, 108.0f}, -0.395f, .10f};
constexpr View kForestMid{"forest-mid", {-30.5f, 1.65f, 95.0f}, 0.38f, .09f};
constexpr View kForestPanorama{"forest-elevated-panorama", {-2.0f, 24.0f, 92.0f}, -0.356f, -.33f};
constexpr View kTreeCloseup{"tree-closeup", {-17.5f, 1.95f, 121.0f}, 0.656f, .36f};
constexpr View kFernCloseup{"fern-closeup", {-10.0f, 1.45f, 105.0f}, 0.25f, 0.05f};
constexpr View kRockCloseup{"rock-closeup", {-24.0f, 1.65f, 111.0f}, 0.55f, 0.08f};
constexpr View kForestGroundCloseup{"forest-ground-closeup", {-13.0f, 1.35f, 111.0f}, 0.45f, -0.12f};
// Dedicated terrain PBR QA view.  The eye is just outside the authored patch at
// x[18,34], z[-48,-32], and the direction is derived toward its centre (26,0,-40)
// using Camera's +Z-forward convention: yaw=atan2(dx,dz), pitch=atan2(dy,horizontal).
const View kTerrainPbrPatchCloseup{"terrain-pbr-patch-closeup", {26.0f, 2.0f, -52.0f},
    std::atan2(0.0f, 12.0f), std::atan2(-2.0f, 12.0f)};
