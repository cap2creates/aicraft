#include "beta_world.h"
#include "image_loader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <vector>

namespace aicraft {
namespace {

constexpr std::uint64_t kJavaMultiplier = 0x5DEECE66DULL;
constexpr std::uint64_t kJavaAddend = 0xBULL;
constexpr std::uint64_t kJavaMask = (1ULL << 48U) - 1ULL;

class JavaRandom {
public:
    explicit JavaRandom(std::int64_t seed) {
        set_seed(seed);
    }

    void set_seed(std::int64_t seed) {
        seed_ = (static_cast<std::uint64_t>(seed) ^ kJavaMultiplier) & kJavaMask;
    }

    int next(int bits) {
        seed_ = (seed_ * kJavaMultiplier + kJavaAddend) & kJavaMask;
        return static_cast<int>(seed_ >> (48 - bits));
    }

    int next_int(int bound) {
        if (bound <= 0) {
            return 0;
        }

        if ((bound & -bound) == bound) {
            return static_cast<int>((bound * static_cast<long long>(next(31))) >> 31);
        }

        int bits = 0;
        int value = 0;
        do {
            bits = next(31);
            value = bits % bound;
        } while (bits - value + (bound - 1) < 0);
        return value;
    }

    double next_double() {
        const std::uint64_t upper = static_cast<std::uint64_t>(next(26));
        const std::uint64_t lower = static_cast<std::uint64_t>(next(27));
        return static_cast<double>((upper << 27U) + lower) / static_cast<double>(1ULL << 53U);
    }

    std::int64_t next_long() {
        const std::uint64_t upper = static_cast<std::uint64_t>(static_cast<std::uint32_t>(next(32)));
        const std::uint64_t lower = static_cast<std::uint64_t>(static_cast<std::uint32_t>(next(32)));
        return static_cast<std::int64_t>((upper << 32U) | lower);
    }

private:
    std::uint64_t seed_ = 0;
};

class BetaPerlinNoise {
public:
    explicit BetaPerlinNoise(JavaRandom& random) {
        x_coord_ = random.next_double() * 256.0;
        y_coord_ = random.next_double() * 256.0;
        z_coord_ = random.next_double() * 256.0;

        for (int index = 0; index < 256; ++index) {
            permutations_[index] = index;
        }

        for (int index = 0; index < 256; ++index) {
            const int swap_index = random.next_int(256 - index) + index;
            std::swap(permutations_[index], permutations_[swap_index]);
            permutations_[index + 256] = permutations_[index];
        }
    }

    double sample(double x, double y, double z) const {
        double sample_x = x + x_coord_;
        double sample_y = y + y_coord_;
        double sample_z = z + z_coord_;

        int floor_x = static_cast<int>(sample_x);
        int floor_y = static_cast<int>(sample_y);
        int floor_z = static_cast<int>(sample_z);
        if (sample_x < static_cast<double>(floor_x)) {
            --floor_x;
        }
        if (sample_y < static_cast<double>(floor_y)) {
            --floor_y;
        }
        if (sample_z < static_cast<double>(floor_z)) {
            --floor_z;
        }

        const int wrapped_x = floor_x & 255;
        const int wrapped_y = floor_y & 255;
        const int wrapped_z = floor_z & 255;

        sample_x -= static_cast<double>(floor_x);
        sample_y -= static_cast<double>(floor_y);
        sample_z -= static_cast<double>(floor_z);

        const double fade_x = fade(sample_x);
        const double fade_y = fade(sample_y);
        const double fade_z = fade(sample_z);

        const int perm_xy = permutations_[wrapped_x] + wrapped_y;
        const int perm_xyz = permutations_[perm_xy] + wrapped_z;
        const int perm_xy1z = permutations_[perm_xy + 1] + wrapped_z;
        const int perm_x1y = permutations_[wrapped_x + 1] + wrapped_y;
        const int perm_x1yz = permutations_[perm_x1y] + wrapped_z;
        const int perm_x1y1z = permutations_[perm_x1y + 1] + wrapped_z;

        const double x1 =
            lerp(fade_x,
                 grad(permutations_[perm_xyz], sample_x, sample_y, sample_z),
                 grad(permutations_[perm_x1yz], sample_x - 1.0, sample_y, sample_z));
        const double x2 =
            lerp(fade_x,
                 grad(permutations_[perm_xy1z], sample_x, sample_y - 1.0, sample_z),
                 grad(permutations_[perm_x1y1z], sample_x - 1.0, sample_y - 1.0, sample_z));
        const double x3 =
            lerp(fade_x,
                 grad(permutations_[perm_xyz + 1], sample_x, sample_y, sample_z - 1.0),
                 grad(permutations_[perm_x1yz + 1], sample_x - 1.0, sample_y, sample_z - 1.0));
        const double x4 =
            lerp(fade_x,
                 grad(permutations_[perm_xy1z + 1], sample_x, sample_y - 1.0, sample_z - 1.0),
                 grad(permutations_[perm_x1y1z + 1], sample_x - 1.0, sample_y - 1.0, sample_z - 1.0));

        return lerp(fade_z, lerp(fade_y, x1, x2), lerp(fade_y, x3, x4));
    }

    double sample_2d(double x, double z) const {
        return sample(x, z, 0.0);
    }

    void accumulate(
        std::vector<double>& values,
        double x,
        double y,
        double z,
        int size_x,
        int size_y,
        int size_z,
        double scale_x,
        double scale_y,
        double scale_z,
        double amplitude) const {
        int value_index = 0;
        const double inverse_amplitude = 1.0 / amplitude;

        if (size_y == 1) {
            for (int offset_x = 0; offset_x < size_x; ++offset_x) {
                double sample_x = (x + static_cast<double>(offset_x)) * scale_x + x_coord_;
                int floor_x = static_cast<int>(sample_x);
                if (sample_x < static_cast<double>(floor_x)) {
                    --floor_x;
                }

                const int wrapped_x = floor_x & 255;
                sample_x -= static_cast<double>(floor_x);
                const double fade_x = fade(sample_x);

                for (int offset_z = 0; offset_z < size_z; ++offset_z) {
                    double sample_z = (z + static_cast<double>(offset_z)) * scale_z + z_coord_;
                    int floor_z = static_cast<int>(sample_z);
                    if (sample_z < static_cast<double>(floor_z)) {
                        --floor_z;
                    }

                    const int wrapped_z = floor_z & 255;
                    sample_z -= static_cast<double>(floor_z);
                    const double fade_z = fade(sample_z);
                    const int perm_x = permutations_[wrapped_x];
                    const int perm_xz = permutations_[perm_x] + wrapped_z;
                    const int perm_x1 = permutations_[wrapped_x + 1];
                    const int perm_x1z = permutations_[perm_x1] + wrapped_z;
                    const double lower =
                        lerp(fade_x, grad_2d(permutations_[perm_xz], sample_x, sample_z), grad(permutations_[perm_x1z], sample_x - 1.0, 0.0, sample_z));
                    const double upper =
                        lerp(fade_x, grad(permutations_[perm_xz + 1], sample_x, 0.0, sample_z - 1.0), grad(permutations_[perm_x1z + 1], sample_x - 1.0, 0.0, sample_z - 1.0));
                    values[static_cast<std::size_t>(value_index++)] += lerp(fade_z, lower, upper) * inverse_amplitude;
                }
            }
            return;
        }

        int cached_y = -1;
        double lerp000 = 0.0;
        double lerp001 = 0.0;
        double lerp010 = 0.0;
        double lerp011 = 0.0;

        for (int offset_x = 0; offset_x < size_x; ++offset_x) {
            double sample_x = (x + static_cast<double>(offset_x)) * scale_x + x_coord_;
            int floor_x = static_cast<int>(sample_x);
            if (sample_x < static_cast<double>(floor_x)) {
                --floor_x;
            }

            const int wrapped_x = floor_x & 255;
            sample_x -= static_cast<double>(floor_x);
            const double fade_x = fade(sample_x);

            for (int offset_z = 0; offset_z < size_z; ++offset_z) {
                double sample_z = (z + static_cast<double>(offset_z)) * scale_z + z_coord_;
                int floor_z = static_cast<int>(sample_z);
                if (sample_z < static_cast<double>(floor_z)) {
                    --floor_z;
                }

                const int wrapped_z = floor_z & 255;
                sample_z -= static_cast<double>(floor_z);
                const double fade_z = fade(sample_z);

                for (int offset_y = 0; offset_y < size_y; ++offset_y) {
                    double sample_y = (y + static_cast<double>(offset_y)) * scale_y + y_coord_;
                    int floor_y = static_cast<int>(sample_y);
                    if (sample_y < static_cast<double>(floor_y)) {
                        --floor_y;
                    }

                    const int wrapped_y = floor_y & 255;
                    sample_y -= static_cast<double>(floor_y);
                    const double fade_y = fade(sample_y);

                    if (offset_y == 0 || wrapped_y != cached_y) {
                        cached_y = wrapped_y;
                        const int perm_xy = permutations_[wrapped_x] + wrapped_y;
                        const int perm_xyz = permutations_[perm_xy] + wrapped_z;
                        const int perm_xy1z = permutations_[perm_xy + 1] + wrapped_z;
                        const int perm_x1y = permutations_[wrapped_x + 1] + wrapped_y;
                        const int perm_x1yz = permutations_[perm_x1y] + wrapped_z;
                        const int perm_x1y1z = permutations_[perm_x1y + 1] + wrapped_z;
                        lerp000 =
                            lerp(fade_x,
                                 grad(permutations_[perm_xyz], sample_x, sample_y, sample_z),
                                 grad(permutations_[perm_x1yz], sample_x - 1.0, sample_y, sample_z));
                        lerp001 =
                            lerp(fade_x,
                                 grad(permutations_[perm_xy1z], sample_x, sample_y - 1.0, sample_z),
                                 grad(permutations_[perm_x1y1z], sample_x - 1.0, sample_y - 1.0, sample_z));
                        lerp010 =
                            lerp(fade_x,
                                 grad(permutations_[perm_xyz + 1], sample_x, sample_y, sample_z - 1.0),
                                 grad(permutations_[perm_x1yz + 1], sample_x - 1.0, sample_y, sample_z - 1.0));
                        lerp011 =
                            lerp(fade_x,
                                 grad(permutations_[perm_xy1z + 1], sample_x, sample_y - 1.0, sample_z - 1.0),
                                 grad(permutations_[perm_x1y1z + 1], sample_x - 1.0, sample_y - 1.0, sample_z - 1.0));
                    }

                    const double lower = lerp(fade_y, lerp000, lerp001);
                    const double upper = lerp(fade_y, lerp010, lerp011);
                    values[static_cast<std::size_t>(value_index++)] += lerp(fade_z, lower, upper) * inverse_amplitude;
                }
            }
        }
    }

private:
    static double fade(double value) {
        return value * value * value * (value * (value * 6.0 - 15.0) + 10.0);
    }

