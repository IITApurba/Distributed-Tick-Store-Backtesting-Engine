#include "tickstore/cluster/checkpoint_store.hpp"

#include <charconv>
#include <filesystem>

#include "tickstore/common/hash.hpp"
#include "tickstore/common/logging.hpp"
#include "tickstore/io/file.hpp"

namespace ts::cluster {
namespace fs = std::filesystem;

CheckpointStore::CheckpointStore(std::string directory, std::string job_key) {
    if (directory.empty()) return;
    directory_ = (fs::path(directory) / job_key).string();
    std::error_code ec;
    fs::create_directories(directory_, ec);
    if (ec) {
        TS_LOG(Warn) << "checkpoints disabled: " << ec.message();
        directory_.clear();
    }
}

// File layout: u32 crc, u8 done, checkpoint blob, stats.
Status CheckpointStore::write(std::uint64_t task_id, const SavedTask& task) {
    if (!enabled()) return Status::ok();
    ByteWriter body;
    body.put<std::uint8_t>(task.done ? 1 : 0);
    body.put_blob(task.checkpoint);
    backtest::save_stats(task.stats, body);
    ByteWriter file;
    file.put<std::uint32_t>(crc32c(body.bytes()));
    file.put_bytes(body.bytes());
    const auto path = fs::path(directory_) / (std::to_string(task_id) + ".ckpt");
    return io::write_file_atomic(path.string(), file.bytes());
}

Status CheckpointStore::put_checkpoint(std::uint64_t task_id, ByteView checkpoint) {
    SavedTask task;
    task.checkpoint.assign(checkpoint.begin(), checkpoint.end());
    return write(task_id, task);
}

Status CheckpointStore::put_result(std::uint64_t task_id, const backtest::Stats& stats) {
    SavedTask task;
    task.done = true;
    task.stats = stats;
    return write(task_id, task);
}

Result<std::map<std::uint64_t, SavedTask>> CheckpointStore::load_all() const {
    std::map<std::uint64_t, SavedTask> out;
    if (!enabled()) return out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(directory_, ec)) {
        if (entry.path().extension() != ".ckpt") continue;
        const std::string stem = entry.path().stem().string();
        std::uint64_t id = 0;
        const auto parsed = std::from_chars(stem.data(), stem.data() + stem.size(), id);
        if (parsed.ec != std::errc()) continue;

        TS_ASSIGN_OR_RETURN(const Bytes raw, io::read_file(entry.path().string()));
        ByteReader r(raw);
        std::uint32_t crc = 0;
        TS_RETURN_IF_ERROR(r.get(crc));
        if (crc32c(ByteView(raw).subspan(r.position())) != crc) {
            TS_LOG(Warn) << "ignoring corrupt checkpoint " << entry.path().string();
            continue;
        }
        SavedTask task;
        std::uint8_t done = 0;
        TS_RETURN_IF_ERROR(r.get(done));
        TS_RETURN_IF_ERROR(r.get_blob(task.checkpoint));
        TS_RETURN_IF_ERROR(backtest::load_stats(r, task.stats));
        task.done = done != 0;
        out.emplace(id, std::move(task));
    }
    if (ec) return Status::io("cannot list checkpoints: " + ec.message());
    return out;
}

}  // namespace ts::cluster
