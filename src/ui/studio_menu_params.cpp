#include "studio_menu_params.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

#include "studio_parameter_page.h"

import awj.core;

namespace awj::studio {

MenuFormatParams capture_menu_params_from_ui(const AwjStudio& app) {
  return MenuFormatParams{.quality_text = shared_to_string(app.get_menu_quality_text()),
                          .visual_quality_text = shared_to_string(app.get_menu_visual_quality_text()),
                          .bit_depth_text = shared_to_string(app.get_menu_bit_depth_text()),
                          .speed_text = shared_to_string(app.get_menu_speed_text()),
                          .threads_text = shared_to_string(app.get_menu_threads_text()),
                          .memory_limit_text = shared_to_string(app.get_menu_memory_limit_text()),
                          .disk_spill_index = app.get_menu_disk_spill_index(),
                          .avif_encoder_index = app.get_menu_avif_encoder_index(),
                          .color_representation_index =
                              app.get_menu_color_representation_index(),
                          .chroma_index = app.get_menu_chroma_index(),
                          .alpha_policy_index = app.get_menu_alpha_policy_index(),
                          .jpegli_progressive_index = app.get_menu_jpegli_progressive_index(),
                          .jpegli_optimize_huffman = app.get_menu_jpegli_optimize_huffman(),
                          .gainmap_index = app.get_menu_gainmap_index(),
                          .jxl_jpeg_lossless = app.get_menu_jxl_jpeg_lossless(),
                          .strip_metadata = app.get_menu_strip_metadata(),
                          .allow_wic_fallback = app.get_menu_allow_wic_fallback(),
                          .close_on_finish = app.get_menu_close_on_finish(),
                          .install_avif_png_command =
                              app.get_menu_install_avif_png_command(),
                          .size_limit_index = app.get_menu_size_limit_index(),
                          .max_width_text = shared_to_string(app.get_menu_max_width_text()),
                          .max_height_text = shared_to_string(app.get_menu_max_height_text()),
                          .max_long_edge_text = shared_to_string(app.get_menu_max_long_edge_text()),
                          .max_short_edge_text = shared_to_string(app.get_menu_max_short_edge_text()),
                          .scale_percent_text = shared_to_string(app.get_menu_scale_percent_text())};
}

void apply_menu_params_to_ui(AwjStudio& app, const MenuFormatParams& params) {
  app.set_menu_quality_text(to_shared(params.quality_text));
  app.set_menu_visual_quality_text(to_shared(params.visual_quality_text));
  app.set_menu_bit_depth_text(to_shared(params.bit_depth_text));
  app.set_menu_speed_text(to_shared(params.speed_text));
  app.set_menu_threads_text(to_shared(params.threads_text));
  app.set_menu_memory_limit_text(to_shared(params.memory_limit_text));
  app.set_menu_disk_spill_index(params.disk_spill_index);
  app.set_menu_avif_encoder_index(params.avif_encoder_index);
  app.set_menu_color_representation_index(
      params.color_representation_index);
  app.set_menu_chroma_index(normalized_parameter_chroma_index(
      app.get_menu_format_index(), params.chroma_index,
      params.color_representation_index));
  app.set_menu_alpha_policy_index(params.alpha_policy_index);
  app.set_menu_jpegli_progressive_index(params.jpegli_progressive_index);
  app.set_menu_jpegli_optimize_huffman(params.jpegli_progressive_index > 0 || params.jpegli_optimize_huffman);
  app.set_menu_gainmap_index(params.gainmap_index);
  app.set_menu_jxl_jpeg_lossless(params.jxl_jpeg_lossless);
  app.set_menu_strip_metadata(params.strip_metadata);
  app.set_menu_allow_wic_fallback(params.allow_wic_fallback);
  app.set_menu_close_on_finish(params.close_on_finish);
  app.set_menu_install_avif_png_command(params.install_avif_png_command);
  app.set_menu_size_limit_index(params.size_limit_index);
  app.set_menu_max_width_text(to_shared(params.max_width_text));
  app.set_menu_max_height_text(to_shared(params.max_height_text));
  app.set_menu_max_long_edge_text(to_shared(params.max_long_edge_text));
  app.set_menu_max_short_edge_text(to_shared(params.max_short_edge_text));
  app.set_menu_scale_percent_text(to_shared(params.scale_percent_text));
}

void store_current_menu_params(AwjStudio& app, UiState& state) {
  const int index = std::clamp(state.last_menu_format_index, 0, 4);
  auto params = capture_menu_params_from_ui(app);
  params.chroma_index = normalized_parameter_chroma_index(
      index, params.chroma_index, params.color_representation_index);
  state.menu_params[static_cast<std::size_t>(index)] = std::move(params);
}

void load_menu_params_for_index(AwjStudio& app, UiState& state, int index) {
  index = std::clamp(index, 0, 4);
  state.last_menu_format_index = index;
  auto& params = state.menu_params[static_cast<std::size_t>(index)];
  params.chroma_index = normalized_parameter_chroma_index(
      index, params.chroma_index, params.color_representation_index);
  if (params.speed_text.empty()) {
    params.speed_text = default_menu_params_for_index(index).speed_text;
  }
  apply_menu_params_to_ui(app, params);
}

std::array<MenuFormatParams, 5> menu_params_snapshot(const AwjStudio& app,
                                                     const UiState* state) {
  std::array<MenuFormatParams, 5> params{};
  if (state != nullptr) {
    params = state->menu_params;
  }
  const int index = std::clamp(state != nullptr ? state->last_menu_format_index
                                                : app.get_menu_format_index(),
                               0, 4);
  params[static_cast<std::size_t>(index)] = capture_menu_params_from_ui(app);
  for (std::size_t i = 0; i < params.size(); ++i) {
    params[i].chroma_index = normalized_parameter_chroma_index(
        static_cast<int>(i), params[i].chroma_index,
        params[i].color_representation_index);
  }
  return params;
}

}  // namespace awj::studio
