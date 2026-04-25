#include "beta_blocks.h"

namespace aicraft {

BlockRegistry::BlockRegistry() {
    for (std::size_t index = 0; index < blocks_.size(); ++index) {
        blocks_[index].id = static_cast<std::uint8_t>(index);
    }

    define_block(1, "stone", MaterialKind::Rock, 1, true, true, true, true, false, 255, 0, 1.5f, 0.6f, false, 4);
    define_block(2, "grass", MaterialKind::Grass, 3, true, true, true, true, false, 255, 0, 0.6f, 0.6f, true, 3);
    define_block(3, "dirt", MaterialKind::Ground, 2, true, true, true, true, false, 255, 0, 0.5f, 0.6f, true, 3);
    define_block(4, "cobblestone", MaterialKind::Rock, 16, true, true, true, true, false, 255, 0, 2.0f, 0.6f, false, 4);
    define_block(5, "planks", MaterialKind::Wood, 4, true, true, true, true, false, 255, 0, 2.0f, 0.6f, true, 5);
    define_block(7, "bedrock", MaterialKind::Rock, 17, true, true, true, true, false, 255, 0, -1.0f, 0.6f, false, 0);
    define_block(9, "water", MaterialKind::Water, 205, false, false, false, false, true, 3, 0, 100.0f, 0.8f, false, 0);
    define_block(12, "sand", MaterialKind::Sand, 18, true, true, true, true, false, 255, 0, 0.5f, 0.6f, true, 12);
    define_block(13, "gravel", MaterialKind::Ground, 19, true, true, true, true, false, 255, 0, 0.6f, 0.6f, true, 13);
    define_block(17, "log", MaterialKind::Wood, 20, true, true, true, true, false, 255, 0, 2.0f, 0.6f, true, 17);
    define_block(18, "leaves", MaterialKind::Leaves, 52, false, true, true, true, true, 1, 0, 0.2f, 0.6f, true, 18);
    define_block(20, "glass", MaterialKind::Glass, 49, false, true, true, true, true, 0, 0, 0.3f, 0.6f, false, 20);
    define_block(24, "sandstone", MaterialKind::Rock, 192, true, true, true, true, false, 255, 0, 0.8f, 0.6f, false, 24);
    define_block(79, "ice", MaterialKind::Ice, 67, false, true, true, true, true, 3, 0, 0.5f, 0.98f, false, 79);
}

const BlockDefinition& BlockRegistry::block_by_id(std::uint8_t block_id) const {
    return blocks_[block_id];
}

bool BlockRegistry::is_opaque_cube(std::uint8_t block_id) const {
    return blocks_[block_id].opaque_cube;
}

bool BlockRegistry::has_geometry(std::uint8_t block_id) const {
    return blocks_[block_id].has_geometry;
}

bool BlockRegistry::is_translucent_pass(std::uint8_t block_id) const {
    return blocks_[block_id].translucent_pass;
}

std::uint8_t BlockRegistry::light_opacity(std::uint8_t block_id) const {
    return blocks_[block_id].light_opacity;
}

float BlockRegistry::hardness(std::uint8_t block_id) const {
    return blocks_[block_id].hardness;
}

float BlockRegistry::slipperiness(std::uint8_t block_id) const {
    return blocks_[block_id].slipperiness;
}

bool BlockRegistry::harvestable_by_hand(std::uint8_t block_id) const {
    return blocks_[block_id].harvestable_by_hand;
}

std::uint8_t BlockRegistry::drop_block_id(std::uint8_t block_id) const {
    return blocks_[block_id].drop_block_id;
}

int BlockRegistry::texture_index_for_face(
    std::uint8_t block_id,
    BlockFace face,
    std::uint8_t metadata,
    bool fancy_graphics,
    bool snow_above) const {
    switch (block_id) {
    case 2:
        if (face == BlockFace::Up) {
            return 0;
        }
        if (face == BlockFace::Down) {
            return 2;
        }
        return snow_above ? 68 : 3;
    case 9:
        return (face == BlockFace::Up || face == BlockFace::Down) ? 205 : 206;
    case 17:
        if (face == BlockFace::Up || face == BlockFace::Down) {
            return 21;
        }
        if (metadata == 1) {
            return 116;
        }
        if (metadata == 2) {
            return 117;
        }
        return 20;
    case 18: {
        const int base_texture = fancy_graphics ? 52 : 53;
        return (metadata & 3U) == 1U ? base_texture + 80 : base_texture;
    }
    case 24:
        if (face == BlockFace::Up) {
            return 176;
        }
        if (face == BlockFace::Down) {
            return 208;
        }
        return 192;
    default:
        return blocks_[block_id].default_texture;
    }
}

void BlockRegistry::define_block(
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
    std::uint8_t drop_block_id) {
    BlockDefinition& block = blocks_[block_id];
    block.id = block_id;
    block.name = name;
    block.material = material;
    block.default_texture = default_texture;
    block.opaque_cube = opaque_cube;
    block.render_as_normal_block = render_as_normal_block;
    block.collidable = collidable;
    block.solid = solid;
    block.has_geometry = true;
    block.translucent_pass = translucent_pass;
    block.light_opacity = light_opacity;
    block.light_value = light_value;
    block.hardness = hardness;
    block.slipperiness = slipperiness;
    block.harvestable_by_hand = harvestable_by_hand;
    block.drop_block_id = drop_block_id;
}

}  // namespace aicraft
