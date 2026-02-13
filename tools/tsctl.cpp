// tsctl: command line front end for the tick store.
#include <cstdio>
#include <fstream>
#include <iostream>
#include <thread>

#ifdef TICKSTORE_WITH_ARROW
#include "tickstore/arrow/arrow_io.hpp"
#endif
#include "tickstore/cluster/local_cluster.hpp"
#include "tickstore/codec/bitpack.hpp"
#include "tickstore/common/args.hpp"
#include "tickstore/common/hash.hpp"
#include "tickstore/common/logging.hpp"
#include "tickstore/query/aggregate.hpp"
#include "tickstore/query/asof_join.hpp"
#include "tickstore/storage/compaction.hpp"
#include "tickstore/storage/ingest.hpp"

namespace {

using namespace ts;

constexpr const char* kUsage = R"(usage: tsctl <command> --data DIR [flags]

  generate  --symbols A,B --events N --seed S        write synthetic market data
  import    --csv FILE                               load timestamp_ns,symbol,type,side,price,qty
  info                                               list segments, symbols and size
  verify                                             recompute every content hash
  compact   --small-rows N --target-rows N           merge small segments
  scan      --symbol S [--from NS --to NS]           summarise events
  bars      --symbol S --width-ns N                  OHLCV bars as CSV
  asof      --symbol S [--other T] [--limit N]       join trades to the latest quote
  export-arrow --symbol S --out FILE                 write an Arrow IPC file (Arrow build)
  import-arrow --file FILE                           load an Arrow IPC file (Arrow build)
  backtest  --strategy NAME [--symbols A,B] [--workers N] [--param k=v,k=v]
            [--latency-ns N] [--checkpoint-dir DIR] [--json FILE]

asof and backtest use direct reads unless --buffered is given.
)";

storage::ReaderOptions reader_options(const std::string& command, const Args& args) {
    storage::ReaderOptions options;
    const bool replay = command == "asof" || command == "backtest";
    options.direct_io = !args.has("buffered") && (replay || args.has("direct"));
    return options;
}

TimeRange time_range(const Args& args) {
    TimeRange range;
    range.begin = args.get_int("from", kMinTimestamp);
    range.end = args.get_int("to", kMaxTimestamp);
    return range;
}

Status cmd_generate(const Args& args, storage::Catalog& catalog) {
    storage::SyntheticOptions synth;
    if (args.has("symbols")) synth.symbols = args.get_list("symbols");
    synth.events_per_symbol = static_cast<std::uint64_t>(args.get_int("events", 250'000));
    synth.seed = static_cast<std::uint64_t>(args.get_int("seed", 42));
    TS_ASSIGN_OR_RETURN(const auto stats, storage::generate_synthetic(synth, catalog, {}));
    std::cout << "wrote " << stats.rows << " events in " << stats.segments << " segment(s)\n";
    return Status::ok();
}

Status cmd_import(const Args& args, storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string csv, args.require("csv"));
    TS_ASSIGN_OR_RETURN(const auto stats, storage::ingest_csv(csv, catalog, {}));
    std::cout << "imported " << stats.rows << " events in " << stats.segments << " segment(s)\n";
    return Status::ok();
}

Status cmd_info(const storage::Catalog& catalog) {
    std::uint64_t bytes = 0;
    for (std::size_t i = 0; i < catalog.entries().size(); ++i) {
        const auto& entry = catalog.entries()[i];
        std::uint64_t encoded = 0;
        for (const auto& b : catalog.segments()[i]->footer().blocks) encoded += b.length;
        bytes += encoded;
        std::cout << entry.file << "  rows=" << entry.rows << "  block_bytes=" << encoded << '\n';
    }
    std::cout << "symbols:";
    for (const auto& s : catalog.symbols()) std::cout << ' ' << s;
    std::cout << "\nrows: " << catalog.total_rows();
    if (catalog.total_rows() > 0) {
        std::cout << "\nbytes/event: "
                  << static_cast<double>(bytes) / static_cast<double>(catalog.total_rows());
    }
    std::cout << "\ndataset hash: " << catalog.dataset_hash()
              << "\nsimd: " << codec::simd_backend()
              << "\nio: " << io::make_default_backend()->name() << '\n';
    return Status::ok();
}

Status cmd_verify(const storage::Catalog& catalog) {
    auto backend = io::make_default_backend();
    for (const auto& reader : catalog.segments()) {
        TS_RETURN_IF_ERROR(reader->verify(*backend));
        std::cout << "ok " << reader->path() << '\n';
    }
    return Status::ok();
}

Status cmd_compact(const Args& args, storage::Catalog& catalog) {
    storage::CompactionOptions options;
    options.small_segment_rows = static_cast<std::uint64_t>(args.get_int("small-rows", 1'000'000));
    options.target_rows = static_cast<std::uint64_t>(args.get_int("target-rows", 4'000'000));
    TS_ASSIGN_OR_RETURN(const auto stats, storage::compact(catalog, options));
    std::cout << "merged " << stats.merged_segments << " into " << stats.new_segments << '\n';
    return Status::ok();
}

Status cmd_scan(const Args& args, const storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string symbol, args.require("symbol"));
    auto backend = io::make_default_backend();
    query::ScanOptions scan;
    scan.range = time_range(args);
    query::SymbolCursor cursor(catalog, symbol, 0, *backend, scan);
    TS_ASSIGN_OR_RETURN(const auto s, query::summarize(cursor));
    std::cout << "events=" << s.events << " trades=" << s.trades << " volume=" << s.volume
              << " first_ts=" << s.first_ts << " last_ts=" << s.last_ts
              << " low=" << storage::format_price(s.min_trade)
              << " high=" << storage::format_price(s.max_trade) << '\n';
    return Status::ok();
}

