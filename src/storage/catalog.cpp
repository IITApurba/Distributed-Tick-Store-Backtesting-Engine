#include "tickstore/storage/catalog.hpp"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <set>
#include <sstream>

#include "tickstore/common/args.hpp"
#include "tickstore/io/file.hpp"

namespace ts::storage {
namespace fs = std::filesystem;
namespace {
constexpr const char* kManifestName = "MANIFEST";
}

Result<Catalog> Catalog::open(const std::string& root, ReaderOptions options) {
    Catalog catalog;
    catalog.root_ = root;
    catalog.options_ = options;
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) return Status::io("cannot create " + root + ": " + ec.message());

    const std::string manifest = (fs::path(root) / kManifestName).string();
    if (fs::exists(manifest)) {
        TS_ASSIGN_OR_RETURN(const Bytes raw, io::read_file(manifest));
        std::istringstream in(std::string(raw.begin(), raw.end()));
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            const auto fields = split(line, '\t');
            if (fields.size() != 3) return Status::corruption("bad manifest line: " + line);
            SegmentEntry entry{fields[0], fields[1], 0};
            const auto& rows = fields[2];
            const auto [ptr, err] =
                std::from_chars(rows.data(), rows.data() + rows.size(), entry.rows);
            if (err != std::errc()) return Status::corruption("bad row count: " + line);
            catalog.entries_.push_back(std::move(entry));
        }
    }
    TS_RETURN_IF_ERROR(catalog.load_readers());
    return catalog;
}

Status Catalog::load_readers() {
    std::vector<std::shared_ptr<SegmentReader>> readers;
    for (const auto& entry : entries_) {
        const std::string path = (fs::path(root_) / entry.file).string();
        TS_ASSIGN_OR_RETURN(auto reader, SegmentReader::open(path, options_));
        if (to_hex(reader->footer().content_hash) != entry.hash) {
            return Status::corruption("segment does not match manifest: " + path);
        }
        readers.push_back(std::move(reader));
    }
    readers_ = std::move(readers);
    return Status::ok();
}

Result<SegmentEntry> Catalog::write_segment(SegmentWriter& writer) {
    const std::string staging = (fs::path(root_) / "staging.tseg").string();
    TS_ASSIGN_OR_RETURN(const SegmentFooter footer, writer.finish(staging));

    SegmentEntry entry;
    entry.hash = to_hex(footer.content_hash);
    entry.file = entry.hash.substr(0, 24) + ".tseg";
    entry.rows = footer.total_rows();
    std::error_code ec;
    fs::rename(staging, fs::path(root_) / entry.file, ec);
    if (ec) return Status::io("cannot publish segment: " + ec.message());
    return entry;
}

Status Catalog::save_manifest(const std::vector<SegmentEntry>& entries) const {
    std::string text = "# file\tcontent_sha256\trows\n";
    for (const auto& e : entries) {
        text += e.file + '\t' + e.hash + '\t' + std::to_string(e.rows) + '\n';
    }
    return io::write_file_atomic(
        (fs::path(root_) / kManifestName).string(),
        ByteView(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

Status Catalog::commit(SegmentWriter& writer) {
    TS_ASSIGN_OR_RETURN(const SegmentEntry entry, write_segment(writer));
    // Identical content has an identical name; committing it again is a no-op.
    for (const auto& e : entries_) {
        if (e.hash == entry.hash) return Status::ok();
    }
    auto next = entries_;
    next.push_back(entry);
    TS_RETURN_IF_ERROR(save_manifest(next));
    entries_ = std::move(next);
    return load_readers();
}

Status Catalog::replace(const std::vector<std::string>& remove_files, SegmentWriter& writer) {
    TS_ASSIGN_OR_RETURN(const SegmentEntry entry, write_segment(writer));
    const std::set<std::string> doomed(remove_files.begin(), remove_files.end());
    std::vector<SegmentEntry> next;
    bool inserted = false;
    // The merged segment takes the place of the first one it replaces to keep order.
    for (const auto& e : entries_) {
        if (doomed.count(e.file) == 0) {
            next.push_back(e);
        } else if (!inserted) {
            next.push_back(entry);
            inserted = true;
        }
    }
    if (!inserted) next.push_back(entry);
    TS_RETURN_IF_ERROR(save_manifest(next));
    entries_ = std::move(next);
    TS_RETURN_IF_ERROR(load_readers());
    std::error_code ec;
    for (const auto& file : doomed) {
        if (file != entry.file) fs::remove(fs::path(root_) / file, ec);
    }
    return Status::ok();
}

std::vector<std::string> Catalog::symbols() const {
    std::set<std::string> all;
    for (const auto& r : readers_) {
        all.insert(r->footer().symbols.begin(), r->footer().symbols.end());
    }
    return {all.begin(), all.end()};
}

std::uint64_t Catalog::total_rows() const {
    std::uint64_t total = 0;
    for (const auto& e : entries_) total += e.rows;
    return total;
}

std::string Catalog::dataset_hash() const {
    std::vector<std::string> hashes;
    for (const auto& e : entries_) hashes.push_back(e.hash);
    std::sort(hashes.begin(), hashes.end());
    Sha256 h;
    for (const auto& x : hashes) h.update(x);
    return to_hex(h.finish());
}

}  // namespace ts::storage