    static double lerp(double alpha, double start, double end) {
        return start + alpha * (end - start);
    }

    static double grad_2d(int hash, double x, double z) {
        const int gradient = hash & 15;
        const double u = static_cast<double>(1 - ((gradient & 8) >> 3)) * x;
        const double v = gradient < 4 ? 0.0 : ((gradient != 12 && gradient != 14) ? z : x);
        return ((gradient & 1) == 0 ? u : -u) + ((gradient & 2) == 0 ? v : -v);
    }

    static double grad(int hash, double x, double y, double z) {
        const int gradient = hash & 15;
        const double u = gradient < 8 ? x : y;
        const double v = gradient < 4 ? y : ((gradient != 12 && gradient != 14) ? z : x);
        return ((gradient & 1) == 0 ? u : -u) + ((gradient & 2) == 0 ? v : -v);
    }

    std::array<int, 512> permutations_{};
    double x_coord_ = 0.0;
    double y_coord_ = 0.0;
    double z_coord_ = 0.0;
};

class BetaOctaveNoise {
public:
    BetaOctaveNoise(JavaRandom& random, int octave_count) {
        generators_.reserve(static_cast<std::size_t>(octave_count));
        for (int index = 0; index < octave_count; ++index) {
            generators_.emplace_back(random);
        }
    }

    double sample_2d(double x, double z) const {
        double value = 0.0;
        double scale = 1.0;
        for (const auto& generator : generators_) {
            value += generator.sample_2d(x * scale, z * scale) / scale;
            scale /= 2.0;
        }
        return value;
    }

    void generate_noise_octaves(
        std::vector<double>& values,
        double x,
        double y,
        double z,
        int size_x,
        int size_y,
        int size_z,
        double scale_x,
        double scale_y,
        double scale_z) const {
        const std::size_t value_count =
            static_cast<std::size_t>(size_x) * static_cast<std::size_t>(size_y) * static_cast<std::size_t>(size_z);
        values.assign(value_count, 0.0);

        double scale = 1.0;
        for (const auto& generator : generators_) {
            generator.accumulate(values, x, y, z, size_x, size_y, size_z, scale_x * scale, scale_y * scale, scale_z * scale, scale);
            scale /= 2.0;
        }
    }

    void generate_surface_noise(
        std::vector<double>& values,
        int start_x,
        int start_z,
        int size_x,
        int size_z,
        double scale_x,
        double scale_z) const {
        generate_noise_octaves(
            values,
            static_cast<double>(start_x),
            10.0,
            static_cast<double>(start_z),
            size_x,
            1,
            size_z,
            scale_x,
            1.0,
            scale_z);
    }

private:
    std::vector<BetaPerlinNoise> generators_;
};

class BetaSimplexNoise {
public:
    explicit BetaSimplexNoise(JavaRandom& random) {
        x_offset_ = random.next_double() * 256.0;
        y_offset_ = random.next_double() * 256.0;
        z_offset_ = random.next_double() * 256.0;

        for (int index = 0; index < 256; ++index) {
            permutations_[index] = index;
        }

        for (int index = 0; index < 256; ++index) {
            const int swap_index = random.next_int(256 - index) + index;
            std::swap(permutations_[index], permutations_[swap_index]);
            permutations_[index + 256] = permutations_[index];
        }
    }

    double sample_2d(double x, double y) const {
        static constexpr std::array<std::array<int, 3>, 12> kGradients{{
            {1, 1, 0},
            {-1, 1, 0},
            {1, -1, 0},
            {-1, -1, 0},
            {1, 0, 1},
            {-1, 0, 1},
            {1, 0, -1},
            {-1, 0, -1},
            {0, 1, 1},
            {0, -1, 1},
            {0, 1, -1},
            {0, -1, -1},
        }};

        constexpr double kF2 = 0.5 * (std::sqrt(3.0) - 1.0);
        constexpr double kG2 = (3.0 - std::sqrt(3.0)) / 6.0;

        const double sample_x = x + x_offset_;
        const double sample_y = y + y_offset_;
        const double skew = (sample_x + sample_y) * kF2;
        const int cell_x = fast_floor(sample_x + skew);
        const int cell_y = fast_floor(sample_y + skew);
        const double unskew = static_cast<double>(cell_x + cell_y) * kG2;
        const double origin_x = static_cast<double>(cell_x) - unskew;
        const double origin_y = static_cast<double>(cell_y) - unskew;
        const double local_x0 = sample_x - origin_x;
        const double local_y0 = sample_y - origin_y;

        int step_x = 0;
        int step_y = 0;
        if (local_x0 > local_y0) {
            step_x = 1;
        } else {
            step_y = 1;
        }

        const double local_x1 = local_x0 - static_cast<double>(step_x) + kG2;
        const double local_y1 = local_y0 - static_cast<double>(step_y) + kG2;
        const double local_x2 = local_x0 - 1.0 + 2.0 * kG2;
        const double local_y2 = local_y0 - 1.0 + 2.0 * kG2;

        const int wrapped_x = cell_x & 255;
        const int wrapped_y = cell_y & 255;
        const int gradient0 = permutations_[wrapped_x + permutations_[wrapped_y]] % 12;
        const int gradient1 = permutations_[wrapped_x + step_x + permutations_[wrapped_y + step_y]] % 12;
        const int gradient2 = permutations_[wrapped_x + 1 + permutations_[wrapped_y + 1]] % 12;

        return 70.0 * (corner_contribution(kGradients[gradient0], local_x0, local_y0) +
                       corner_contribution(kGradients[gradient1], local_x1, local_y1) +
                       corner_contribution(kGradients[gradient2], local_x2, local_y2));
    }

private:
    static int fast_floor(double value) {
        return value > 0.0 ? static_cast<int>(value) : static_cast<int>(value) - 1;
    }

