#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace aicraft {

struct WorldManifest {
    std::string folder_name;
    std::string display_name;
    std::int64_t seed = 0;
    std::string created_utc;
    std::string last_played_utc;
};

std::vector<WorldManifest> load_world_manifests(const std::filesystem::path& worlds_root);
bool create_world_manifest(
    const std::filesystem::path& worlds_root,
    const std::string& display_name,
    std::int64_t seed,
    WorldManifest& manifest,
    std::string& error_message);
bool touch_world_manifest(
    const std::filesystem::path& worlds_root,
    const WorldManifest& manifest,
    std::string& error_message);
bool delete_world_manifest(
    const std::filesystem::path& worlds_root,
    const WorldManifest& manifest,
    std::string& error_message);
std::int64_t generate_default_world_seed();

}  // namespace aicraft
