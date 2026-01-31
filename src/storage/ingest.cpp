#include "tickstore/storage/ingest.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>

#include "tickstore/common/args.hpp"

namespace ts::storage {
namespace {

template <typename T>
bool parse_int(const std::string& s, T& out) {
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && ptr == s.data() + s.size() && !s.empty();
}

// SplitMix64: identical sequences on every platform, unlike std::distributions.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    std::uint64_t below(std::uint64_t n) { return next() % n; }

private:
    std::uint64_t state_;
};

Status flush(SegmentWriter& writer, Catalog& catalog, IngestStats& stats) {
    if (writer.rows() == 0) return Status::ok();
    TS_RETURN_IF_ERROR(catalog.commit(writer));
    ++stats.segments;
    return Status::ok();
}

}  // namespace

Result<Price> parse_price(const std::string& text) {
    const auto dot = text.find('.');
    const std::string whole = text.substr(0, dot);
    std::string frac = dot == std::string::npos ? "" : text.substr(dot + 1);
    constexpr std::size_t kDecimals = 4;
    if (frac.size() > kDecimals) return Status::invalid("too many decimals: " + text);
    frac.resize(kDecimals, '0');

    const bool negative = !whole.empty() && whole[0] == '-';
    std::int64_t w = 0;
    std::int64_t f = 0;
    if (!parse_int(negative ? whole.substr(1) : whole, w) || !parse_int(frac, f) || w < 0 ||
        f < 0 || w > kMaxTimestamp / kPriceScale - 1) {
        return Status::invalid("bad price: " + text);
    }
    const Price value = w * kPriceScale + f;
    return negative ? -value : value;
}

std::string format_price(Price price) {
    const bool negative = price < 0;
    const Price mag = negative ? -price : price;
    std::string frac = std::to_string(mag % kPriceScale);
    frac.insert(0, 4 - frac.size(), '0');
    return (negative ? "-" : "") + std::to_string(mag / kPriceScale) + "." + frac;
}

Result<CsvRecord> parse_csv_line(const std::string& line) {
    const auto f = split(line, ',');
    if (f.size() != 6) return Status::invalid("expected 6 fields: " + line);
    CsvRecord rec;
    if (!parse_int(f[0], rec.event.ts)) return Status::invalid("bad timestamp: " + line);
    rec.symbol = f[1];

    EventType type;
    if (f[2] == "T") type = EventType::kTrade;
    else if (f[2] == "B") type = EventType::kBid;
    else if (f[2] == "A") type = EventType::kAsk;
    else return Status::invalid("bad type: " + line);

    Side side;
    if (f[3] == "B") side = Side::kBuy;
    else if (f[3] == "S") side = Side::kSell;
    else if (f[3] == "-") side = Side::kNone;
    else return Status::invalid("bad side: " + line);

    rec.event.flags = make_flags(type, side);
    TS_ASSIGN_OR_RETURN(rec.event.price, parse_price(f[4]));
    if (!parse_int(f[5], rec.event.qty)) return Status::invalid("bad quantity: " + line);
    return rec;
}

Result<IngestStats> ingest_csv(const std::string& path, Catalog& catalog, IngestOptions options) {
    std::ifstream in(path);
    if (!in) return Status::not_found("cannot open " + path);
    SegmentWriter writer(options.writer);
    IngestStats stats;
    std::string line;
    std::uint64_t line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || (line_number == 1 && line.rfind("timestamp", 0) == 0)) continue;
        auto rec = parse_csv_line(line);
        if (!rec.is_ok()) {
            return Status::invalid("line " + std::to_string(line_number) + ": " +
                                   rec.status().message());
        }
        TS_RETURN_IF_ERROR(writer.append(rec.value().symbol, rec.value().event));
        ++stats.rows;
        if (writer.rows() >= options.rows_per_segment) {
            TS_RETURN_IF_ERROR(flush(writer, catalog, stats));
        }
    }
    TS_RETURN_IF_ERROR(flush(writer, catalog, stats));
    return stats;
}

Result<IngestStats> generate_synthetic(const SyntheticOptions& synth, Catalog& catalog,
                                       IngestOptions options) {
    if (synth.symbols.empty() || synth.mean_gap_ns <= 0) return Status::invalid("bad options");
    struct State {
        Random rng;
        Timestamp ts;
        Price mid;
    };
    std::vector<State> states;
    for (std::size_t i = 0; i < synth.symbols.size(); ++i) {
        states.push_back({Random(synth.seed + 1000003 * i), synth.start_ts,
                          static_cast<Price>(100 + 50 * i) * kPriceScale});
    }

    SegmentWriter writer(options.writer);
    IngestStats stats;
    constexpr Price kTick = kPriceScale / 100;
    for (std::uint64_t n = 0; n < synth.events_per_symbol; ++n) {
        for (std::size_t i = 0; i < states.size(); ++i) {
            auto& s = states[i];
            s.ts += 1 + static_cast<Timestamp>(
                            s.rng.below(2 * static_cast<std::uint64_t>(synth.mean_gap_ns)));
            if (s.rng.below(10) == 0) {
                s.mid += s.rng.below(2) == 0 ? kTick : -kTick;
                s.mid = std::max(s.mid, 10 * kTick);
            }
            const auto kind = s.rng.below(10);
            Event e;
            e.ts = s.ts;
            e.qty = static_cast<Quantity>(100 * (1 + s.rng.below(20)));
            if (kind < 4) {
                e.price = s.mid - kTick;
                e.flags = make_flags(EventType::kBid, Side::kBuy);
            } else if (kind < 8) {
                e.price = s.mid + kTick;
                e.flags = make_flags(EventType::kAsk, Side::kSell);
            } else {
                const bool buy = s.rng.below(2) == 0;
                e.price = buy ? s.mid + kTick : s.mid - kTick;
                e.flags = make_flags(EventType::kTrade, buy ? Side::kBuy : Side::kSell);
            }
            TS_RETURN_IF_ERROR(writer.append(synth.symbols[i], e));
            ++stats.rows;
        }
        if (writer.rows() >= options.rows_per_segment) {
            TS_RETURN_IF_ERROR(flush(writer, catalog, stats));
        }
    }
    TS_RETURN_IF_ERROR(flush(writer, catalog, stats));
    return stats;
}

}  // namespace ts::storage