    static double corner_contribution(const std::array<int, 3>& gradient, double x, double y) {
        double attenuation = 0.5 - x * x - y * y;
        if (attenuation < 0.0) {
            return 0.0;
        }
        attenuation *= attenuation;
        return attenuation * attenuation *
               (static_cast<double>(gradient[0]) * x + static_cast<double>(gradient[1]) * y);
    }

    std::array<int, 512> permutations_{};
    double x_offset_ = 0.0;
    double y_offset_ = 0.0;
    double z_offset_ = 0.0;
};

class BetaSimplexOctaveNoise {
public:
    BetaSimplexOctaveNoise(std::int64_t seed, int octave_count) : random_(seed) {
        generators_.reserve(static_cast<std::size_t>(octave_count));
        for (int index = 0; index < octave_count; ++index) {
            generators_.emplace_back(random_);
        }
    }

    double sample_2d(double x, double z, double scale_x, double scale_z, double persistence) const {
        double value = 0.0;
        double value_scale = 1.0;
        double coordinate_scale = 1.0;
        const double adjusted_scale_x = scale_x / 1.5;
        const double adjusted_scale_z = scale_z / 1.5;

        for (const auto& generator : generators_) {
            value += generator.sample_2d(
                         x * adjusted_scale_x * coordinate_scale,
                         z * adjusted_scale_z * coordinate_scale) *
                     (0.55 / value_scale);
            coordinate_scale *= persistence;
            value_scale *= 0.5;
        }

        return value;
    }

    void generate(
        std::vector<double>& values,
        double x,
        double z,
        int size_x,
        int size_z,
        double scale_x,
        double scale_z,
        double persistence) const {
        const std::size_t value_count = static_cast<std::size_t>(size_x) * static_cast<std::size_t>(size_z);
        values.assign(value_count, 0.0);

        double value_scale = 1.0;
        double coordinate_scale = 1.0;
        const double adjusted_scale_x = scale_x / 1.5;
        const double adjusted_scale_z = scale_z / 1.5;

        for (const auto& generator : generators_) {
            std::size_t index = 0;
            for (int offset_x = 0; offset_x < size_x; ++offset_x) {
                const double sample_x = (x + static_cast<double>(offset_x)) * adjusted_scale_x * coordinate_scale;
                for (int offset_z = 0; offset_z < size_z; ++offset_z) {
                    const double sample_z = (z + static_cast<double>(offset_z)) * adjusted_scale_z * coordinate_scale;
                    values[index] += generator.sample_2d(sample_x, sample_z) * (0.55 / value_scale);
                    ++index;
                }
            }
            coordinate_scale *= persistence;
            value_scale *= 0.5;
        }
    }

private:
    JavaRandom random_;
    std::vector<BetaSimplexNoise> generators_;
};

enum class BetaBiomeKind {
    Rainforest,
    Swampland,
    SeasonalForest,
    Forest,
    Savanna,
    Shrubland,
    Taiga,
    Desert,
    Plains,
    IceDesert,
    Tundra
};

struct BetaBiomeDefinition {
    BetaBiomeKind kind = BetaBiomeKind::Plains;
    const char* name = "Plains";
    std::uint8_t top_block = 2U;
    std::uint8_t filler_block = 3U;
    bool snowy = false;
    int tree_attempts = 0;
    double terrain_bias = 0.0;
    double terrain_scale = 1.0;
};

struct BetaBiomeSample {
    const BetaBiomeDefinition* biome = nullptr;
    double temperature = 0.5;
    double humidity = 0.5;
};

const BetaBiomeDefinition& biome_definition(BetaBiomeKind kind) {
    static const BetaBiomeDefinition kRainforest{
        BetaBiomeKind::Rainforest, "Rainforest", 2U, 3U, false, 8, 2.0, 1.08};
    static const BetaBiomeDefinition kSwampland{
        BetaBiomeKind::Swampland, "Swampland", 2U, 3U, false, 2, -1.5, 0.45};
    static const BetaBiomeDefinition kSeasonalForest{
        BetaBiomeKind::SeasonalForest, "Seasonal Forest", 2U, 3U, false, 5, 0.5, 0.95};
    static const BetaBiomeDefinition kForest{
        BetaBiomeKind::Forest, "Forest", 2U, 3U, false, 6, 0.75, 1.0};
    static const BetaBiomeDefinition kSavanna{
        BetaBiomeKind::Savanna, "Savanna", 2U, 3U, false, 1, 0.0, 0.75};
    static const BetaBiomeDefinition kShrubland{
        BetaBiomeKind::Shrubland, "Shrubland", 2U, 3U, false, 2, 0.25, 0.8};
    static const BetaBiomeDefinition kTaiga{
        BetaBiomeKind::Taiga, "Taiga", 2U, 3U, true, 6, 1.25, 1.15};
    static const BetaBiomeDefinition kDesert{
        BetaBiomeKind::Desert, "Desert", 12U, 12U, false, 0, -0.25, 0.7};
    static const BetaBiomeDefinition kPlains{
        BetaBiomeKind::Plains, "Plains", 2U, 3U, false, 0, -0.1, 0.7};
    static const BetaBiomeDefinition kIceDesert{
        BetaBiomeKind::IceDesert, "Ice Desert", 12U, 12U, true, 0, -0.4, 0.68};
    static const BetaBiomeDefinition kTundra{
        BetaBiomeKind::Tundra, "Tundra", 2U, 3U, true, 0, 0.2, 0.9};

    switch (kind) {
    case BetaBiomeKind::Rainforest:
        return kRainforest;
    case BetaBiomeKind::Swampland:
        return kSwampland;
    case BetaBiomeKind::SeasonalForest:
        return kSeasonalForest;
    case BetaBiomeKind::Forest:
        return kForest;
    case BetaBiomeKind::Savanna:
        return kSavanna;
    case BetaBiomeKind::Shrubland:
        return kShrubland;
    case BetaBiomeKind::Taiga:
        return kTaiga;
    case BetaBiomeKind::Desert:
        return kDesert;
    case BetaBiomeKind::Plains:
        return kPlains;
    case BetaBiomeKind::IceDesert:
        return kIceDesert;
    case BetaBiomeKind::Tundra:
        return kTundra;
    default:
        return kPlains;
    }
}

const BetaBiomeDefinition& biome_from_lookup(double temperature, double humidity) {
    const double adjusted_humidity = humidity * temperature;
    if (temperature < 0.1) {
        return biome_definition(BetaBiomeKind::Tundra);
    }
    if (adjusted_humidity < 0.2) {
        if (temperature < 0.5) {
            return biome_definition(BetaBiomeKind::Tundra);
        }
        if (temperature < 0.95) {
            return biome_definition(BetaBiomeKind::Savanna);
        }
        return biome_definition(BetaBiomeKind::Desert);
    }
    if (adjusted_humidity > 0.5 && temperature < 0.7) {
        return biome_definition(BetaBiomeKind::Swampland);
    }
    if (temperature < 0.5) {
        return biome_definition(BetaBiomeKind::Taiga);
    }
    if (temperature < 0.97) {
        return adjusted_humidity < 0.35 ? biome_definition(BetaBiomeKind::Shrubland)
                                        : biome_definition(BetaBiomeKind::Forest);
    }
    if (adjusted_humidity < 0.45) {
        return biome_definition(BetaBiomeKind::Plains);
    }
    if (adjusted_humidity < 0.9) {
        return biome_definition(BetaBiomeKind::SeasonalForest);
    }
    return biome_definition(BetaBiomeKind::Rainforest);
}

class BetaBiomeSource {
public:
    explicit BetaBiomeSource(std::int64_t world_seed)
        : temperature_noise_(world_seed * 9871LL, 4),
          humidity_noise_(world_seed * 39811LL, 4),
          blend_noise_(world_seed * 543321LL, 2) {}

