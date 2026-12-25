// Included inside avif_aom_detail. The file is arranged in cell order, then
// plane order. A full-width band preserves chroma filtering at cell edges.
struct GridSpill {
  struct Cell {
    std::uint64_t start{};
    std::array<std::size_t, 4> offset{}, stride{};
    std::size_t bytes{};
  };
  using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
  File file{nullptr, &std::fclose};
  std::optional<ImageBuffer> description;
  std::vector<Cell> cells;
  std::vector<std::byte> buffer;
  awj::compat::stop_token stop;
  std::uint32_t loaded = UINT32_MAX;
  std::uint64_t total{}, read_bytes{};
  bool io_failed{};

  static std::FILE* open(const std::filesystem::path& dir) {
    if (dir.empty()) return nullptr;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return nullptr;
#if defined(_WIN32)
    static std::atomic<unsigned> serial{};
    for (int i = 0; i < 32; ++i) {
      const auto path = dir / (L"awj-" + std::to_wstring(_getpid()) + L"-" +
          std::to_wstring(serial.fetch_add(1)) + L".yuv");
      int fd = -1;
      const auto error = _wsopen_s(&fd, path.c_str(),
          _O_BINARY | _O_RDWR | _O_CREAT | _O_EXCL | _O_TEMPORARY | _O_NOINHERIT,
          _SH_DENYRW, _S_IREAD | _S_IWRITE);
      if (error == EEXIST) continue;
      if (error) return nullptr;
      auto* stream = _fdopen(fd, "w+b");
      if (!stream) _close(fd);
      return stream;
    }
    return nullptr;
#else
    auto name = (dir / "awj-XXXXXX").string();
    const int fd = mkstemp(name.data());
    if (fd < 0) return nullptr;
    if (unlink(name.c_str()) != 0) { close(fd); return nullptr; }
    auto* stream = fdopen(fd, "w+b");
    if (!stream) close(fd);
    return stream;
#endif
  }

  bool seek(std::uint64_t pos) noexcept {
#ifdef _WIN32
    return _fseeki64(file.get(), static_cast<std::int64_t>(pos), SEEK_SET) == 0;
#else
    static_assert(sizeof(off_t) >= 8);
    return fseeko(file.get(), static_cast<off_t>(pos), SEEK_SET) == 0;
#endif
  }

