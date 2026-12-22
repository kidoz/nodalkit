#include <algorithm>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/widgets/breadcrumb_bar.h>
#include <nk/widgets/button.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/label.h>

namespace nk {
namespace fs = std::filesystem;

struct FileBrowser::Impl {
    fs::path directory;
    std::vector<Entry> entries;
    std::error_code error;
    std::shared_ptr<BreadcrumbBar> path = BreadcrumbBar::create();
    std::shared_ptr<DataTable> table = DataTable::create();
    std::shared_ptr<Button> up = Button::create("Up");
    std::shared_ptr<Label> status = Label::create();
    Signal<fs::path> file, changed;
    ScopedConnection navigate, open, parent, reload;
};

std::shared_ptr<FileBrowser> FileBrowser::create() {
    return std::shared_ptr<FileBrowser>(new FileBrowser);
}

FileBrowser::FileBrowser() : Box(Orientation::Vertical, 8), impl_(std::make_unique<Impl>()) {
    auto& d = *impl_;
    auto row = Box::create(Orientation::Horizontal, 6);
    auto refresh_button = Button::create("Refresh");
    d.path->set_horizontal_size_policy(SizePolicy::Expanding);
    d.path->set_horizontal_stretch(1);
    row->set_horizontal_size_policy(SizePolicy::Expanding);
    d.up->set_sensitive(false);
    row->append(d.up);
    row->append(d.path);
    row->append(refresh_button);
    append(row);
    d.table->ensure_accessible().set_name("Files");
    d.table->set_columns({{.id = "name", .title = "Name", .expand = 1}});
    d.table->set_horizontal_size_policy(SizePolicy::Expanding);
    d.table->set_vertical_size_policy(SizePolicy::Expanding);
    d.table->set_vertical_stretch(1);
    append(d.table);
    d.status->ensure_accessible().set_role(AccessibleRole::Status);
    d.status->set_wrapping(true);
    append(d.status);
    d.navigate = ScopedConnection(
        d.path->on_location_requested().connect([this](const fs::path& p) { open_directory(p); }));
    d.open = ScopedConnection(d.table->on_row_activated().connect([this](auto i) { activate(i); }));
    d.parent = ScopedConnection(d.up->on_clicked().connect([this] { go_up(); }));
    d.reload = ScopedConnection(refresh_button->on_clicked().connect([this] { refresh(); }));
}

FileBrowser::~FileBrowser() = default;

bool FileBrowser::open_directory(const fs::path& path) {
    auto& d = *impl_;
    std::error_code ec;
    auto absolute = fs::canonical(path, ec);
    std::vector<Entry> next;
    if (!ec) {
        for (fs::directory_iterator it(absolute, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code status;
            bool folder = it->is_directory(status);
            next.push_back({it->path(), folder});
        }
    }
    d.error = ec;
    if (ec) {
        d.status->set_text("Cannot open folder. " + ec.message());
        return false;
    }
    std::ranges::sort(next, [](const Entry& a, const Entry& b) {
        return a.directory != b.directory ? a.directory : a.path < b.path;
    });
    std::vector<std::string> names;
    for (const auto& entry : next) {
        auto name = entry.path.filename().u8string();
        names.emplace_back(name.begin(), name.end());
        if (entry.directory) {
            names.back() += "/";
        }
    }
    const bool moved = d.directory != absolute;
    d.directory = absolute;
    d.entries = std::move(next);
    d.path->set_location(absolute);
    d.up->set_sensitive(absolute.parent_path() != absolute);
    d.table->set_selection_model(std::make_shared<SelectionModel>());
    d.table->set_model(std::make_shared<StringListModel>(std::move(names)));
    d.status->set_text(std::to_string(d.entries.size()) + " items");
    if (moved) {
        d.changed.emit(absolute);
    }
    return true;
}

bool FileBrowser::refresh() {
    return !directory().empty() && open_directory(directory());
}

bool FileBrowser::go_up() {
    return directory() != directory().parent_path() && open_directory(directory().parent_path());
}

bool FileBrowser::activate(std::size_t index) {
    if (index >= impl_->entries.size()) {
        return false;
    }
    const auto entry = impl_->entries[index];
    if (entry.directory) {
        return open_directory(entry.path);
    }
    impl_->file.emit(entry.path);
    return true;
}

const fs::path& FileBrowser::directory() const {
    return impl_->directory;
}

std::span<const FileBrowser::Entry> FileBrowser::entries() const {
    return impl_->entries;
}

std::error_code FileBrowser::error() const {
    return impl_->error;
}

Signal<fs::path>& FileBrowser::on_file_activated() {
    return impl_->file;
}

Signal<fs::path>& FileBrowser::on_directory_changed() {
    return impl_->changed;
}
} // namespace nk
