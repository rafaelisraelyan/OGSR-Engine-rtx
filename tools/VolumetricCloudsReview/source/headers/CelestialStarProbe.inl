struct StarRange { UINT offset, count; };
struct BinnedStars
{
    std::vector<StarRange> ranges;
    std::vector<Float4> samples;
    double visibleFlux = 0;
};

BinnedStars BinStars(const celestial::UnifiedState& state, const Model& medium, double height,
    UINT width, UINT rows, bool alignWithMoon)
{
    using namespace celestial;
    static const auto catalogue = [] {
        std::array<Star,StarCount> stars{};
        for (unsigned i = 0; i < StarCount; ++i)
            stars[i] = ProceduralStar(i);
        return stars;
    }();
    struct PixelSample { UINT pixel; Float4 star; };
    std::vector<PixelSample> assigned;
    assigned.reserve(StarCount*4);
    BinnedStars frame;
    frame.ranges.resize(width*rows);
    const double ratio = medium.radius/(medium.radius+height);
    const double horizon = -std::sqrt((1-ratio)*(1+ratio));
    const double lunarLimit = std::cos(state.moon.angularRadius);
    for (unsigned i = 0; i < StarCount; ++i)
    {
        const auto& star = catalogue[i];
        const Vec3 direction = alignWithMoon && i == 0 ? state.moon.toMoon : EquatorialToLocal(star.equatorial, state.sidereal);
        if (direction.y < -std::sqrt(.5))
            continue;
        if (direction.y >= horizon && direction.Dot(state.moon.toMoon) < lunarLimit)
            frame.visibleFlux += star.relativeFlux;
        const double px = (.5+std::atan2(direction.z,direction.x)/(2*std::numbers::pi))*width-.5;
        const double py = (.5*std::numbers::pi-std::atan2(direction.y,std::hypot(direction.x,direction.z)))/StarElevationSpan*rows-.5;
        const int left = int(std::floor(px)), top = int(std::floor(py));
        const double fx = px-left, fy = py-top;
        for (int dy = 0; dy < 2; ++dy)
            for (int dx = 0; dx < 2; ++dx)
            {
                const auto x = UINT((left+dx+int(width))%int(width));
                const auto y = UINT(std::clamp(top+dy, 0, int(rows)-1));
                const double weight = (dx ? fx : 1-fx)*(dy ? fy : 1-fy);
                assigned.push_back({y*width+x, Pack(direction, star.relativeFlux*weight)});
            }
    }
    std::stable_sort(assigned.begin(), assigned.end(), [](const auto& a, const auto& b) { return a.pixel < b.pixel; });
    frame.samples.reserve(assigned.size());
    for (const auto& element : assigned)
    {
        auto& range = frame.ranges[element.pixel];
        if (range.count++ == 0)
            range.offset = UINT(frame.samples.size());
        frame.samples.push_back(element.star);
    }
    return frame;
}
