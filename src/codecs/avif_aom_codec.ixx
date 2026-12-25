module;
#include "../compat/stdlib_compat.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

export module awj.avif_aom_codec;

import awj.codec;
import awj.animation;
import awj.config;
import awj.image;
import awj.large_image_plan;
import awj.resource_planner;

export namespace awj {

namespace avif_aom_detail {
awj::compat::expected<void, std::string> validate_aom_params(const AppConfig& config);
// Internal C++ budget policy, shared by the codec and its focused checks.
int codec_thread_count(int requested_threads) noexcept;
std::uint64_t sequence_decode_fixed_bytes(int decode_threads, bool has_alpha) noexcept;
int grid_tile_prepare_thread_count(std::size_t tile_count, const ResourcePlan& resources) noexcept;
}  // namespace avif_aom_detail

bool avif_libavif_encoder_available(AvifEncoderMode mode);
bool avif_dav1d_decoder_available() noexcept;

std::vector<AvifEncoderCapability> avif_encoder_capabilities_for_current_build();

awj::compat::expected<AvifEncoderSelection, std::string> select_avif_encoder_for_current_build(
    const AvifEncoderSelectionRequest& request);

awj::compat::expected<NativeEncodeResult, std::string> encode_with_current_settings(
    const ImageBuffer& image,
    const NativeEncodeSettings& settings,
    awj::compat::stop_token stop_token = {});

std::unique_ptr<ImageDecoder> make_avif_image_decoder(int decode_threads);
awj::compat::expected<ImageDimensions, std::string> probe_avif_memory_dimensions(std::span<const std::byte> bytes);
awj::compat::expected<bool, std::string> avif_has_sequence(const std::filesystem::path& path);
awj::compat::expected<std::unique_ptr<AnimationReader>, std::string> open_avif_animation(
    const std::filesystem::path& path, std::uint64_t budget, awj::compat::stop_token stop,
    int decode_threads = 1, std::uint64_t* required_bytes = nullptr);
awj::compat::expected<std::unique_ptr<AnimationReader>, std::string> open_avif_animation(
    std::span<const std::byte> bytes, std::uint64_t budget, awj::compat::stop_token stop,
    int decode_threads, std::uint64_t* required_bytes);
awj::compat::expected<NativeEncodeResult, std::string> encode_avif_animation(
    AnimationReader& reader, const NativeEncodeSettings& settings,
    awj::compat::stop_token stop_token = {});
awj::compat::expected<ImageBuffer, std::string> parse_avif_container_info(const std::filesystem::path& path);
std::unique_ptr<ImageEncoder> make_avif_image_encoder(AvifEncoderMode mode);

}  // namespace awj
