#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "beta_blocks.h"

namespace aicraft {

constexpr int kChunkWidth = 16;
constexpr int kChunkHeight = 128;
constexpr int kChunkDepth = 16;
constexpr int kSeaLevel = 64;
constexpr std::size_t kBlocksPerChunk = static_cast<std::size_t>(kChunkWidth) * kChunkDepth * kChunkHeight;

struct Chunk {
    int x_position = 0;
    int z_position = 0;
    std::array<std::uint8_t, kBlocksPerChunk> blocks{};
    std::array<std::uint8_t, 256> height_map{};
    std::array<float, 256> temperature_map{};
    std::array<float, 256> humidity_map{};
    int lowest_block_height = kChunkHeight - 1;

    static constexpr std::size_t block_index(int local_x, int y, int local_z) {
        return static_cast<std::size_t>((local_x << 11) | (local_z << 7) | y);
    }

    std::uint8_t get_block_id(int local_x, int y, int local_z) const;
    void set_block_id(int local_x, int y, int local_z, std::uint8_t block_id);
    void generate_height_map(const BlockRegistry& block_registry);
    int get_height_value(int local_x, int local_z) const;
};

struct WorldStats {
    int chunk_count = 0;
    int non_air_blocks = 0;
    int highest_block_y = 0;
};

struct WorldVertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct ChunkMesh {
    int chunk_x = 0;
    int chunk_z = 0;
    float center_x = 0.0f;
    float center_y = 0.0f;
    float center_z = 0.0f;
    float radius = 0.0f;
    int opaque_quad_count = 0;
    int translucent_quad_count = 0;
    std::vector<WorldVertex> opaque_vertices;
    std::vector<WorldVertex> translucent_vertices;
};

class DemoWorld {
public:
    DemoWorld(const BlockRegistry& block_registry, int chunk_radius, std::int64_t world_seed);

    void rebuild();

    const std::vector<Chunk>& chunks() const;
    std::uint8_t get_block_id(int world_x, int y, int world_z) const;
    void set_block_id(int world_x, int y, int world_z, std::uint8_t block_id);
    int surface_height(int world_x, int world_z) const;
    void refresh_height_maps();
    WorldStats stats() const;

private:
    Chunk* find_chunk(int chunk_x, int chunk_z);
    const Chunk* find_chunk(int chunk_x, int chunk_z) const;

    const BlockRegistry& block_registry_;
    int chunk_radius_ = 1;
    std::int64_t world_seed_ = 0;
    std::vector<Chunk> chunks_;
    std::unordered_map<std::int64_t, std::size_t> chunk_lookup_;
};

std::vector<ChunkMesh> build_chunk_meshes(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    bool fancy_graphics);

}  // namespace aicraft