Status cmd_bars(const Args& args, const storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string symbol, args.require("symbol"));
    auto backend = io::make_default_backend();
    query::ScanOptions scan;
    scan.range = time_range(args);
    query::SymbolCursor cursor(catalog, symbol, 0, *backend, scan);
    TS_ASSIGN_OR_RETURN(const auto bars,
                        query::make_bars(cursor, args.get_int("width-ns", 1'000'000'000)));
    using storage::format_price;
    std::cout << "start,open,high,low,close,volume,vwap\n";
    for (const auto& b : bars) {
        std::cout << b.start << ',' << format_price(b.open) << ',' << format_price(b.high) << ','
                  << format_price(b.low) << ',' << format_price(b.close) << ',' << b.volume
                  << ',' << format_price(b.vwap()) << '\n';
    }
    return Status::ok();
}

Status cmd_asof(const Args& args, const storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string symbol, args.require("symbol"));
    const std::string other = args.get("other", symbol);
    auto backend = io::make_default_backend();
    query::ScanOptions scan;
    scan.range = time_range(args);
    query::SymbolCursor left(catalog, symbol, 0, *backend, scan);
    query::SymbolCursor right(catalog, other, 1, *backend, scan);
    query::AsOfOptions options;
    options.tolerance_ns = args.get_int("tolerance-ns", kMaxTimestamp);

    const auto limit = static_cast<std::uint64_t>(args.get_int("limit", 20));
    std::uint64_t printed = 0;
    std::cout << "ts,trade_price,quote_ts,quote_price\n";
    auto is_trade = [](const Event& e) { return e.type() == EventType::kTrade; };
    auto is_quote = [](const Event& e) { return e.type() != EventType::kTrade; };
    Sha256 hasher;
    TS_ASSIGN_OR_RETURN(
        const auto stats,
        query::asof_join(left, right, options, is_trade, is_quote, [&](const query::AsOfRow& row) {
            hasher.update_value(row.left.ts);
            hasher.update_value(row.left.price);
            hasher.update_value(row.left.qty);
            hasher.update_value<std::uint8_t>(row.right ? 1 : 0);
            if (row.right) {
                hasher.update_value(row.right->ts);
                hasher.update_value(row.right->price);
                hasher.update_value(row.right->qty);
            }
            if (printed++ >= limit) return;
            std::cout << row.left.ts << ',' << storage::format_price(row.left.price) << ',';
            if (row.right) {
                std::cout << row.right->ts << ',' << storage::format_price(row.right->price);
            } else {
                std::cout << ',';
            }
            std::cout << '\n';
        }));
    std::cout << "rows=" << stats.left_rows << " matched=" << stats.matched
              << "\ndataset " << catalog.dataset_hash() << "\nresult  " << to_hex(hasher.finish())
              << '\n';
    return Status::ok();
}

Status cmd_backtest(const Args& args, const storage::Catalog& catalog) {
    cluster::JobSpec job;
    job.config.strategy = args.get("strategy", "momentum");
    job.config.range = time_range(args);
    job.config.execution.latency_ns = args.get_int("latency-ns", 50'000);
    job.config.risk.max_position = args.get_int("max-position", 10'000);
    job.symbols = args.get_list("symbols");
    for (const auto& pair : args.get_list("param")) {
        const auto kv = split(pair, '=');
        if (kv.size() != 2) return Status::invalid("--param expects key=value");
        char* end = nullptr;
        const long long value = std::strtoll(kv[1].c_str(), &end, 10);
        if (kv[1].empty() || *end != '\0') return Status::invalid("bad param value: " + pair);
        job.config.params[kv[0]] = value;
    }
    cluster::CoordinatorConfig coordinator;
    coordinator.checkpoint_dir = args.get("checkpoint-dir");
    const auto workers = static_cast<std::size_t>(
        args.get_int("workers", std::max(1u, std::thread::hardware_concurrency())));

    TS_ASSIGN_OR_RETURN(const auto result,
                        cluster::run_local(catalog, job, workers, coordinator));
    std::cout << backtest::to_text(result.report) << "steals " << result.progress.steals
              << "  requeues " << result.progress.requeues << '\n';
    if (args.has("json")) {
        std::ofstream out(args.get("json"));
        out << backtest::to_json(result.report);
        if (!out) return Status::io("cannot write " + args.get("json"));
    }
    return Status::ok();
}

#ifdef TICKSTORE_WITH_ARROW
Status cmd_export_arrow(const Args& args, const storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string symbol, args.require("symbol"));
    TS_ASSIGN_OR_RETURN(const std::string out, args.require("out"));
    return arrow::export_ipc(catalog, symbol, time_range(args), out);
}

Status cmd_import_arrow(const Args& args, storage::Catalog& catalog) {
    TS_ASSIGN_OR_RETURN(const std::string file, args.require("file"));
    TS_ASSIGN_OR_RETURN(const auto stats, arrow::import_ipc(file, catalog));
    std::cout << "imported " << stats.rows << " events\n";
    return Status::ok();
}
#endif

Status run(const std::string& command, const Args& args) {
    TS_ASSIGN_OR_RETURN(const std::string root, args.require("data"));
    TS_ASSIGN_OR_RETURN(auto catalog, storage::Catalog::open(root, reader_options(command, args)));
    if (command == "generate") return cmd_generate(args, catalog);
    if (command == "import") return cmd_import(args, catalog);
    if (command == "info") return cmd_info(catalog);
    if (command == "verify") return cmd_verify(catalog);
    if (command == "compact") return cmd_compact(args, catalog);
    if (command == "scan") return cmd_scan(args, catalog);
    if (command == "bars") return cmd_bars(args, catalog);
    if (command == "asof") return cmd_asof(args, catalog);
    if (command == "backtest") return cmd_backtest(args, catalog);
#ifdef TICKSTORE_WITH_ARROW
    if (command == "export-arrow") return cmd_export_arrow(args, catalog);
    if (command == "import-arrow") return cmd_import_arrow(args, catalog);
#endif
    return Status::invalid("unknown command: " + command);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || std::string(argv[1]) == "--help") {
        std::fputs(kUsage, stdout);
        return argc < 2 ? 2 : 0;
    }
    const ts::Args args = ts::Args::parse(argc, argv, 2);
    if (args.has("verbose")) ts::set_log_level(ts::LogLevel::kDebug);
    const ts::Status status = run(argv[1], args);
    if (!status.is_ok()) {
        std::fprintf(stderr, "tsctl: %s\n", status.to_string().c_str());
        return 1;
    }
    return 0;
}