    BetaBiomeSample sample(int world_x, int world_z) const {
        std::vector<const BetaBiomeDefinition*> biomes;
        std::vector<double> temperatures;
        std::vector<double> humidity;
        load_block_generator_data(biomes, temperatures, humidity, world_x, world_z, 1, 1);
        return BetaBiomeSample{biomes.front(), temperatures.front(), humidity.front()};
    }

    void load_block_generator_data(
        std::vector<const BetaBiomeDefinition*>& biomes,
        std::vector<double>& temperatures,
        std::vector<double>& humidity,
        int start_x,
        int start_z,
        int width,
        int height) const {
        temperature_noise_.generate(temperatures, static_cast<double>(start_x), static_cast<double>(start_z), width, height, 0.025, 0.025, 0.25);
        humidity_noise_.generate(humidity, static_cast<double>(start_x), static_cast<double>(start_z), width, height, 0.05, 0.05, 1.0 / 3.0);
        std::vector<double> blend;
        blend_noise_.generate(blend, static_cast<double>(start_x), static_cast<double>(start_z), width, height, 0.25, 0.25, 0.5882352941176471);

        biomes.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        for (std::size_t index = 0; index < biomes.size(); ++index) {
            double blend_value = blend[index] * 1.1 + 0.5;
            double temperature = (temperatures[index] * 0.15 + 0.7) * 0.99 + blend_value * 0.01;
            double wetness = (humidity[index] * 0.15 + 0.5) * 0.998 + blend_value * 0.002;
            temperature = 1.0 - (1.0 - temperature) * (1.0 - temperature);
            temperature = std::clamp(temperature, 0.0, 1.0);
            wetness = std::clamp(wetness, 0.0, 1.0);
            temperatures[index] = temperature;
            humidity[index] = wetness;
            biomes[index] = &biome_from_lookup(temperature, wetness);
        }
    }

    void get_temperatures(std::vector<double>& temperatures, int start_x, int start_z, int width, int height) const {
        temperature_noise_.generate(temperatures, static_cast<double>(start_x), static_cast<double>(start_z), width, height, 0.025, 0.025, 0.25);
        std::vector<double> blend;
        blend_noise_.generate(blend, static_cast<double>(start_x), static_cast<double>(start_z), width, height, 0.25, 0.25, 0.5882352941176471);

        for (std::size_t index = 0; index < temperatures.size(); ++index) {
            const double blend_value = blend[index] * 1.1 + 0.5;
            double temperature = (temperatures[index] * 0.15 + 0.7) * 0.99 + blend_value * 0.01;
            temperature = 1.0 - (1.0 - temperature) * (1.0 - temperature);
            temperatures[index] = std::clamp(temperature, 0.0, 1.0);
        }
    }

private:
    BetaSimplexOctaveNoise temperature_noise_;
    BetaSimplexOctaveNoise humidity_noise_;
    BetaSimplexOctaveNoise blend_noise_;
};

struct ColorizerTables {
    std::array<std::uint32_t, 65536> grass{};
    std::array<std::uint32_t, 65536> foliage{};
    bool loaded = false;
};

std::filesystem::path colorizer_asset_path(const char* filename) {
    const std::filesystem::path direct = std::filesystem::current_path() / "runtime" / "assets" / "misc" / filename;
    if (std::filesystem::exists(direct)) {
        return direct;
    }
    return std::filesystem::current_path() / "standalone" / "runtime" / "assets" / "misc" / filename;
}

bool load_colorizer_table(const std::filesystem::path& path, std::array<std::uint32_t, 65536>& output) {
    std::string error_message;
    const GdiplusSession gdiplus_session;
    if (!gdiplus_session.valid()) {
        return false;
    }

    ImageData image;
    if (!load_png_rgba(path, image, error_message) || image.width != 256 || image.height != 256) {
        return false;
    }

    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 256; ++x) {
            const int source_y = 255 - y;
            const std::size_t pixel_index =
                (static_cast<std::size_t>(source_y) * 256U + static_cast<std::size_t>(x)) * 4U;
            output[static_cast<std::size_t>(y * 256 + x)] =
                (static_cast<std::uint32_t>(image.pixels_rgba[pixel_index + 0]) << 16U) |
                (static_cast<std::uint32_t>(image.pixels_rgba[pixel_index + 1]) << 8U) |
                static_cast<std::uint32_t>(image.pixels_rgba[pixel_index + 2]);
        }
    }

    return true;
}

const ColorizerTables& colorizer_tables() {
    static const ColorizerTables tables = [] {
        ColorizerTables loaded_tables;
        const bool grass_ok = load_colorizer_table(colorizer_asset_path("grasscolor.png"), loaded_tables.grass);
        const bool foliage_ok = load_colorizer_table(colorizer_asset_path("foliagecolor.png"), loaded_tables.foliage);
        loaded_tables.loaded = grass_ok && foliage_ok;
        if (!loaded_tables.loaded) {
            loaded_tables.grass.fill(0x7fb238U);
            loaded_tables.foliage.fill(0x48b518U);
        }
        return loaded_tables;
    }();
    return tables;
}

std::uint32_t grass_color(double temperature, double humidity) {
    const auto& tables = colorizer_tables();
    humidity *= temperature;
    const int x = std::clamp(static_cast<int>((1.0 - temperature) * 255.0), 0, 255);
    const int y = std::clamp(static_cast<int>((1.0 - humidity) * 255.0), 0, 255);
    return tables.grass[static_cast<std::size_t>((y << 8) | x)];
}

std::uint32_t foliage_color(double temperature, double humidity) {
    const auto& tables = colorizer_tables();
    humidity *= temperature;
    const int x = std::clamp(static_cast<int>((1.0 - temperature) * 255.0), 0, 255);
    const int y = std::clamp(static_cast<int>((1.0 - humidity) * 255.0), 0, 255);
    return tables.foliage[static_cast<std::size_t>((y << 8) | x)];
}

void unpack_rgb(std::uint32_t color, float& red, float& green, float& blue) {
    red = static_cast<float>((color >> 16U) & 255U) / 255.0f;
    green = static_cast<float>((color >> 8U) & 255U) / 255.0f;
    blue = static_cast<float>(color & 255U) / 255.0f;
}

void block_tint(
    std::uint8_t block_id,
    BlockFace face,
    float temperature,
    float humidity,
    float& red,
    float& green,
    float& blue) {
    red = 1.0f;
    green = 1.0f;
    blue = 1.0f;

    if (block_id == 2U && face == BlockFace::Up) {
        unpack_rgb(grass_color(temperature, humidity), red, green, blue);
        return;
    }

    if (block_id == 18U) {
        unpack_rgb(foliage_color(temperature, humidity), red, green, blue);
    }
}

constexpr std::array<int, 6> kFaceOffsetX{0, 0, 0, 0, -1, 1};
constexpr std::array<int, 6> kFaceOffsetY{-1, 1, 0, 0, 0, 0};
constexpr std::array<int, 6> kFaceOffsetZ{0, 0, -1, 1, 0, 0};

float face_shade(BlockFace face) {
    switch (face) {
    case BlockFace::Down:
        return 0.5f;
    case BlockFace::Up:
        return 1.0f;
    case BlockFace::North:
    case BlockFace::South:
        return 0.8f;
    case BlockFace::West:
    case BlockFace::East:
        return 0.6f;
    default:
        return 1.0f;
    }
}

bool hides_face_between(
    const BlockRegistry& block_registry,
    std::uint8_t current_block,
    std::uint8_t neighbor_block,
    bool fancy_graphics) {
    if (neighbor_block == 0) {
        return false;
    }

    if (neighbor_block == current_block) {
        if (current_block == 18U && fancy_graphics) {
            return false;
        }
        return true;
    }

    return block_registry.is_opaque_cube(neighbor_block);
}

void append_vertex(
    std::vector<WorldVertex>& vertices,
    float x,
    float y,
    float z,
    float u,
    float v,
    float red,
    float green,
    float blue) {
    vertices.push_back(WorldVertex{x, y, z, u, v, red, green, blue, 1.0f});
}

