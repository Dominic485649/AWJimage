#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif
#include "awj/awj.h"
#include <jxl/decode.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <cstring>
#include <memory>
#include <span>
#include <vector>
import awj.encoding_defaults;
import awj.image;
import awj.codec;
import awj.hdr_tonemap;
import awj.avif_aom_codec;
import awj.png_codec;
import awj.webp_codec;
import awj.jxl_codec;
import awj.jpegli_codec;

#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "第 %d 行内存编码测试失败: %s; %s\n", __LINE__, #value, awj_last_error()); return 1; } } while (false)
std::unique_ptr<awj::ImageDecoder> decoder(uint32_t codec) {
  switch (codec) {
    case AWJ_CODEC_PNG: return std::make_unique<awj::PngImageDecoder>();
    case AWJ_CODEC_WEBP: return std::make_unique<awj::WebPImageDecoder>();
    case AWJ_CODEC_JXL: return std::make_unique<awj::JXLImageDecoder>();
    case AWJ_CODEC_AVIF: return awj::make_avif_image_decoder(1);
    default: return std::make_unique<awj::JpegliImageDecoder>();
  }
}
void color(awj_frame_desc& desc) {
  desc.color.primaries = 1; desc.color.transfer = 13; desc.color.matrix = 0; desc.color.range = 1;
}
int main() {
  CHECK(awj_capabilities() & AWJ_CAP_NATIVE_CODECS);
  awj_context* context{}; CHECK(awj_context_create(nullptr, &context) == AWJ_OK);
  constexpr uint32_t width = 8, height = 6, stride = 40;
  constexpr size_t size = (height - 1) * stride + width * 4;
#ifdef _WIN32
  constexpr size_t page = 4096;
  auto* pixels = static_cast<uint8_t*>(VirtualAlloc(nullptr, page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)); CHECK(pixels);
#else
  const auto page_size = ::sysconf(_SC_PAGESIZE); CHECK(page_size >= static_cast<long>(size));
  const auto page = static_cast<size_t>(page_size);
  auto* pixels = static_cast<uint8_t*>(::mmap(nullptr, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  CHECK(pixels != MAP_FAILED);
#endif
  std::array<uint8_t, size> original{};
  for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x) {
    auto* pixel = original.data() + y * stride + x * 4;
    pixel[0] = static_cast<uint8_t>(x * 29); pixel[1] = static_cast<uint8_t>(y * 41);
    pixel[2] = static_cast<uint8_t>(x * 7 + y * 13); pixel[3] = static_cast<uint8_t>(128 + x * 11);
  }
  std::memcpy(pixels, original.data(), size);
#ifdef _WIN32
  DWORD protection{}; CHECK(VirtualProtect(pixels, page, PAGE_READONLY, &protection));
#else
  CHECK(::mprotect(pixels, page, PROT_READ) == 0);
#endif
  awj_frame_desc desc; awj_frame_desc_init(&desc); desc.width = width; desc.height = height; color(desc);
  desc.color.alpha = AWJ_ALPHA_STRAIGHT; desc.planes[0] = {pixels, size, 0, stride};
  awj_frame* frame{}; CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
  awj_encode_options options; awj_encode_options_init(&options); options.speed = 9;
  awj_result* result{};
  {
    const awj::encoding_defaults::ScopedMemoryPolicy unrelated_full{
        awj::encoding_defaults::MemoryPolicy{UINT64_MAX, true, true}};
    awj_context_options explicit_limits;
    awj_context_options_init(&explicit_limits);
    explicit_limits.max_frame_bytes = 1;
    explicit_limits.memory_budget_bytes = 512;
    awj_context* bounded{};
    CHECK(awj_context_create(&explicit_limits, &bounded) == AWJ_OK);
    CHECK(awj_frame_validate(bounded, &desc) == AWJ_LIMIT_EXCEEDED);
    awj_context_destroy(bounded);
    explicit_limits.max_frame_bytes = 512;
    CHECK(awj_context_create(&explicit_limits, &bounded) == AWJ_OK);
    awj_frame* bounded_frame{};
    CHECK(awj_frame_create(bounded, &desc, nullptr, &bounded_frame) == AWJ_OK);
    auto bounded_options = options;
    bounded_options.codec = AWJ_CODEC_PNG;
    CHECK(awj_encode(bounded, bounded_frame, &bounded_options, &result) == AWJ_BUSY && !result);
    awj_frame_release(bounded_frame);
    awj_context_destroy(bounded);
    CHECK(awj::encoding_defaults::memory_limits_unlocked());
  }
  for (uint32_t codec : {AWJ_CODEC_PNG, AWJ_CODEC_WEBP, AWJ_CODEC_JXL, AWJ_CODEC_JPG, AWJ_CODEC_AVIF}) {
    options.codec = codec; options.quality = codec == AWJ_CODEC_JPG ? 90 : 100;
    options.lossless = codec == AWJ_CODEC_PNG || codec == AWJ_CODEC_WEBP || codec == AWJ_CODEC_JXL;
    options.copy_policy = AWJ_COPY_ALLOW_REQUIRED;
    {
      const awj::encoding_defaults::MemoryPolicy unrelated{1, false, false};
      const awj::encoding_defaults::ScopedMemoryPolicy ambient{unrelated};
      CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK && result);
      CHECK(awj::encoding_defaults::current_memory_policy() == unrelated);
    }
    CHECK(awj_result_size(result) > 0 && awj_result_data(result));
    auto decoded = decoder(codec)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)), static_cast<size_t>(awj_result_size(result))}, "memory-sdk");
    if (!decoded) std::fprintf(stderr, "codec %u 回读失败：%s\n", codec, decoded.error().c_str());
    CHECK(decoded && decoded->image.width == width && decoded->image.height == height);
    CHECK(!decoded->gain_map_alternative && (!decoded->image.source_info || !decoded->image.source_info->source_has_gain_map));
    if (codec == AWJ_CODEC_PNG || codec == AWJ_CODEC_WEBP) {
      CHECK(decoded->image.bit_depth == 8);
      const auto& plane = decoded->image.planes[0];
      for (uint32_t y = 0; y < height; ++y)
        CHECK(std::memcmp(plane.read_bytes().data() + y * plane.stride, pixels + y * stride, width * 4) == 0);
    }
    awj_diagnostics diagnostics{sizeof(diagnostics), AWJ_ABI_VERSION};
    CHECK(awj_result_diagnostics(result, &diagnostics) == AWJ_OK && diagnostics.encoder_internal_copies_known == 0 && diagnostics.conversion_bytes_known == 0);
    CHECK(diagnostics.input_copy_bytes == (codec == AWJ_CODEC_JXL ? width * height * 4 : 0));
    CHECK(std::memcmp(pixels, original.data(), size) == 0);
    awj_result_release(result);
  }
  {
    const auto caps = AWJ_CAP_CONVERSION_OPTIONS | AWJ_CAP_FILE_PIPELINE | AWJ_CAP_JPEG_INPUT;
    CHECK((awj_capabilities() & caps) == caps);
    awj_conversion_options conversion;
    awj_conversion_options_init(&conversion);
    const auto set = [&](const auto& args) {
      conversion.argc = static_cast<uint32_t>(std::size(args));
      conversion.argv = args;
    };
    const char* invalid[] = {"-f", "jpg", "--jpg-progressive", "2", "--no-huffman"};
    set(invalid);
    CHECK(awj_validate_conversion(context, &conversion) == AWJ_INVALID_ARGUMENT);
    CHECK(awj_encode_ex(context, frame, &conversion, &result) == AWJ_INVALID_ARGUMENT && !result);
    const char* path[] = {"--preset-file", "do-not-read.jsonc"};
    set(path);
    CHECK(awj_validate_conversion(context, &conversion) == AWJ_INVALID_ARGUMENT);
    const char* png[] = {"-f", "png", "--resize", "fixed", "--width", "16", "--height", "10",
                         "-d", "16", "--alpha", "off"};
    set(png);
    CHECK(awj_validate_conversion(context, &conversion) == AWJ_OK);
    conversion.max_output_bytes = 1;
    CHECK(awj_encode_ex(context, frame, &conversion, &result) == AWJ_LIMIT_EXCEEDED && !result);
    conversion.max_output_bytes = 0;
    CHECK(awj_encode_ex(context, frame, &conversion, &result) == AWJ_OK);
    auto image = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)),
        static_cast<size_t>(awj_result_size(result))}, "resize");
    CHECK(image && image->image.width == 16 && image->image.height == 10 && image->image.bit_depth == 16);
    awj_result_release(result);
    const char* jpg[] = {"-f", "jpgli", "-q", "90", "--color", "yuv", "--chroma", "444",
                         "--jpg-progressive", "0", "--no-huffman", "--gainmap", "off"};
    set(jpg);
    awj_result* original_jpeg{};
    CHECK(awj_encode_ex(context, frame, &conversion, &original_jpeg) == AWJ_OK);
    const auto* bytes = awj_result_data(original_jpeg);
    const auto length = static_cast<size_t>(awj_result_size(original_jpeg));
    CHECK(length > 4 && bytes[0] == 0xff && bytes[1] == 0xd8);
    const char* jxl[] = {"-f", "jxl", "-d", "8", "--keep-metadata", "--jpeg-lossless"};
    set(jxl);
    std::vector<uint8_t> motion(bytes, bytes + length);
    motion.insert(motion.end(), {0,0,0,12,'f','t','y','p','i','s','o','m'});
    conversion.flags = AWJ_CONVERT_STILL_ONLY;
    CHECK(awj_transcode_image_ex(context, AWJ_INPUT_JPEG, motion.data(), motion.size(), 1, &conversion, &result) == AWJ_OK);
    CHECK(awj_result_flags(result) & AWJ_RESULT_JPEG_RECONSTRUCTION);
    std::unique_ptr<JxlDecoder, decltype(&JxlDecoderDestroy)> verify{JxlDecoderCreate(nullptr), JxlDecoderDestroy};
    CHECK(verify && JxlDecoderSubscribeEvents(verify.get(), JXL_DEC_JPEG_RECONSTRUCTION | JXL_DEC_FULL_IMAGE) == JXL_DEC_SUCCESS);
    CHECK(JxlDecoderSetInput(verify.get(), awj_result_data(result), awj_result_size(result)) == JXL_DEC_SUCCESS);
    JxlDecoderCloseInput(verify.get());
    std::vector<uint8_t> restored(length + 1024);
    CHECK(JxlDecoderProcessInput(verify.get()) == JXL_DEC_JPEG_RECONSTRUCTION);
    CHECK(JxlDecoderSetJPEGBuffer(verify.get(), restored.data(), restored.size()) == JXL_DEC_SUCCESS);
    CHECK(JxlDecoderProcessInput(verify.get()) == JXL_DEC_FULL_IMAGE);
    CHECK(restored.size() - JxlDecoderReleaseJPEGBuffer(verify.get()) == length);
    CHECK(std::memcmp(bytes, restored.data(), length) == 0);
    CHECK(JxlDecoderProcessInput(verify.get()) == JXL_DEC_SUCCESS);
    verify.reset();
    awj_result_release(result);
    const char* rgb14[] = {"-f", "jxl", "-d", "14", "--color", "rgb", "--no-jpeg-lossless"};
    set(rgb14);
    CHECK(awj_transcode_image_ex(context, AWJ_INPUT_JPEG, bytes, length, 1, &conversion, &result) == AWJ_OK);
    CHECK(!(awj_result_flags(result) & AWJ_RESULT_JPEG_RECONSTRUCTION));
    awj_result_release(result);
    CHECK(awj_transcode_image_ex(context, AWJ_INPUT_JPEG_GAIN_MAP, bytes, length, 1, &conversion, &result) == AWJ_UNSUPPORTED && !result);
    conversion.flags = 0;
    // Only the file entry point may read a preset or create named output.
    namespace fs = std::filesystem;
    const auto root = "sdk-batch-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto input_dir = root + "/in", output_dir = root + "/out", preset = root + "/sample.jsonc";
    const auto input_file = input_dir + "/photo.jpg", output_file = output_dir + "/photo-test.png";
    CHECK(fs::create_directory(root) && fs::create_directory(input_dir) && fs::create_directory(output_dir));
    {
      std::ofstream jpeg(input_file, std::ios::binary);
      jpeg.write(reinterpret_cast<const char*>(bytes), static_cast<std::streamsize>(length));
      std::ofstream json(preset);
      json << "{\n// SDK\n\"schema\":1,\"name\":\"sample\",\"formats\":{\"png\":{\"bit_depth\":16}}}\n";
      CHECK(jpeg && json);
    }
    const char* files[] = {"--lang", "en", "-i", input_dir.c_str(), "-o", output_dir.c_str(),
                           "-f", "png", "-m", "{name}-test", "--collision", "skip", "--preset-file", preset.c_str(),
                           "--no-delete-source", "--no-log", "--threads", "1", "--memory", "256MiB"};
    set(files);
    unsigned messages{};
    conversion.message = [](void* user, const char* line) { if (*line) ++*static_cast<unsigned*>(user); };
    conversion.user = &messages;
    CHECK(awj_run_cli(context, &conversion, nullptr, 0, &result) == AWJ_OK);
    CHECK(messages && result && !awj_result_size(result) && fs::exists(output_file) && fs::exists(input_file));
    awj_result_release(result);
    auto file_image = decoder(AWJ_CODEC_PNG)->decode(output_file);
    CHECK(file_image && file_image->image.bit_depth == 16);
    const char* stdout_args[] = {"-i", input_file.c_str(), "-f", "png", "-o", "-", "--resize", "fixed", "--scale", "50"};
    set(stdout_args);
    CHECK(awj_run_cli(context, &conversion, nullptr, 0, &result) == AWJ_OK && result);
    auto piped = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)),
        static_cast<size_t>(awj_result_size(result))}, "pipe");
    CHECK(piped && piped->image.width == width/2 && piped->image.height == height/2);
    awj_result_release(result);
    CHECK(fs::remove(output_file) && fs::remove(input_file) && fs::remove(preset));
    CHECK(fs::remove(input_dir) && fs::remove(output_dir) && fs::remove(root));
    awj_result_release(original_jpeg);
    std::ifstream heic(std::filesystem::path{AWJ_HEIF_TEST_DATA} / "rainbow-451x461.heic", std::ios::binary);
    CHECK(heic);
    std::vector<uint8_t> heic_data{std::istreambuf_iterator<char>{heic}, std::istreambuf_iterator<char>{}};
    const char* preview[] = {"-f", "png", "--resize", "downscale", "--long-edge", "100"};
    set(preview);
    conversion.flags = AWJ_CONVERT_STILL_ONLY;
    CHECK(awj_transcode_image_ex(context, AWJ_INPUT_HEIF, heic_data.data(), heic_data.size(), 1, &conversion, &result) == AWJ_OK);
    auto still = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)),
        static_cast<size_t>(awj_result_size(result))}, "heic");
    CHECK(still && still->image.height == 100 && still->image.width < 100);
    awj_result_release(result);
    conversion.flags = 0;
    for (const auto* invalid_option : {"sb-siz=64", "delta-lf-mode=2", "film-grain-table=file",
                                      "second-pass-log=out", "partition-info-path=dir"}) {
      const char* bad_aom[] = {"-f", "avif", "--aom-params", invalid_option};
      set(bad_aom);
      CHECK(awj_validate_conversion(context, &conversion) == AWJ_INVALID_ARGUMENT);
    }
    const char* avif[] = {"-f", "avif", "-q", "70", "--speed", "9", "--avif-encoder", "aom",
                          "--color", "yuv", "--chroma", "420", "--alpha", "off", "--avif-progressive",
                          "--aom-params", "sb-size=128:deltaq-strength=150:delta-lf-mode=0:cpu-used=1"};
    set(avif);
    std::string warnings;
    conversion.user = &warnings;
    conversion.message = [](void* user, const char* msg) { static_cast<std::string*>(user)->append(msg); };
    CHECK(awj_validate_conversion(context, &conversion) == AWJ_OK);
    CHECK(awj_encode_ex(context, frame, &conversion, &result) == AWJ_OK);
    CHECK(warnings.find("sb-size=128") != std::string::npos &&
          warnings.find("cpu-used=1") != std::string::npos && warnings.find("deltaq-strength") == std::string::npos);
    conversion.message = nullptr;
    conversion.user = nullptr;
    awj_result_release(result);
    const char* webp[] = {"-f", "webp", "-q", "92", "--visual-quality", "45", "--visual-quality-fallback"};
    set(webp);
    CHECK(awj_encode_ex(context, frame, &conversion, &result) == AWJ_OK);
    awj_result_release(result);

    std::array<uint16_t, 8> fp16{0x3400,0x3800,0x3c00,0x3c00,0,0x3c00,0,0x3c00};
    const char* pipe[] = {"--stdin-scrgb", "2x1", "--in-range", "sdr", "--stdout-scrgb", "--out-range", "sdr"};
    set(pipe);
    auto input = reinterpret_cast<const uint8_t*>(fp16.data());
    CHECK(awj_run_cli(context, &conversion, input, sizeof(fp16)-1, &result) == AWJ_INVALID_ARGUMENT && !result);
    CHECK(awj_run_cli(context, &conversion, input, sizeof(fp16), &result) == AWJ_OK);
    CHECK(awj_result_size(result) == sizeof(fp16));
    awj_result_release(result);
    CHECK(std::memcmp(pixels, original.data(), size) == 0);
  }
  options.codec = AWJ_CODEC_JPG; options.lossless = 1;
  CHECK(awj_encode(context, frame, &options, &result) == AWJ_UNSUPPORTED && !result);
  awj_frame_release(frame);
  // 负 stride 兼容路径输出垂直翻转像素；严格模式不能偷偷重排。
  desc.planes[0].offset = (height - 1) * stride; desc.planes[0].stride = -static_cast<int64_t>(stride);
  CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
  options.codec = AWJ_CODEC_PNG; options.quality = 100; options.lossless = 1; options.copy_policy = AWJ_COPY_REQUIRE_BORROWED;
  CHECK(awj_encode(context, frame, &options, &result) == AWJ_COPY_REQUIRED && !result);
  options.copy_policy = AWJ_COPY_ALLOW_REQUIRED;
  CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK);
  auto flipped = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)), static_cast<size_t>(awj_result_size(result))}, "negative-stride");
  CHECK(flipped);
  for (uint32_t y = 0; y < height; ++y)
    CHECK(std::memcmp(flipped->image.planes[0].read_bytes().data() + y * flipped->image.planes[0].stride, pixels + (height - y - 1) * stride, width * 4) == 0);
  awj_result_release(result); awj_frame_release(frame);
  CHECK(std::memcmp(pixels, original.data(), size) == 0);
