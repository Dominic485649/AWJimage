#pragma once

#include <slint.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace awj::ui {

// Keep the actual suffix for display. Only the selection key merges JPEG into JPG.
inline std::string queue_suffix(const std::filesystem::path& path) {
  auto suffix = path.extension().u8string();
  if (suffix.empty()) return {};
  return std::string(suffix.begin() + 1, suffix.end());
}

inline std::string queue_format_key(std::string suffix) {
  for (auto& c : suffix)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return suffix == "JPEG" ? "JPG" : suffix;
}

struct QueueFilter {
  std::map<std::string, bool> formats;
  bool all_selected() const {
    return std::all_of(formats.begin(), formats.end(), [](const auto& f) { return f.second; });
  }
  bool accepts(std::string suffix) const {
    if (formats.empty()) return true;
    const auto it = formats.find(queue_format_key(std::move(suffix)));
    return it != formats.end() && it->second;
  }
  bool accepts_path(const std::filesystem::path& path) const {
    return formats.empty() || accepts(queue_suffix(path));
  }
};

template<typename App>
QueueFilter queue_filter(const App& app) {
  QueueFilter result;
  auto model = app.get_queue_formats();
  if (model) {
    for (std::size_t i = 0; i < model->row_count(); ++i) {
      const auto choice = model->row_data(i);
      if (choice) result.formats.emplace(std::string(choice->name.data(), choice->name.size()), choice->checked);
    }
  }
  return result;
}

template<typename App, typename Row>
void apply_queue_filter(App& app, const std::shared_ptr<slint::VectorModel<Row>>& rows,
                        const QueueFilter& filter) {
  using View = slint::FilterModel<Row>;
  const auto matches = [filter](const Row& row) {
    return filter.accepts(std::string(row.suffix.data(), row.suffix.size()));
  };
  const bool all = filter.all_selected();
  // Leave the full queue untouched. Both views map directly to its source indices.
  auto visible = all ? nullptr : std::make_shared<View>(rows, matches);
  auto failed = std::make_shared<View>(rows, [all, matches](const Row& row) {
    return row.state == 3 && (all || matches(row));
  });
  app.on_visible_row_source_index([visible](int index) {
    if (!visible) return index;
    if (index < 0 || static_cast<std::size_t>(index) >= visible->row_count()) return -1;
    return visible->unfiltered_row(index);
  });
  app.on_failed_row_source_index([failed](int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= failed->row_count()) return -1;
    return failed->unfiltered_row(index);
  });
  if (visible) app.set_visible_task_rows(visible);
  else app.set_visible_task_rows(rows);
  app.set_failed_task_rows(failed);
  const int selected = app.get_selected_queue_index();
  if (selected >= 0 && !all) {
    const auto row = rows->row_data(static_cast<std::size_t>(selected));
    if (!row || !matches(*row)) app.set_selected_queue_index(-1);
  }
}

// Reconcile choices on structural queue changes, never on individual progress events.
template<typename App, typename Row>
void sync_queue_formats(App& app, const std::shared_ptr<slint::VectorModel<Row>>& rows,
                        bool reset = false) {
  const auto old = reset ? QueueFilter{} : queue_filter(app);
  const bool select_new = old.all_selected();
  QueueFilter next;
  for (std::size_t i = 0; i < rows->row_count(); ++i) {
    const auto row = rows->row_data(i);
    if (!row || row->suffix.empty()) continue;
    auto key = queue_format_key(std::string(row->suffix.data(), row->suffix.size()));
    const auto it = old.formats.find(key);
    next.formats.try_emplace(std::move(key), it == old.formats.end() ? select_new : it->second);
  }
  if (!reset && old.formats == next.formats) return;
  using Choice = typename decltype(app.get_queue_formats()->row_data(0))::value_type;
  std::vector<Choice> choices;
  for (const auto& [name, checked] : next.formats)
    choices.push_back(Choice{.name = slint::SharedString{name.c_str()}, .checked = checked});
  app.set_queue_formats(std::make_shared<slint::VectorModel<Choice>>(std::move(choices)));
  apply_queue_filter(app, rows, next);
}

template<typename App, typename Row>
void bind_queue_model(App& app, const std::shared_ptr<slint::VectorModel<Row>>& rows) {
  app.set_task_rows(rows);
  sync_queue_formats(app, rows, true);
  app.on_toggle_queue_format([&app, rows](int index) {
    const auto model = app.get_queue_formats();
    if (app.get_running() || index < 0 || !model || static_cast<std::size_t>(index) >= model->row_count()) return;
    auto choice = model->row_data(index);
    if (!choice) return;
    choice->checked = !choice->checked;
    model->set_row_data(index, *choice);
    apply_queue_filter(app, rows, queue_filter(app));
  });
}

template<typename App>
void adjust_queue_count(App& app, int status, int delta) {
  switch (status) {
    case 1: app.set_queue_running_count(app.get_queue_running_count() + delta); break;
    case 2: app.set_queue_success_count(app.get_queue_success_count() + delta); break;
    case 3: app.set_queue_failed_count(app.get_queue_failed_count() + delta); break;
    default: app.set_queue_pending_count(app.get_queue_pending_count() + delta); break;
  }
}

template<typename App, typename Row>
void replace_queue_row(App& app, const std::shared_ptr<slint::VectorModel<Row>>& rows,
                       std::size_t index, Row row) {
  const auto previous = rows->row_data(index);
  if (!previous) return;
  if (previous->state != row.state) {
    adjust_queue_count(app, previous->state, -1);
    adjust_queue_count(app, row.state, 1);
  }
  rows->set_row_data(index, row);
}

}  // namespace awj::ui