void append_face(
    std::vector<WorldVertex>& vertices,
    int world_x,
    int y,
    int world_z,
    BlockFace face,
    int texture_index,
    float tint_red,
    float tint_green,
    float tint_blue) {
    constexpr float kAtlasPixels = 256.0f;
    constexpr float kTilePixels = 16.0f;
    constexpr float kTileMaxPixel = 15.99f;

    const float pixel_x = static_cast<float>(texture_index % 16) * kTilePixels;
    const float pixel_y = static_cast<float>(texture_index / 16) * kTilePixels;
    const float u0 = pixel_x / kAtlasPixels;
    const float u1 = (pixel_x + kTileMaxPixel) / kAtlasPixels;
    const float v0 = 1.0f - pixel_y / kAtlasPixels;
    const float v1 = 1.0f - (pixel_y + kTileMaxPixel) / kAtlasPixels;
    const float x0 = static_cast<float>(world_x);
    const float x1 = static_cast<float>(world_x + 1);
    const float y0 = static_cast<float>(y);
    const float y1 = static_cast<float>(y + 1);
    const float z0 = static_cast<float>(world_z);
    const float z1 = static_cast<float>(world_z + 1);
    const float shade = face_shade(face);
    const float red = tint_red * shade;
    const float green = tint_green * shade;
    const float blue = tint_blue * shade;

    switch (face) {
    case BlockFace::Down:
        append_vertex(vertices, x0, y0, z0, u0, v0, red, green, blue);
        append_vertex(vertices, x1, y0, z0, u1, v0, red, green, blue);
        append_vertex(vertices, x1, y0, z1, u1, v1, red, green, blue);
        append_vertex(vertices, x0, y0, z1, u0, v1, red, green, blue);
        break;
    case BlockFace::Up:
        append_vertex(vertices, x0, y1, z1, u0, v1, red, green, blue);
        append_vertex(vertices, x1, y1, z1, u1, v1, red, green, blue);
        append_vertex(vertices, x1, y1, z0, u1, v0, red, green, blue);
        append_vertex(vertices, x0, y1, z0, u0, v0, red, green, blue);
        break;
    case BlockFace::North:
        append_vertex(vertices, x1, y0, z0, u1, v1, red, green, blue);
        append_vertex(vertices, x0, y0, z0, u0, v1, red, green, blue);
        append_vertex(vertices, x0, y1, z0, u0, v0, red, green, blue);
        append_vertex(vertices, x1, y1, z0, u1, v0, red, green, blue);
        break;
    case BlockFace::South:
        append_vertex(vertices, x0, y0, z1, u0, v1, red, green, blue);
        append_vertex(vertices, x1, y0, z1, u1, v1, red, green, blue);
        append_vertex(vertices, x1, y1, z1, u1, v0, red, green, blue);
        append_vertex(vertices, x0, y1, z1, u0, v0, red, green, blue);
        break;
    case BlockFace::West:
        append_vertex(vertices, x0, y0, z0, u1, v1, red, green, blue);
        append_vertex(vertices, x0, y0, z1, u0, v1, red, green, blue);
        append_vertex(vertices, x0, y1, z1, u0, v0, red, green, blue);
        append_vertex(vertices, x0, y1, z0, u1, v0, red, green, blue);
        break;
    case BlockFace::East:
        append_vertex(vertices, x1, y0, z1, u1, v1, red, green, blue);
        append_vertex(vertices, x1, y0, z0, u0, v1, red, green, blue);
        append_vertex(vertices, x1, y1, z0, u0, v0, red, green, blue);
        append_vertex(vertices, x1, y1, z1, u1, v0, red, green, blue);
        break;
    }
}

int floor_divide(int value, int divisor) {
    int quotient = value / divisor;
    int remainder = value % divisor;
    if (remainder != 0 && ((remainder < 0) != (divisor < 0))) {
        --quotient;
    }
    return quotient;
}

int positive_modulo(int value, int divisor) {
    int mod = value % divisor;
    if (mod < 0) {
        mod += divisor;
    }
    return mod;
}

std::int64_t chunk_key(int chunk_x, int chunk_z) {
    return (static_cast<std::int64_t>(chunk_x) << 32) |
           static_cast<std::uint32_t>(chunk_z);
}

void generate_density_field(
    std::vector<double>& density_field,
    const BetaOctaveNoise& min_limit_noise,
    const BetaOctaveNoise& max_limit_noise,
    const BetaOctaveNoise& main_noise,
    const BetaOctaveNoise& biome_height_noise,
    const BetaOctaveNoise& biome_scale_noise,
    const std::vector<double>& temperatures,
    const std::vector<double>& humidity,
    int start_x,
    int start_y,
    int start_z,
    int size_x,
    int size_y,
    int size_z) {
    density_field.resize(static_cast<std::size_t>(size_x) * static_cast<std::size_t>(size_y) * static_cast<std::size_t>(size_z));

    constexpr double kNoiseScaleX = 684.412;
    constexpr double kNoiseScaleZ = 684.412;
    std::vector<double> biome_height_values;
    std::vector<double> biome_scale_values;
    std::vector<double> main_noise_values;
    std::vector<double> min_limit_values;
    std::vector<double> max_limit_values;
    biome_height_noise.generate_surface_noise(biome_height_values, start_x, start_z, size_x, size_z, 1.121, 1.121);
    biome_scale_noise.generate_surface_noise(biome_scale_values, start_x, start_z, size_x, size_z, 200.0, 200.0);
    main_noise.generate_noise_octaves(
        main_noise_values,
        static_cast<double>(start_x),
        static_cast<double>(start_y),
        static_cast<double>(start_z),
        size_x,
        size_y,
        size_z,
        kNoiseScaleX / 80.0,
        kNoiseScaleZ / 160.0,
        kNoiseScaleX / 80.0);
    min_limit_noise.generate_noise_octaves(
        min_limit_values,
        static_cast<double>(start_x),
        static_cast<double>(start_y),
        static_cast<double>(start_z),
        size_x,
        size_y,
        size_z,
        kNoiseScaleX,
        kNoiseScaleZ,
        kNoiseScaleX);
    max_limit_noise.generate_noise_octaves(
        max_limit_values,
        static_cast<double>(start_x),
        static_cast<double>(start_y),
        static_cast<double>(start_z),
        size_x,
        size_y,
        size_z,
        kNoiseScaleX,
        kNoiseScaleZ,
        kNoiseScaleX);

    int density_index = 0;
    int biome_index = 0;
    const int biome_stride = 16 / size_x;
    for (int grid_x = 0; grid_x < size_x; ++grid_x) {
        const int biome_x = grid_x * biome_stride + biome_stride / 2;
        for (int grid_z = 0; grid_z < size_z; ++grid_z) {
            const int biome_z = grid_z * biome_stride + biome_stride / 2;
            const double temperature = temperatures[static_cast<std::size_t>(biome_x * 16 + biome_z)];
            const double wetness = humidity[static_cast<std::size_t>(biome_x * 16 + biome_z)] * temperature;
            double biome_factor = 1.0 - wetness;
            biome_factor *= biome_factor;
            biome_factor *= biome_factor;
            biome_factor = 1.0 - biome_factor;

            double height_scale = (biome_height_values[static_cast<std::size_t>(biome_index)] + 256.0) / 512.0;
            height_scale *= biome_factor;
            if (height_scale > 1.0) {
                height_scale = 1.0;
            }

            double depth = biome_scale_values[static_cast<std::size_t>(biome_index)] / 8000.0;
            if (depth < 0.0) {
                depth = -depth * 0.3;
            }

            depth = depth * 3.0 - 2.0;
            if (depth < 0.0) {
                depth /= 2.0;
                if (depth < -1.0) {
                    depth = -1.0;
                }

                depth /= 1.4;
                depth /= 2.0;
                height_scale = 0.0;
            } else {
                if (depth > 1.0) {
                    depth = 1.0;
                }

                depth /= 8.0;
            }

            if (height_scale < 0.0) {
                height_scale = 0.0;
            }

            height_scale += 0.5;
            depth = depth * static_cast<double>(size_y) / 16.0;
            const double height_bias = static_cast<double>(size_y) / 2.0 + depth * 4.0;
            ++biome_index;

            for (int grid_y = 0; grid_y < size_y; ++grid_y) {
                double density = 0.0;
                double height_delta = (static_cast<double>(grid_y) - height_bias) * 12.0 / height_scale;
                if (height_delta < 0.0) {
                    height_delta *= 4.0;
                }

                const double min_limit = min_limit_values[static_cast<std::size_t>(density_index)] / 512.0;
                const double max_limit = max_limit_values[static_cast<std::size_t>(density_index)] / 512.0;
                const double blend = (main_noise_values[static_cast<std::size_t>(density_index)] / 10.0 + 1.0) / 2.0;
                if (blend < 0.0) {
                    density = min_limit;
                } else if (blend > 1.0) {
                    density = max_limit;
                } else {
                    density = min_limit + (max_limit - min_limit) * blend;
                }

                density -= height_delta;
                if (grid_y > size_y - 4) {
                    const double fade = static_cast<double>(grid_y - (size_y - 4)) / 3.0;
                    density = density * (1.0 - fade) + -10.0 * fade;
                }

                density_field[static_cast<std::size_t>(density_index)] = density;
                ++density_index;
            }
        }
    }
}

