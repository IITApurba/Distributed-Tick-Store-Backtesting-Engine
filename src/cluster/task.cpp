#include "tickstore/cluster/task.hpp"

#include "tickstore/common/hash.hpp"

namespace ts::cluster {
namespace {

void save_config(const backtest::BacktestConfig& c, ByteWriter& w) {
    w.put_string(c.strategy);
    w.put<std::uint32_t>(static_cast<std::uint32_t>(c.params.size()));
    for (const auto& [key, value] : c.params) {
        w.put_string(key);
        w.put(value);
    }
    w.put(c.range.begin);
    w.put(c.range.end);
    w.put(c.execution.latency_ns);
    w.put<std::uint8_t>(c.execution.queue_model ? 1 : 0);
    w.put(c.risk.max_position);
    w.put(c.risk.max_order_qty);
    w.put<std::uint64_t>(c.risk.max_open_orders);
    w.put(c.risk.max_loss);
    w.put(c.fee_per_share);
}

Status load_config(ByteReader& r, backtest::BacktestConfig& c) {
    TS_RETURN_IF_ERROR(r.get_string(c.strategy));
    std::uint32_t count = 0;
    TS_RETURN_IF_ERROR(r.get(count));
    c.params.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        std::int64_t value = 0;
        TS_RETURN_IF_ERROR(r.get_string(key));
        TS_RETURN_IF_ERROR(r.get(value));
        c.params[key] = value;
    }
    std::uint8_t queue_model = 0;
    std::uint64_t max_open = 0;
    TS_RETURN_IF_ERROR(r.get(c.range.begin));
    TS_RETURN_IF_ERROR(r.get(c.range.end));
    TS_RETURN_IF_ERROR(r.get(c.execution.latency_ns));
    TS_RETURN_IF_ERROR(r.get(queue_model));
    TS_RETURN_IF_ERROR(r.get(c.risk.max_position));
    TS_RETURN_IF_ERROR(r.get(c.risk.max_order_qty));
    TS_RETURN_IF_ERROR(r.get(max_open));
    TS_RETURN_IF_ERROR(r.get(c.risk.max_loss));
    TS_RETURN_IF_ERROR(r.get(c.fee_per_share));
    c.execution.queue_model = queue_model != 0;
    c.risk.max_open_orders = static_cast<std::size_t>(max_open);
    return Status::ok();
}

}  // namespace

std::string config_hash(const backtest::BacktestConfig& config) {
    ByteWriter w;
    save_config(config, w);
    return to_hex(sha256(w.bytes()));
}

Bytes serialize_job(const JobSpec& job) {
    ByteWriter w;
    save_config(job.config, w);
    w.put<std::uint32_t>(static_cast<std::uint32_t>(job.symbols.size()));
    for (const auto& s : job.symbols) w.put_string(s);
    w.put_string(job.dataset_hash);
    return w.take();
}

Status parse_job(ByteView data, JobSpec& out) {
    ByteReader r(data);
    TS_RETURN_IF_ERROR(load_config(r, out.config));
    std::uint32_t count = 0;
    TS_RETURN_IF_ERROR(r.get(count));
    if (count > r.remaining() / 4) return Status::corruption("bad symbol count");
    out.symbols.assign(count, {});
    for (auto& s : out.symbols) TS_RETURN_IF_ERROR(r.get_string(s));
    return r.get_string(out.dataset_hash);
}

std::vector<Task> plan_tasks(const storage::Catalog& catalog, const JobSpec& job) {
    const auto symbols = job.symbols.empty() ? catalog.symbols() : job.symbols;
    std::vector<Task> tasks;
    for (const auto& symbol : symbols) {
        Task task;
        task.id = tasks.size();
        task.symbol = symbol;
        for (const auto& reader : catalog.segments()) {
            const auto local = reader->local_symbol(symbol);
            if (!local) continue;
            for (std::size_t i : reader->select_blocks(*local, job.config.range)) {
                task.estimated_rows += reader->footer().blocks[i].rows;
            }
        }
        tasks.push_back(std::move(task));
    }
    return tasks;
}

}  // namespace ts::cluster