#ifdef _WIN32
  CHECK(VirtualFree(pixels, 0, MEM_RELEASE));
#else
  CHECK(::munmap(pixels, page) == 0);
#endif

  // 常见 FFmpeg CPU 布局，包括奇数 NV12/P010 和 10/16-bit planar。
  for (uint32_t format : {AWJ_BGRA8, AWJ_RGB8, AWJ_GRAY8, AWJ_GRAY16, AWJ_RGBA16, AWJ_YUV420P, AWJ_YUV422P, AWJ_YUV444P, AWJ_NV12, AWJ_P010}) {
    awj_frame_desc_init(&desc); desc.width = 5; desc.height = 3; desc.format = format;
    desc.bit_depth = format == AWJ_P010 || format == AWJ_YUV420P ? 10 : format == AWJ_GRAY16 || format == AWJ_RGBA16 ? 16 : 8;
    color(desc); desc.color.chroma_location = 2;
    if (format >= AWJ_YUV420P) { desc.color.matrix = 6; desc.color.range = 0; }
    awj_frame_layout_info shape{sizeof(shape), AWJ_ABI_VERSION}; CHECK(awj_frame_layout(&desc, &shape) == AWJ_OK);
    std::vector<uint8_t> storage(static_cast<size_t>(shape.pixel_bytes), 128);
    if (desc.bit_depth > 8) {
      const uint16_t sample = format == AWJ_P010 ? static_cast<uint16_t>(512 << 6) : desc.bit_depth == 10 ? 512 : 32768;
      for (size_t i = 0; i < storage.size(); i += 2) std::memcpy(storage.data() + i, &sample, 2);
    }
    desc.plane_count = shape.plane_count; uint64_t offset{};
    for (uint32_t p = 0; p < shape.plane_count; ++p) {
      desc.planes[p] = {storage.data(), storage.size(), offset, static_cast<int64_t>(shape.row_bytes[p])};
      offset += shape.row_bytes[p] * shape.rows[p];
    }
    const auto saved = storage;
    CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
    CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK);
    auto decoded = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)), static_cast<size_t>(awj_result_size(result))}, "cpu-layout");
    CHECK(decoded && decoded->image.width == 5 && decoded->image.height == 3 && storage == saved);
    awj_result_release(result); awj_frame_release(frame);
    // 非居中的 FFmpeg 色度位置需要真实重采样，不默默丢弃标签。
    if (format == AWJ_YUV420P) {
      desc.color.chroma_location = 1;
      CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
      options.copy_policy = AWJ_COPY_REQUIRE_BORROWED;
      CHECK(awj_encode(context, frame, &options, &result) == AWJ_COPY_REQUIRED && !result);
      options.copy_policy = AWJ_COPY_ALLOW_REQUIRED;
      CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK);
      awj_diagnostics diagnostics{sizeof(diagnostics), AWJ_ABI_VERSION};
      CHECK(awj_result_diagnostics(result, &diagnostics) == AWJ_OK && diagnostics.conversion_bytes > 0);
      awj_result_release(result); awj_frame_release(frame);
    }
  }
  // FP16 scRGB 保留负值/扩展范围，编码过程不得原地改写来源。
  std::array<uint16_t, 16> half{0x3800,0xb400,0x4800,0x3c00, 0x3c00,0,0,0x3c00, 0,0x3c00,0,0x3800, 0,0,0x3c00,0x3c00};
  const auto saved_half = half;
  awj_frame_desc_init(&desc); desc.width = 2; desc.height = 2; desc.format = AWJ_RGBA16F; desc.bit_depth = 16;
  color(desc); desc.color.transfer = 8; desc.color.linear_reference_white_nits = 80; desc.color.alpha = AWJ_ALPHA_STRAIGHT;
  desc.planes[0] = {reinterpret_cast<const uint8_t*>(half.data()), sizeof(half), 0, 16};
  CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
  for (uint32_t codec : {AWJ_CODEC_PNG, AWJ_CODEC_JXL, AWJ_CODEC_AVIF, AWJ_CODEC_JPG, AWJ_CODEC_WEBP}) {
    options.codec = codec; options.bit_depth = 0; options.lossless = 0; options.quality = 85;
    CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK);
    auto decoded = decoder(codec)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)), static_cast<size_t>(awj_result_size(result))}, "scrgb-half",
        {.gain_map_mode = awj::GainMapDecodeMode::preserve_both});
    CHECK(decoded && decoded->image.width == 2 && decoded->image.height == 2 && half == saved_half);
    CHECK(decoded->gain_map_alternative.has_value() == (codec == AWJ_CODEC_JPG));
    auto signal = awj::hdr::has_explicit_hdr_signal(decoded->image);
    CHECK(signal && *signal == (codec != AWJ_CODEC_WEBP));
    awj_result_release(result);
  }
  awj_frame_release(frame);
  // 单帧 PQ/HLG 不凭空增加备用呈现；JPEG 例外生成 SDR base，WebP 自动滚降。
  std::array<uint16_t, width * height * 4> hdr_pixels{};
  for (size_t i = 0; i < width * height; ++i) {
    hdr_pixels[i * 4] = 48000; hdr_pixels[i * 4 + 1] = 40000;
    hdr_pixels[i * 4 + 2] = 30000; hdr_pixels[i * 4 + 3] = 65535;
  }
  const auto saved_hdr = hdr_pixels;
  for (uint32_t primaries : {9u, 12u}) for (uint32_t transfer : {16u, 18u}) {
    awj_frame_desc_init(&desc); desc.width = width; desc.height = height;
    desc.format = AWJ_RGBA16; desc.bit_depth = 16; color(desc);
    desc.color.primaries = primaries; desc.color.transfer = transfer;
    desc.planes[0] = {reinterpret_cast<const uint8_t*>(hdr_pixels.data()), sizeof(hdr_pixels), 0, width * 8};
    CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
    for (uint32_t codec : {AWJ_CODEC_PNG, AWJ_CODEC_JXL, AWJ_CODEC_AVIF, AWJ_CODEC_JPG, AWJ_CODEC_WEBP}) {
      options.codec = codec; options.bit_depth = 0; options.lossless = 0; options.quality = 90;
      CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK && result);
      auto decoded = decoder(codec)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(result)), static_cast<size_t>(awj_result_size(result))}, "single-hdr-policy",
          {.gain_map_mode = awj::GainMapDecodeMode::preserve_both});
      CHECK(decoded && decoded->image.width == width && decoded->image.height == height);
      CHECK(decoded->gain_map_alternative.has_value() == (codec == AWJ_CODEC_JPG));
      CHECK(decoded->image.source_info && decoded->image.source_info->source_has_gain_map == (codec == AWJ_CODEC_JPG));
      auto signal = awj::hdr::has_explicit_hdr_signal(decoded->image);
      CHECK(signal && *signal == (codec != AWJ_CODEC_WEBP));
      if (codec == AWJ_CODEC_JPG && primaries == 9 && transfer == 16) {
        awj_conversion_options hdr;
        awj_conversion_options_init(&hdr);
        const char* args[] = {"-f", "png", "-d", "16", "--resize", "fixed", "--scale", "50"};
        hdr.argc = static_cast<uint32_t>(std::size(args));
        hdr.argv = args;
        hdr.flags = AWJ_CONVERT_STILL_ONLY;
        awj_result* preview{};
        CHECK(awj_transcode_image_ex(context, AWJ_INPUT_JPEG, awj_result_data(result),
            awj_result_size(result), 0, &hdr, &preview) == AWJ_OK);
        auto checked = decoder(AWJ_CODEC_PNG)->decode_memory({reinterpret_cast<const std::byte*>(awj_result_data(preview)),
            static_cast<size_t>(awj_result_size(preview))}, "hdr-preview");
        CHECK(checked && checked->image.width == width/2 && checked->image.height == height/2);
        awj_result_release(preview);
      }
      CHECK(hdr_pixels == saved_hdr);
      awj_result_release(result);
    }
    awj_frame_release(frame);
  }
  // 视觉质量候选只走内存；这里仅测试受支持的 WebP 路径。
  std::array<uint8_t, 16> opaque{255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255};
  awj_frame_desc_init(&desc); desc.width = 2; desc.height = 2; color(desc); desc.planes[0] = {opaque.data(), opaque.size(), 0, 8};
  CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
  options.codec = AWJ_CODEC_WEBP; options.quality = 80; options.visual_quality = 1;
  CHECK(awj_encode(context, frame, &options, &result) == AWJ_OK);
  awj_result_release(result); awj_frame_release(frame);
  CHECK(awj_frame_create(context, &desc, nullptr, &frame) == AWJ_OK);
  awj_context_cancel(context);
  awj_conversion_options canceled;
  awj_conversion_options_init(&canceled);
  CHECK(awj_encode_ex(context, frame, &canceled, &result) == AWJ_CANCELLED && !result);
  CHECK(awj_encode(context, frame, &options, &result) == AWJ_CANCELLED && !result);
  awj_frame_release(frame); awj_context_destroy(context);
  std::puts("五种编码器的 C ABI 内存编码/解码、只读 padding、负 stride、CPU 布局、FP16 与视觉质量路径通过。");
  return 0;
}