void generate_chunk_terrain(
    int chunk_x,
    int chunk_z,
    Chunk& chunk,
    const BetaOctaveNoise& min_limit_noise,
    const BetaOctaveNoise& max_limit_noise,
    const BetaOctaveNoise& main_noise,
    const BetaOctaveNoise& biome_height_noise,
    const BetaOctaveNoise& biome_scale_noise,
    const std::vector<double>& temperatures,
    const std::vector<double>& humidity) {
    constexpr int kCellWidth = 4;
    constexpr int kCellHeight = 17;
    constexpr int kCellDepth = 5;
    std::vector<double> density_field;
    generate_density_field(
        density_field,
        min_limit_noise,
        max_limit_noise,
        main_noise,
        biome_height_noise,
        biome_scale_noise,
        temperatures,
        humidity,
        chunk_x * 4,
        0,
        chunk_z * 4,
        kCellWidth + 1,
        kCellHeight,
        kCellDepth);

    for (int cell_x = 0; cell_x < kCellWidth; ++cell_x) {
        for (int cell_z = 0; cell_z < kCellWidth; ++cell_z) {
            for (int cell_y = 0; cell_y < 16; ++cell_y) {
                const auto density_index = [cell_x, cell_z, cell_y](int offset_x, int offset_z, int offset_y) {
                    return static_cast<std::size_t>(((cell_x + offset_x) * kCellDepth + (cell_z + offset_z)) * kCellHeight + cell_y + offset_y);
                };

                double density000 = density_field[density_index(0, 0, 0)];
                double density001 = density_field[density_index(0, 1, 0)];
                double density100 = density_field[density_index(1, 0, 0)];
                double density101 = density_field[density_index(1, 1, 0)];
                const double density_step_000 = (density_field[density_index(0, 0, 1)] - density000) * 0.125;
                const double density_step_001 = (density_field[density_index(0, 1, 1)] - density001) * 0.125;
                const double density_step_100 = (density_field[density_index(1, 0, 1)] - density100) * 0.125;
                const double density_step_101 = (density_field[density_index(1, 1, 1)] - density101) * 0.125;

                for (int sub_y = 0; sub_y < 8; ++sub_y) {
                    double density_x0 = density000;
                    double density_x1 = density001;
                    const double density_step_x0 = (density100 - density000) * 0.25;
                    const double density_step_x1 = (density101 - density001) * 0.25;

                    for (int sub_x = 0; sub_x < 4; ++sub_x) {
                        const int local_x = cell_x * 4 + sub_x;
                        double density_z = density_x0;
                        const double density_step_z = (density_x1 - density_x0) * 0.25;

                        for (int sub_z = 0; sub_z < 4; ++sub_z) {
                            const int local_z = cell_z * 4 + sub_z;
                            const int y = cell_y * 8 + sub_y;
                            const double temperature = temperatures[static_cast<std::size_t>(local_x * 16 + local_z)];
                            std::uint8_t block_id = 0;
                            if (y < kSeaLevel) {
                                block_id = (temperature < 0.5 && y >= kSeaLevel - 1) ? 79U : 9U;
                            }

                            if (density_z > 0.0) {
                                block_id = 1U;
                            }

                            chunk.set_block_id(local_x, y, local_z, block_id);
                            density_z += density_step_z;
                        }

                        density_x0 += density_step_x0;
                        density_x1 += density_step_x1;
                    }

                    density000 += density_step_000;
                    density001 += density_step_001;
                    density100 += density_step_100;
                    density101 += density_step_101;
                }
            }
        }
    }
}

void replace_blocks_for_biome(
    int chunk_x,
    int chunk_z,
    Chunk& chunk,
    const BetaOctaveNoise& surface_noise,
    const BetaOctaveNoise& stone_noise,
    JavaRandom& random,
    const std::vector<const BetaBiomeDefinition*>& biomes) {
    constexpr double kNoiseScale = 1.0 / 32.0;
    std::vector<double> sand_noise;
    std::vector<double> gravel_noise;
    std::vector<double> stone_noise_values;
    surface_noise.generate_noise_octaves(
        sand_noise,
        static_cast<double>(chunk_x * 16),
        static_cast<double>(chunk_z * 16),
        0.0,
        16,
        16,
        1,
        kNoiseScale,
        kNoiseScale,
        1.0);
    surface_noise.generate_noise_octaves(
        gravel_noise,
        static_cast<double>(chunk_x * 16),
        109.0134,
        static_cast<double>(chunk_z * 16),
        16,
        1,
        16,
        kNoiseScale,
        1.0,
        kNoiseScale);
    stone_noise.generate_noise_octaves(
        stone_noise_values,
        static_cast<double>(chunk_x * 16),
        static_cast<double>(chunk_z * 16),
        0.0,
        16,
        16,
        1,
        kNoiseScale * 2.0,
        kNoiseScale * 2.0,
        kNoiseScale * 2.0);

    for (int local_x = 0; local_x < 16; ++local_x) {
        for (int local_z = 0; local_z < 16; ++local_z) {
            const std::size_t biome_index = static_cast<std::size_t>(local_x + local_z * 16);
            const BetaBiomeDefinition& biome = *biomes[biome_index];
            const bool use_sand = sand_noise[biome_index] + random.next_double() * 0.2 > 0.0;
            const bool use_gravel = gravel_noise[biome_index] + random.next_double() * 0.2 > 3.0;
            const int surface_depth = static_cast<int>(stone_noise_values[biome_index] / 3.0 + 3.0 + random.next_double() * 0.25);
            int remaining_filler = -1;
            std::uint8_t top_block = biome.top_block;
            std::uint8_t filler_block = biome.filler_block;

            for (int y = kChunkHeight - 1; y >= 0; --y) {
                if (y <= random.next_int(5)) {
                    chunk.set_block_id(local_x, y, local_z, 7U);
                    continue;
                }

                const std::uint8_t current_block = chunk.get_block_id(local_x, y, local_z);
                if (current_block == 0U) {
                    remaining_filler = -1;
                    continue;
                }

                if (current_block != 1U) {
                    continue;
                }

                if (remaining_filler == -1) {
                    if (surface_depth <= 0) {
                        top_block = 0U;
                        filler_block = 1U;
                    } else if (y >= kSeaLevel - 4 && y <= kSeaLevel + 1) {
                        top_block = biome.top_block;
                        filler_block = biome.filler_block;
                        if (use_gravel) {
                            top_block = 0U;
                            filler_block = 13U;
                        }

                        if (use_sand) {
                            top_block = 12U;
                            filler_block = 12U;
                        }
                    }

                    if (y < kSeaLevel && top_block == 0U) {
                        top_block = 9U;
                    }

                    remaining_filler = surface_depth;
                    chunk.set_block_id(local_x, y, local_z, y >= kSeaLevel - 1 ? top_block : filler_block);
                } else if (remaining_filler > 0) {
                    --remaining_filler;
                    chunk.set_block_id(local_x, y, local_z, filler_block);
                    if (remaining_filler == 0 && filler_block == 12U) {
                        remaining_filler = random.next_int(4);
                        filler_block = 24U;
                    }
                }
            }
        }
    }
}

