#pragma once

#include <cstdint>

namespace hyko {

// Depth targets for one cascaded directional light, two spot lights, and two point lights.
class ShadowMap {
public:
    static constexpr int kCascades = 4;
    static constexpr int kCascadeSize = 1024;
    static constexpr int kSpotShadows = 2;
    static constexpr int kSpotSize = 1024;
    static constexpr int kPointShadows = 2;
    static constexpr int kPointSize = 512;

    ShadowMap();
    ~ShadowMap();

    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;

    bool Ready() const { return m_Ready; }
    void Ensure();

    void BeginDirectional(int cascade);
    void BeginSpot(int index);
    void BeginPointFace(int light, int face);

    std::uint32_t DirectionalArray() const { return m_DirArray; }
    std::uint32_t SpotTexture(int index) const;
    std::uint32_t PointCube(int light) const;

private:
    bool m_Ready = false;
    std::uint32_t m_DirFbo = 0;
    std::uint32_t m_DirArray = 0;
    std::uint32_t m_SpotFbo = 0;
    std::uint32_t m_SpotTex[kSpotShadows]{};
    std::uint32_t m_PointFbo = 0;
    std::uint32_t m_PointCube[kPointShadows]{};
    std::uint32_t m_PointDepth = 0;
};

}  // namespace hyko