  awj::compat::expected<void, std::string> stage(
      const ImageBuffer& source, const PixelConversionRequest& request,
      const NativeEncodeSettings& settings, awj::compat::stop_token token) {
    stop = token;
    const auto& plan = *settings.avif_grid_plan;
    if (!plan.cols || !plan.rows || plan.cols > 256 || plan.rows > 256 ||
        !plan.tile_width || !plan.tile_height ||
        plan.tile_width > encoding_defaults::avif_single_image_max_dimension ||
        plan.tile_height > encoding_defaults::avif_single_image_max_dimension ||
        (source.width - 1) / plan.tile_width + 1 != plan.cols ||
        (source.height - 1) / plan.tile_height + 1 != plan.rows)
      return awj::compat::unexpected{"AVIF Grid 暂存布局无效。"};
    const bool copy = pixels_match(source, request);
    const auto factor = pixel_detail::subsampling(request.format);
    const std::size_t sample = request.bit_depth > 8 ? 2 : 1;
    const auto budget = resource_memory_budget(settings.resources);
    const auto live = hdr_cost::add(pixel_detail::resident_image_bytes(source),
        copy ? 0 : pixel_detail::grid_filter_bytes(source, request));
    const auto channels = request.preserve_alpha && source.alpha_mode != AlphaMode::none ? 4u : 3u;
    cells.resize(static_cast<std::size_t>(plan.cols) * plan.rows);
    for (std::size_t i = 0; i < cells.size(); ++i) {
      auto& cell = cells[i];
      cell.start = total;
      const auto w = std::min<std::size_t>(plan.tile_width, source.width - i % plan.cols * plan.tile_width);
      const auto h = std::min<std::size_t>(plan.tile_height, source.height - i / plan.cols * plan.tile_height);
      for (unsigned c = 0; c < channels; ++c) {
        const bool uv = c == 1 || c == 2;
        if (uv && request.format == PixelFormat::gray) continue;
        const auto dx = uv ? factor[0] : 1, dy = uv ? factor[1] : 1;
        cell.offset[c] = cell.bytes;
        cell.stride[c] = (w + dx - 1) / dx * sample;
        cell.bytes += cell.stride[c] * ((h + dy - 1) / dy);
      }
      total = hdr_cost::add(total, cell.bytes);
      if (total > INT64_MAX) return awj::compat::unexpected{"AVIF Grid 暂存文件偏移溢出。"};
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
      if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
      std::error_code ec;
      const auto dir = attempt ? std::filesystem::temp_directory_path(ec) : settings.spill_root;
      if (ec || dir.empty() || (attempt && dir == settings.spill_root)) continue;
      file.reset(open(dir));
      if (!file) continue;
      bool ok = true;
      for (std::size_t y = 0; y < source.height && ok;) {
        if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
        auto rows = std::min<std::size_t>(pixel_detail::grid_band_rows, source.height - y);
        std::optional<ImageBuffer> band;
        if (!copy) {
          while (hdr_cost::add(live, pixel_detail::destination_pixel_bytes(
              source.width, rows, request, source.alpha_mode)) > budget) {
            if (rows <= 2) return awj::compat::unexpected{"AVIF Grid 条带转换超过内存预算。"};
            rows = std::max<std::size_t>(2, (rows / 2) & ~std::size_t{1});
          }
          auto result = convert_image_pixels(source, request, stop, settings.resources, nullptr, y, rows);
          if (!result) return awj::compat::unexpected{result.error()};
          band.emplace(std::move(*result));
          if (!description) {
            description.emplace(ImageBuffer{.width = source.width, .height = source.height,
                .pixel_format = band->pixel_format, .alpha_mode = band->alpha_mode,
                .bit_depth = band->bit_depth, .source_info = band->source_info,
                .metadata = std::move(band->metadata)});
          }
        }
        for (std::size_t top = y; top < y + rows && ok;) {
          const auto row = top / plan.tile_height;
          const auto end = std::min(y + rows, (row + 1) * plan.tile_height);
          for (std::size_t col = 0; col < plan.cols && ok; ++col) {
            const auto& cell = cells[row * plan.cols + col];
            for (unsigned c = 0; c < channels && ok; ++c) {
              if (!cell.stride[c]) continue;
              const bool uv = c == 1 || c == 2;
              const auto dx = uv ? factor[0] : 1, dy = uv ? factor[1] : 1;
              const auto& plane = (copy ? source : *band).planes[c];
              const auto pos = cell.start + cell.offset[c] + (top % plan.tile_height / dy) * cell.stride[c];
              ok = seek(pos);
              for (auto py = top; py < end && ok; py += dy) {
                const auto offset = (py - (copy ? 0 : y)) / dy * plane.stride +
                    col * plan.tile_width / dx * sample;
                ok = std::fwrite(plane.read_bytes().data() + offset, 1, cell.stride[c], file.get()) == cell.stride[c];
              }
            }
          }
          top = end;
        }
        y += rows;
      }
      if (ok && std::fflush(file.get()) == 0 && !std::ferror(file.get())) return {};
      file.reset(); // Source remains valid for a complete retry on the other volume.
    }
    return awj::compat::unexpected{"AVIF Grid 暂存写入失败，请检查 .temp 和系统临时目录的权限及可用空间。"};
  }

  static avifResult load(void* opaque, std::uint32_t index) noexcept {
    auto& self = *static_cast<GridSpill*>(opaque);
    if (self.stop.stop_requested()) return AVIF_RESULT_UNKNOWN_ERROR;
    if (!self.file || index == self.loaded) return AVIF_RESULT_OK;
    if (index >= self.cells.size()) return AVIF_RESULT_INVALID_IMAGE_GRID;
    const auto& cell = self.cells[index];
    if (!self.seek(cell.start) ||
        std::fread(self.buffer.data(), 1, cell.bytes, self.file.get()) != cell.bytes) {
      self.io_failed = true;
      return AVIF_RESULT_IO_ERROR;
    }
    self.loaded = index;
    self.read_bytes += cell.bytes;
    return AVIF_RESULT_OK;
  }

  void bind(avifImage& tile, std::size_t index) {
    auto* data = reinterpret_cast<std::uint8_t*>(buffer.data());
    const auto& cell = cells[index];
    for (unsigned c = 0; c < 3; ++c) {
      tile.yuvPlanes[c] = cell.stride[c] ? data + cell.offset[c] : nullptr;
      tile.yuvRowBytes[c] = static_cast<std::uint32_t>(cell.stride[c]);
    }
    tile.alphaPlane = cell.stride[3] ? data + cell.offset[3] : nullptr;
    tile.alphaRowBytes = static_cast<std::uint32_t>(cell.stride[3]);
  }
};