bool generate_tree(DemoWorld& world, const BlockRegistry& block_registry, JavaRandom& random, int x, int y, int z) {
    const int height = random.next_int(3) + 4;
    bool clear = true;
    if (y < 1 || y + height + 1 > kChunkHeight) {
        return false;
    }

    for (int check_y = y; check_y <= y + 1 + height; ++check_y) {
        int radius = 1;
        if (check_y == y) {
            radius = 0;
        }

        if (check_y >= y + 1 + height - 2) {
            radius = 2;
        }

        for (int check_x = x - radius; check_x <= x + radius && clear; ++check_x) {
            for (int check_z = z - radius; check_z <= z + radius && clear; ++check_z) {
                if (check_y < 0 || check_y >= kChunkHeight) {
                    clear = false;
                    break;
                }

                const std::uint8_t block_id = world.get_block_id(check_x, check_y, check_z);
                if (block_id != 0U && block_id != 18U) {
                    clear = false;
                }
            }
        }
    }

    if (!clear) {
        return false;
    }

    const std::uint8_t ground_block = world.get_block_id(x, y - 1, z);
    if ((ground_block != 2U && ground_block != 3U) || y >= kChunkHeight - height - 1) {
        return false;
    }

    world.set_block_id(x, y - 1, z, 3U);
    for (int canopy_y = y - 3 + height; canopy_y <= y + height; ++canopy_y) {
        const int vertical_offset = canopy_y - (y + height);
        const int canopy_radius = 1 - vertical_offset / 2;
        for (int canopy_x = x - canopy_radius; canopy_x <= x + canopy_radius; ++canopy_x) {
            const int offset_x = canopy_x - x;
            for (int canopy_z = z - canopy_radius; canopy_z <= z + canopy_radius; ++canopy_z) {
                const int offset_z = canopy_z - z;
                const std::uint8_t existing = world.get_block_id(canopy_x, canopy_y, canopy_z);
                if ((std::abs(offset_x) != canopy_radius || std::abs(offset_z) != canopy_radius ||
                     (random.next_int(2) != 0 && vertical_offset != 0)) &&
                    !block_registry.is_opaque_cube(existing)) {
                    world.set_block_id(canopy_x, canopy_y, canopy_z, 18U);
                }
            }
        }
    }

    for (int trunk_y = 0; trunk_y < height; ++trunk_y) {
        const std::uint8_t existing = world.get_block_id(x, y + trunk_y, z);
        if (existing == 0U || existing == 18U) {
            world.set_block_id(x, y + trunk_y, z, 17U);
        }
    }

    return true;
}

int tree_count_for_biome(const BetaBiomeDefinition& biome, int base_x, int base_z, JavaRandom& random, const BetaOctaveNoise& mob_spawner_noise) {
    int tree_count = static_cast<int>((mob_spawner_noise.sample_2d(static_cast<double>(base_x) * 0.5, static_cast<double>(base_z) * 0.5) / 8.0 +
                                       random.next_double() * 4.0 + 4.0) /
                                      3.0);
    int bonus = 0;
    if (random.next_int(10) == 0) {
        ++bonus;
    }

    switch (biome.kind) {
    case BetaBiomeKind::Forest:
    case BetaBiomeKind::Rainforest:
        bonus += tree_count + 5;
        break;
    case BetaBiomeKind::SeasonalForest:
        bonus += tree_count + 2;
        break;
    case BetaBiomeKind::Taiga:
        bonus += tree_count + 5;
        break;
    case BetaBiomeKind::Desert:
    case BetaBiomeKind::Tundra:
    case BetaBiomeKind::Plains:
        bonus -= 20;
        break;
    default:
        break;
    }

    return bonus;
}

}  // namespace

std::uint8_t Chunk::get_block_id(int local_x, int y, int local_z) const {
    return blocks[block_index(local_x, y, local_z)];
}

void Chunk::set_block_id(int local_x, int y, int local_z, std::uint8_t block_id) {
    blocks[block_index(local_x, y, local_z)] = block_id;
}

void Chunk::generate_height_map(const BlockRegistry& block_registry) {
    int minimum_height = kChunkHeight - 1;

    for (int local_x = 0; local_x < kChunkWidth; ++local_x) {
        for (int local_z = 0; local_z < kChunkDepth; ++local_z) {
            int height = kChunkHeight - 1;
            for (int column_index = (local_x << 11) | (local_z << 7);
                 height > 0 && block_registry.light_opacity(blocks[static_cast<std::size_t>(column_index + height - 1)]) == 0;
                 --height) {
            }

            height_map[static_cast<std::size_t>((local_z << 4) | local_x)] = static_cast<std::uint8_t>(height);
            minimum_height = std::min(minimum_height, height);
        }
    }

    lowest_block_height = minimum_height;
}

int Chunk::get_height_value(int local_x, int local_z) const {
    return height_map[static_cast<std::size_t>((local_z << 4) | local_x)];
}

DemoWorld::DemoWorld(const BlockRegistry& block_registry, int chunk_radius, std::int64_t world_seed)
    : block_registry_(block_registry),
      chunk_radius_(std::clamp(chunk_radius, 1, 8)),
      world_seed_(world_seed) {}

void DemoWorld::rebuild() {
    chunks_.clear();
    chunk_lookup_.clear();
    chunks_.reserve(static_cast<std::size_t>((chunk_radius_ * 2 + 1) * (chunk_radius_ * 2 + 1)));

    JavaRandom terrain_random(world_seed_);
    BetaBiomeSource biome_source(world_seed_);
    BetaOctaveNoise min_limit_noise(terrain_random, 16);
    BetaOctaveNoise max_limit_noise(terrain_random, 16);
    BetaOctaveNoise main_noise(terrain_random, 8);
    BetaOctaveNoise surface_noise(terrain_random, 4);
    BetaOctaveNoise stone_noise(terrain_random, 4);
    BetaOctaveNoise biome_height_noise(terrain_random, 10);
    BetaOctaveNoise biome_scale_noise(terrain_random, 16);
    BetaOctaveNoise mob_spawner_noise(terrain_random, 8);

    for (int chunk_z = -chunk_radius_; chunk_z <= chunk_radius_; ++chunk_z) {
        for (int chunk_x = -chunk_radius_; chunk_x <= chunk_radius_; ++chunk_x) {
            Chunk chunk;
            chunk.x_position = chunk_x;
            chunk.z_position = chunk_z;

            std::vector<const BetaBiomeDefinition*> biomes;
            std::vector<double> temperatures;
            std::vector<double> humidity;
            biome_source.load_block_generator_data(
                biomes,
                temperatures,
                humidity,
                chunk_x * kChunkWidth,
                chunk_z * kChunkDepth,
                kChunkWidth,
                kChunkDepth);
            for (std::size_t index = 0; index < chunk.temperature_map.size(); ++index) {
                chunk.temperature_map[index] =
                    index < temperatures.size() ? static_cast<float>(temperatures[index]) : 0.5f;
                chunk.humidity_map[index] =
                    index < humidity.size() ? static_cast<float>(humidity[index]) : 0.5f;
            }

            JavaRandom chunk_random(static_cast<std::int64_t>(chunk_x) * 341873128712LL + static_cast<std::int64_t>(chunk_z) * 132897987541LL);
            generate_chunk_terrain(
                chunk_x,
                chunk_z,
                chunk,
                min_limit_noise,
                max_limit_noise,
                main_noise,
                biome_height_noise,
                biome_scale_noise,
                temperatures,
                humidity);
            replace_blocks_for_biome(chunk_x, chunk_z, chunk, surface_noise, stone_noise, chunk_random, biomes);

            chunk.generate_height_map(block_registry_);
            const std::size_t chunk_index = chunks_.size();
            chunks_.push_back(chunk);
            chunk_lookup_.emplace(chunk_key(chunk.x_position, chunk.z_position), chunk_index);
        }
    }

    JavaRandom population_seed_random(world_seed_);
    const std::int64_t x_seed = (population_seed_random.next_long() / 2LL) * 2LL + 1LL;
    const std::int64_t z_seed = (population_seed_random.next_long() / 2LL) * 2LL + 1LL;
    for (int chunk_z = -chunk_radius_; chunk_z <= chunk_radius_; ++chunk_z) {
        for (int chunk_x = -chunk_radius_; chunk_x <= chunk_radius_; ++chunk_x) {
            const int base_x = chunk_x * kChunkWidth;
            const int base_z = chunk_z * kChunkDepth;
            const BetaBiomeSample biome_sample = biome_source.sample(base_x + 16, base_z + 16);
            const BetaBiomeDefinition& biome =
                biome_sample.biome != nullptr ? *biome_sample.biome : biome_definition(BetaBiomeKind::Plains);
            JavaRandom populate_random((static_cast<std::int64_t>(chunk_x) * x_seed + static_cast<std::int64_t>(chunk_z) * z_seed) ^ world_seed_);
            const int tree_attempts = tree_count_for_biome(biome, base_x, base_z, populate_random, mob_spawner_noise);

            for (int attempt = 0; attempt < tree_attempts; ++attempt) {
                const int world_x = base_x + populate_random.next_int(kChunkWidth) + 8;
                const int world_z = base_z + populate_random.next_int(kChunkDepth) + 8;
                const int world_y = surface_height(world_x, world_z);
                generate_tree(*this, block_registry_, populate_random, world_x, world_y, world_z);
            }
        }
    }

    refresh_height_maps();
}

