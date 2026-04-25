#include "world_store.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>

namespace aicraft {
namespace {

std::string utc_now_string() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t now_time = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
    gmtime_s(&utc_tm, &now_time);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc_tm);
    return std::string(buffer);
}

std::filesystem::path manifest_path_for(
    const std::filesystem::path& worlds_root,
    const WorldManifest& manifest) {
    return worlds_root / manifest.folder_name / "world.json";
}

std::string serialize_manifest(const WorldManifest& manifest) {
    std::ostringstream output;
    output << "{\n"
           << "  \"folder_name\": \"" << manifest.folder_name << "\",\n"
           << "  \"display_name\": \"" << manifest.display_name << "\",\n"
           << "  \"seed\": " << manifest.seed << ",\n"
           << "  \"created_utc\": \"" << manifest.created_utc << "\",\n"
           << "  \"last_played_utc\": \"" << manifest.last_played_utc << "\"\n"
           << "}\n";
    return output.str();
}

bool write_manifest_file(const std::filesystem::path& manifest_path, const WorldManifest& manifest) {
    std::error_code error_code;
    std::filesystem::create_directories(manifest_path.parent_path(), error_code);
    std::ofstream output(manifest_path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return false;
    }
    output << serialize_manifest(manifest);
    return output.good();
}

std::optional<std::string> extract_string(std::string_view json, std::string_view key) {
    const std::string marker = "\"" + std::string(key) + "\"";
    const std::size_t marker_pos = json.find(marker);
    if (marker_pos == std::string_view::npos) {
        return std::nullopt;
    }

    const std::size_t colon_pos = json.find(':', marker_pos + marker.size());
    if (colon_pos == std::string_view::npos) {
        return std::nullopt;
    }

    std::size_t quote_pos = json.find('"', colon_pos + 1);
    if (quote_pos == std::string_view::npos) {
        return std::nullopt;
    }
    ++quote_pos;
    const std::size_t end_quote = json.find('"', quote_pos);
    if (end_quote == std::string_view::npos) {
        return std::nullopt;
    }
    return std::string(json.substr(quote_pos, end_quote - quote_pos));
}

std::optional<std::int64_t> extract_int64(std::string_view json, std::string_view key) {
    const std::string marker = "\"" + std::string(key) + "\"";
    const std::size_t marker_pos = json.find(marker);
    if (marker_pos == std::string_view::npos) {
        return std::nullopt;
    }

    const std::size_t colon_pos = json.find(':', marker_pos + marker.size());
    if (colon_pos == std::string_view::npos) {
        return std::nullopt;
    }

    std::size_t value_pos = colon_pos + 1;
    while (value_pos < json.size() && std::isspace(static_cast<unsigned char>(json[value_pos])) != 0) {
        ++value_pos;
    }
    std::size_t end_pos = value_pos;
    if (value_pos < json.size() && json[value_pos] == '-') {
        ++end_pos;
    }
    while (end_pos < json.size() && std::isdigit(static_cast<unsigned char>(json[end_pos])) != 0) {
        ++end_pos;
    }

    try {
        return std::stoll(std::string(json.substr(value_pos, end_pos - value_pos)));
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<WorldManifest> parse_manifest_file(const std::filesystem::path& manifest_path) {
    std::ifstream input(manifest_path, std::ios::binary);
    if (!input) {
        return std::nullopt;
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    const std::string json = buffer.str();

    const auto folder_name = extract_string(json, "folder_name");
    const auto display_name = extract_string(json, "display_name");
    const auto seed = extract_int64(json, "seed");
    const auto created_utc = extract_string(json, "created_utc");
    const auto last_played_utc = extract_string(json, "last_played_utc");

    if (!folder_name.has_value() || !display_name.has_value() || !seed.has_value()) {
        return std::nullopt;
    }

    WorldManifest manifest;
    manifest.folder_name = *folder_name;
    manifest.display_name = *display_name;
    manifest.seed = *seed;
    manifest.created_utc = created_utc.value_or({});
    manifest.last_played_utc = last_played_utc.value_or(manifest.created_utc);
    return manifest;
}

std::string next_folder_name(const std::filesystem::path& worlds_root) {
    for (int index = 1; index < 10000; ++index) {
        std::ostringstream name;
        name << "world_" << index;
        if (!std::filesystem::exists(worlds_root / name.str())) {
            return name.str();
        }
    }
    return "world_overflow";
}

}  // namespace

std::vector<WorldManifest> load_world_manifests(const std::filesystem::path& worlds_root) {
    std::vector<WorldManifest> manifests;
    if (!std::filesystem::exists(worlds_root)) {
        return manifests;
    }

    for (const auto& entry : std::filesystem::directory_iterator(worlds_root)) {
        if (!entry.is_directory()) {
            continue;
        }

        const std::filesystem::path manifest_path = entry.path() / "world.json";
        const auto manifest = parse_manifest_file(manifest_path);
        if (manifest.has_value()) {
            manifests.push_back(*manifest);
        }
    }

    std::sort(
        manifests.begin(),
        manifests.end(),
        [](const WorldManifest& left, const WorldManifest& right) {
            if (left.last_played_utc != right.last_played_utc) {
                return left.last_played_utc > right.last_played_utc;
            }
            if (left.created_utc != right.created_utc) {
                return left.created_utc > right.created_utc;
            }
            return left.display_name < right.display_name;
        });

    return manifests;
}

bool create_world_manifest(
    const std::filesystem::path& worlds_root,
    const std::string& display_name,
    std::int64_t seed,
    WorldManifest& manifest,
    std::string& error_message) {
    error_message.clear();

    manifest.folder_name = next_folder_name(worlds_root);
    manifest.display_name = display_name;
    manifest.seed = seed;
    manifest.created_utc = utc_now_string();
    manifest.last_played_utc = manifest.created_utc;

    if (!write_manifest_file(manifest_path_for(worlds_root, manifest), manifest)) {
        error_message = "Failed to write world manifest.";
        return false;
    }
    return true;
}

bool touch_world_manifest(
    const std::filesystem::path& worlds_root,
    const WorldManifest& manifest,
    std::string& error_message) {
    error_message.clear();
    WorldManifest updated = manifest;
    updated.last_played_utc = utc_now_string();
    if (!write_manifest_file(manifest_path_for(worlds_root, updated), updated)) {
        error_message = "Failed to update world manifest.";
        return false;
    }
    return true;
}

bool delete_world_manifest(
    const std::filesystem::path& worlds_root,
    const WorldManifest& manifest,
    std::string& error_message) {
    error_message.clear();
    std::error_code error_code;
    const auto removed = std::filesystem::remove_all(worlds_root / manifest.folder_name, error_code);
    if (error_code) {
        error_message = "Failed to delete world directory.";
        return false;
    }
    return removed > 0;
}

std::int64_t generate_default_world_seed() {
    const auto now = std::chrono::system_clock::now().time_since_epoch().count();
    return static_cast<std::int64_t>(now);
}

}  // namespace aicraft
