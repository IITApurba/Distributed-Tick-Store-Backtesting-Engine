#include "tickstore/backtest/report.hpp"

#include <algorithm>
#include <sstream>

#include "tickstore/common/hash.hpp"
#include "tickstore/storage/ingest.hpp"

namespace ts::backtest {
namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

}  // namespace

Report make_report(std::string dataset_hash, std::string config_hash,
                   std::vector<SymbolResult> results) {
    Report report;
    report.dataset_hash = std::move(dataset_hash);
    report.config_hash = std::move(config_hash);
    std::sort(results.begin(), results.end(),
              [](const SymbolResult& a, const SymbolResult& b) { return a.task_id < b.task_id; });

    Sha256 h;
    h.update(report.dataset_hash);
    h.update(report.config_hash);
    for (const auto& r : results) {
        report.total_pnl += r.stats.equity;
        report.total_fees += r.stats.fees;
        report.total_events += r.stats.events;
        report.total_fills += r.stats.fills;
        ByteWriter w;
        w.put(r.task_id);
        w.put_string(r.symbol);
        save_stats(r.stats, w);
        h.update(ByteView(w.bytes()));
    }
    report.result_hash = to_hex(h.finish());
    report.results = std::move(results);
    return report;
}

std::string to_text(const Report& report) {
    std::ostringstream out;
    out << "dataset " << report.dataset_hash << "\nconfig  " << report.config_hash << "\n\n";
    out << "symbol\tevents\tfills\tposition\tpnl\tmax_drawdown\n";
    for (const auto& r : report.results) {
        out << r.symbol << '\t' << r.stats.events << '\t' << r.stats.fills << '\t'
            << r.stats.position << '\t' << storage::format_price(r.stats.equity) << '\t'
            << storage::format_price(r.stats.max_drawdown) << '\n';
    }
    out << "\ntotal pnl " << storage::format_price(report.total_pnl) << "  fees "
        << storage::format_price(report.total_fees) << "  events " << report.total_events
        << "  fills " << report.total_fills << "\nresult  " << report.result_hash << '\n';
    return out.str();
}

std::string to_json(const Report& report) {
    std::ostringstream out;
    out << "{\"dataset_hash\":\"" << report.dataset_hash << "\",\"config_hash\":\""
        << report.config_hash << "\",\"result_hash\":\"" << report.result_hash
        << "\",\"total_pnl\":" << report.total_pnl << ",\"total_events\":" << report.total_events
        << ",\"total_fills\":" << report.total_fills << ",\"symbols\":[";
    for (std::size_t i = 0; i < report.results.size(); ++i) {
        const auto& r = report.results[i];
        out << (i ? "," : "") << "{\"symbol\":\"" << json_escape(r.symbol)
            << "\",\"events\":" << r.stats.events << ",\"fills\":" << r.stats.fills
            << ",\"position\":" << r.stats.position << ",\"pnl\":" << r.stats.equity
            << ",\"max_drawdown\":" << r.stats.max_drawdown << "}";
    }
    out << "]}\n";
    return out.str();
}

}  // namespace ts::backtest