const std::vector<Chunk>& DemoWorld::chunks() const {
    return chunks_;
}

std::uint8_t DemoWorld::get_block_id(int world_x, int y, int world_z) const {
    if (y < 0 || y >= kChunkHeight) {
        return 0;
    }

    const int chunk_x = floor_divide(world_x, kChunkWidth);
    const int chunk_z = floor_divide(world_z, kChunkDepth);
    const Chunk* chunk = find_chunk(chunk_x, chunk_z);
    if (chunk == nullptr) {
        return 0;
    }

    const int local_x = positive_modulo(world_x, kChunkWidth);
    const int local_z = positive_modulo(world_z, kChunkDepth);
    return chunk->get_block_id(local_x, y, local_z);
}

int DemoWorld::surface_height(int world_x, int world_z) const {
    const int chunk_x = floor_divide(world_x, kChunkWidth);
    const int chunk_z = floor_divide(world_z, kChunkDepth);
    const Chunk* chunk = find_chunk(chunk_x, chunk_z);
    if (chunk == nullptr) {
        return 0;
    }

    const int local_x = positive_modulo(world_x, kChunkWidth);
    const int local_z = positive_modulo(world_z, kChunkDepth);
    return chunk->get_height_value(local_x, local_z);
}

void DemoWorld::refresh_height_maps() {
    for (Chunk& chunk : chunks_) {
        chunk.generate_height_map(block_registry_);
    }
}

WorldStats DemoWorld::stats() const {
    WorldStats world_stats;
    world_stats.chunk_count = static_cast<int>(chunks_.size());

    for (const Chunk& chunk : chunks_) {
        for (std::uint8_t block_id : chunk.blocks) {
            if (block_id != 0) {
                ++world_stats.non_air_blocks;
            }
        }

        for (std::uint8_t height_value : chunk.height_map) {
            world_stats.highest_block_y = std::max(world_stats.highest_block_y, static_cast<int>(height_value));
        }
    }

    return world_stats;
}

Chunk* DemoWorld::find_chunk(int chunk_x, int chunk_z) {
    const auto found = chunk_lookup_.find(chunk_key(chunk_x, chunk_z));
    if (found == chunk_lookup_.end()) {
        return nullptr;
    }
    return &chunks_[found->second];
}

const Chunk* DemoWorld::find_chunk(int chunk_x, int chunk_z) const {
    const auto found = chunk_lookup_.find(chunk_key(chunk_x, chunk_z));
    if (found == chunk_lookup_.end()) {
        return nullptr;
    }
    return &chunks_[found->second];
}

void DemoWorld::set_block_id(int world_x, int y, int world_z, std::uint8_t block_id) {
    if (y < 0 || y >= kChunkHeight) {
        return;
    }

    const int chunk_x = floor_divide(world_x, kChunkWidth);
    const int chunk_z = floor_divide(world_z, kChunkDepth);
    Chunk* chunk = find_chunk(chunk_x, chunk_z);
    if (chunk == nullptr) {
        return;
    }

    const int local_x = positive_modulo(world_x, kChunkWidth);
    const int local_z = positive_modulo(world_z, kChunkDepth);
    chunk->set_block_id(local_x, y, local_z, block_id);
}

std::vector<ChunkMesh> build_chunk_meshes(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    bool fancy_graphics) {
    std::vector<ChunkMesh> meshes;
    meshes.reserve(world.chunks().size());

    for (const Chunk& chunk : world.chunks()) {
        ChunkMesh mesh;
        mesh.chunk_x = chunk.x_position;
        mesh.chunk_z = chunk.z_position;
        mesh.center_x = static_cast<float>(chunk.x_position * kChunkWidth + kChunkWidth / 2);
        mesh.center_y = static_cast<float>(kChunkHeight / 2);
        mesh.center_z = static_cast<float>(chunk.z_position * kChunkDepth + kChunkDepth / 2);
        mesh.radius = std::sqrt(
            static_cast<float>(kChunkWidth * kChunkWidth + kChunkDepth * kChunkDepth + kChunkHeight * kChunkHeight)) *
            0.5f;
        mesh.opaque_vertices.reserve(12000);
        mesh.translucent_vertices.reserve(2048);

        const int base_x = chunk.x_position * kChunkWidth;
        const int base_z = chunk.z_position * kChunkDepth;

        for (int local_x = 0; local_x < kChunkWidth; ++local_x) {
            for (int local_z = 0; local_z < kChunkDepth; ++local_z) {
                const std::size_t climate_index = static_cast<std::size_t>((local_z << 4) | local_x);
                const float temperature = chunk.temperature_map[climate_index];
                const float humidity = chunk.humidity_map[climate_index];
                for (int y = 0; y < kChunkHeight; ++y) {
                    const std::uint8_t block_id = chunk.get_block_id(local_x, y, local_z);
                    if (!block_registry.has_geometry(block_id)) {
                        continue;
                    }

                    const int world_x = base_x + local_x;
                    const int world_z = base_z + local_z;
                    const bool snow_above = false;
                    auto& target_vertices =
                        block_registry.is_translucent_pass(block_id) ? mesh.translucent_vertices : mesh.opaque_vertices;

                    for (int face_index = 0; face_index < 6; ++face_index) {
                        const BlockFace face = static_cast<BlockFace>(face_index);
                        const std::uint8_t neighbor_block = world.get_block_id(
                            world_x + kFaceOffsetX[static_cast<std::size_t>(face_index)],
                            y + kFaceOffsetY[static_cast<std::size_t>(face_index)],
                            world_z + kFaceOffsetZ[static_cast<std::size_t>(face_index)]);
                        if (hides_face_between(block_registry, block_id, neighbor_block, fancy_graphics)) {
                            continue;
                        }

                        const int texture_index =
                            block_registry.texture_index_for_face(block_id, face, 0, fancy_graphics, snow_above);
                        float tint_red = 1.0f;
                        float tint_green = 1.0f;
                        float tint_blue = 1.0f;
                        block_tint(block_id, face, temperature, humidity, tint_red, tint_green, tint_blue);
                        append_face(target_vertices, world_x, y, world_z, face, texture_index, tint_red, tint_green, tint_blue);
                        if (block_registry.is_translucent_pass(block_id)) {
                            ++mesh.translucent_quad_count;
                        } else {
                            ++mesh.opaque_quad_count;
                        }

                        if (block_id == 2U && fancy_graphics && face != BlockFace::Up && face != BlockFace::Down && !snow_above) {
                            auto& overlay_vertices = mesh.opaque_vertices;
                            float overlay_red = 1.0f;
                            float overlay_green = 1.0f;
                            float overlay_blue = 1.0f;
                            unpack_rgb(grass_color(temperature, humidity), overlay_red, overlay_green, overlay_blue);
                            append_face(overlay_vertices, world_x, y, world_z, face, 38, overlay_red, overlay_green, overlay_blue);
                            ++mesh.opaque_quad_count;
                        }
                    }
                }
            }
        }

        meshes.push_back(std::move(mesh));
    }

    return meshes;
}

}  // namespace aicraft
