#pragma once

#include <array>
#include <cstdint>

namespace aicraft {

enum class MaterialKind : std::uint8_t {
    Air,
    Grass,
    Ground,
    Wood,
    Rock,
    Water,
    Leaves,
    Sand,
    Glass,
    Ice
};

enum class BlockFace : int {
    Down = 0,
    Up = 1,
    North = 2,
    South = 3,
    West = 4,
    East = 5
};

struct BlockDefinition {
    std::uint8_t id = 0;
    const char* name = "air";
    MaterialKind material = MaterialKind::Air;
    int default_texture = 0;
    bool opaque_cube = false;
    bool render_as_normal_block = false;
    bool collidable = false;
    bool solid = false;
    bool has_geometry = false;
    bool translucent_pass = false;
    std::uint8_t light_opacity = 0;
    std::uint8_t light_value = 0;
    float hardness = 0.0f;
    float slipperiness = 0.6f;
    bool harvestable_by_hand = true;
    std::uint8_t drop_block_id = 0;
};

class BlockRegistry {
public:
    BlockRegistry();

    const BlockDefinition& block_by_id(std::uint8_t block_id) const;
    bool is_opaque_cube(std::uint8_t block_id) const;
    bool has_geometry(std::uint8_t block_id) const;
    bool is_translucent_pass(std::uint8_t block_id) const;
    std::uint8_t light_opacity(std::uint8_t block_id) const;
    float hardness(std::uint8_t block_id) const;
    float slipperiness(std::uint8_t block_id) const;
    bool harvestable_by_hand(std::uint8_t block_id) const;
    std::uint8_t drop_block_id(std::uint8_t block_id) const;

    int texture_index_for_face(
        std::uint8_t block_id,
        BlockFace face,
        std::uint8_t metadata,
        bool fancy_graphics,
        bool snow_above) const;

private:
    void define_block(
        std::uint8_t block_id,
        const char* name,
        MaterialKind material,
        int default_texture,
        bool opaque_cube,
        bool render_as_normal_block,
        bool collidable,
        bool solid,
        bool translucent_pass,
        std::uint8_t light_opacity,
        std::uint8_t light_value,
        float hardness,
        float slipperiness,
        bool harvestable_by_hand,
        std::uint8_t drop_block_id);

    std::array<BlockDefinition, 256> blocks_{};
};

}  // namespace aicraft
